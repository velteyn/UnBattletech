/* BattleTech CHI C recreation — BLD bytecode interpreter core (library only).
 * Mechanical transliteration of the verified interpreter model: loader
 * decrypt, fetch/dispatch loop with absolute _ip, all 28 opcode bodies.
 * Resumable replay API (bld_run_yield/bld_resume) + harness-staged
 * phase_bld are implemented; the verified render path emits synchronous
 * BldEventSink events at the relevant opcode cases. The legacy C text
 * accumulator/trace/flush/yield stream is HARNESS state pinned by the 26
 * replays and is not the original 0FDC:01C0 render model. The F5 dispatcher
 * implements all 1CD3:0004 cases 0x01..0x2F; several still delegate OPEN
 * UI/RNG sub-bodies to the host.
 * HARNESS-only helpers are marked HARNESS.
 *
 * Original: fn0FDC_1D94 (loader decrypt), fn0FDC_01C0 (dispatch loop),
 *   fn207F_0BC0 (E8 RNG draw; shared global state), fn0800_1A13 (F6 Yes/No),
 *   fn1E56_0B5E (F9 menu index), fn1F3D_086A + fn1F3D_0006 + fn0800_2A2B
 *   (F2 50-frame delay + key drain), fn1F3D_0259 + fn1F3D_002F (FB key/tick
 *   waits), vendored CipherDecoder table (Godot mechanics reference).
 * Corrected opcode meanings (verified 0FDC:01C0 / tab 0FDC:05B1):
 *   E4 PLAY_SOUND 0800:19BF, F0 SET_TEXT_CURSOR -> 2A0F:3748/374E,
 *   F2 WAIT_DELAY 1F3D:086A, F5 synchronous 1CD3:0004(case), F7 4-byte
 *   state check, F8 absolute WORD jump, F9 menu WORD table, FA WINDOW_FRAME
 *   1E56:0004, FB WAIT_KEY 1F3D:0259, FC inline 1E56:03F5 text,
 *   FD CLEAR_WINDOW 1E56:0388, FE SELECT_WINDOW 1E56:0281, FF exit flag.
 */
#include "bld.h"
#include "audio.h"
#include "combat.h"
#include "story.h"
#include "world.h"

#include <stdio.h>
#include <string.h>

/* Trace event lines (one per line, '\n'-terminated):
 *   MODE <name>                       narrative mode switch (0x9E etc.)
 *   TEXT mode=<name> len=<dec> "<esc>" flushed segment (esc: \\ \n \t \" else raw)
 *   OP <ip4hex> <NAME>[ ops] [->tgt] [taken=n] [extra k=v ...]
 *   HOOK F5 case=.. / HOOK EA cond=.. act=.. / HOOK E9 idx=..
 *     / HOOK FA sprite=..
 *   HALT FF | HALT END | ERR <reason>
 * FNV(text) runs over the text stream (segments joined by '\n'); FNV(trace)
 * over the raw trace bytes. */

static const char *const S_MODES[5] = {
    "THIRD", "SPEECH", "THOUGHT", "DIRECTED", "CONT"
};

static const char *const S_OPS[28] = {
    "E4", "E5", "E6", "E7", "E8", "E9", "EA", "EB",
    "EC", "ED", "EE", "EF", "F0", "F1", "F2", "F3",
    "F4", "F5", "F6", "F7", "F8", "F9", "FA", "FB",
    "FC", "FD", "FE", "FF"
};

/* --- trace append (warning-clean manual joins; no printf family) --- */

static int tr_room(BldState *st, size_t n)
{
    return st->trace_len + n <= BLD_TRACE_CAP;
}

static int tr_c(BldState *st, char c)
{
    if (!tr_room(st, 1))
        return 0;
    st->trace[st->trace_len++] = c;
    return 1;
}

static int tr_s(BldState *st, const char *s)
{
    size_t n = strlen(s);
    if (!tr_room(st, n))
        return 0;
    memcpy(st->trace + st->trace_len, s, n);
    st->trace_len += n;
    return 1;
}

static int tr_u8h(BldState *st, u8 v)
{
    static const char *H = "0123456789ABCDEF";
    return tr_c(st, H[(v >> 4) & 0xF]) && tr_c(st, H[v & 0xF]);
}

static int tr_u16h(BldState *st, u16 v)
{
    return tr_u8h(st, (u8)(v >> 8)) && tr_u8h(st, (u8)v);
}

/* Unsigned decimal (credits/lengths). */
static int tr_udec(BldState *st, u32 v)
{
    char b[11];
    int n = 0;
    if (v == 0)
        return tr_c(st, '0');
    while (v > 0) {
        b[n++] = (char)('0' + (v % 10u));
        v /= 10u;
    }
    while (n > 0) {
        if (!tr_c(st, b[--n]))
            return 0;
    }
    return 1;
}

static int tr_sdec(BldState *st, s32 v)
{
    if (v < 0) {
        if (!tr_c(st, '-'))
            return 0;
        /* INT_MIN-safe: negate in unsigned domain (values here are |v|<2^15). */
        return tr_udec(st, (u32)(-(v + 1)) + 1u);
    }
    return tr_udec(st, (u32)v);
}

/* --- interactive-loop guard (HARNESS, not ported behavior) ---
 * F9/F6 yield for input in the original; headless replay answers from
 * staged callbacks (menu 0 / Yes). A script whose choice-0 edge cycles back
 * to the same prompt would spin forever accumulating screen rewrites, so the
 * replay halts instead: revisiting an F9/F6 _ip with a byte-identical machine
 * snapshot under deterministic inputs proves the future repeats exactly.
 * File-static, cleared on every bld_run/bld_run_yield entry.
 *
 * BldSnap is the exact snapshot encoding. Every member is a u8 array, so the
 * struct has alignment 1 and no padding: sizeof(BldSnap) is precisely the
 * number of compared bytes. snap_take writes every member (after a defensive
 * memset), so memcmp can never read an uninitialized byte. The old encoding
 * declared 408 bytes but wrote only 407 (state 256 + 8 unit records 136 +
 * credits 4 + cursor 4 + F0 margins 2 + flags 2 + RNG 3), leaving the last
 * byte undefined in the comparison (fixed 2026-12-19). The roster W1 split
 * widened the compared storage to the aC614/aC724/aD55E capacities. */
typedef struct {
    u8 state[BLD_STATE_N];
    u8 units[BLD_UNIT_CAP * BLD_UNIT_STRIDE];
    u8 credits[4];
    u8 cursor_x[2];
    u8 cursor_y[2];
    u8 margin_l;
    u8 margin_r;
    u8 training_complete;
    u8 milestone;
    u8 rng[3];
    /* F5 dispatch / room / UI staging state. These are written by dispatch
     * cases between two visits to the same F9/F6 site, so omitting them
     * could prove a false loop (e.g. a room push/pop or stock trade that
     * changes the answer path). */
    u8 room_story[BLD_STORY_CAP][BLD_STORY_STRIDE];
    u8 room_stored[BLD_ACTIVE_STORY];
    u8 room_cur_story[2];
    u8 room_active[2];
    u8 menu_sel[BLD_MENU_SEL_N * 2u];
    u8 menu17_top[2];
    u8 menu17_rows[2];
    u8 menu14_rows[2];
    u8 text_x[2];
    u8 text_y[2];
    u8 stock_count[2];
    u8 draw_col[2];
    u8 pos_rec[BLD_POS_RECS * 10u];   /* per record: x,y,w4,w6 words then b8,b9 */
    u8 pos_save_x[BLD_POS_RECS * 2u];
    u8 pos_save_y[BLD_POS_RECS * 2u];
    u8 pos_src[8];                   /* x,y,w4,w6 */
    u8 d457[BLD_MARK_N];
    u8 d497[BLD_MARK_N];
    u8 d4d7[BLD_MARK_N];
    u8 d55e[BLD_D55E_CAP];
    /* Outer 0FDC:0008 cleanup state: D118 records, the [54FC]:3248 save
     * table, the staged entry index and the cleanup audit outputs. */
    u8 d118[BLD_D118_N * BLD_D118_STRIDE];
    u8 story_saved_3248[BLD_ACTIVE_STORY];
    u8 entry_index[2];
    u8 outer_ui_id[2];
    u8 outer_ui_arg[2];
    u8 outer_135d_calls[2];
    u8 ui_3992[2];
    u8 arena_render_10[2];
    u8 pos_4036[BLD_SPAWN_N * 2u];
    u8 pos_406a[BLD_SPAWN_N * 2u];
    u8 pos_393c[BLD_SPAWN_N * 2u];
    u8 pos_4004[BLD_SPAWN_N * 2u];
    u8 pos_407a[BLD_SPAWN_N * 2u];
    u8 pos_4014[BLD_SPAWN_N * 2u];
    u8 pos_4046[BLD_SPAWN_N * 2u];
    u8 stream_0216[BLD_SPAWN_N * 4u]; /* two words per slot */
    u8 pos_40a2[BLD_SPAWN_N];
    u8 pos_3928[BLD_SPAWN_N];
    u8 pos_3974[BLD_SPAWN_N];
    u8 pos_4074[2];
    u8 pos_3999;
    u8 pos_3998;
    u8 arena_grid[9];                /* [row][col] flattened */
    u8 w014c[2];
    u8 w0150[2];
    u8 pos_397c[BLD_POS_RECS];
    u8 pos_40aa[BLD_POS_RECS];
    u8 map4602[BLD_MAP4602_N];
    u8 npc_name[BLD_NPC_N * BLD_NAME_LEN];
    u8 bldg_name[BLD_BLDG_N * BLD_NAME_LEN];
    u8 adapter[2];
    u8 w4fbc[2];
    u8 w014a[2];
    u8 unit_id_counter;
} BldSnap;

#define BLD_LOOP_SLOTS 32

static struct {
    unsigned ip;
    BldSnap snap;
    int used;
} s_loop[BLD_LOOP_SLOTS];
static unsigned s_loop_next;

static void loop_reset(void)
{
    unsigned i;
    for (i = 0; i < (unsigned)BLD_LOOP_SLOTS; i++)
        s_loop[i].used = 0;
    s_loop_next = 0;
}

/* Little-endian field encoders (the original is an x86 little-endian
 * machine, so the byte order mirrors memory). */
static void snap16(u8 *p, u16 v)
{
    p[0] = (u8)v;
    p[1] = (u8)(v >> 8);
}

static void snap32(u8 *p, u32 v)
{
    p[0] = (u8)v;
    p[1] = (u8)(v >> 8);
    p[2] = (u8)(v >> 16);
    p[3] = (u8)(v >> 24);
}

static void snap_take(const BldState *st, BldSnap *snap)
{
    unsigned i;
    memset(snap, 0, sizeof *snap);   /* every compared byte defined */
    memcpy(snap->state, st->state, sizeof st->state);
    memcpy(snap->units, st->units, sizeof st->units);
    snap32(snap->credits, st->credits);
    snap16(snap->cursor_x, st->cursor_x);
    snap16(snap->cursor_y, st->cursor_y);
    snap->margin_l = st->margin_l;
    snap->margin_r = st->margin_r;
    snap->training_complete = st->training_complete;
    snap->milestone = st->milestone;
    memcpy(snap->rng, st->rng, sizeof st->rng);
    for (i = 0; i < BLD_STORY_CAP; i++)   /* storage: all 8 story slots */
        memcpy(snap->room_story[i], st->room.story[i], BLD_STORY_STRIDE);
    for (i = 0; i < BLD_ACTIVE_STORY; i++) /* aD452 model is the 4 party bytes */
        snap->room_stored[i] = st->room.stored[i];
    snap16(snap->room_cur_story, st->room.cur_story);
    snap16(snap->room_active, st->room.room_active);
    for (i = 0; i < BLD_MENU_SEL_N; i++)
        snap16(snap->menu_sel + i * 2u, st->menu_sel[i]);
    snap16(snap->menu17_top, st->menu17_top);
    snap16(snap->menu17_rows, st->menu17_rows);
    snap16(snap->menu14_rows, st->menu14_rows);
    snap16(snap->text_x, st->text_x);
    snap16(snap->text_y, st->text_y);
    snap16(snap->stock_count, st->stock_count);
    snap16(snap->draw_col, st->draw_col);
    for (i = 0; i < BLD_POS_RECS; i++) {
        u8 *p = snap->pos_rec + i * 10u;
        snap16(p + 0, st->pos_rec[i].x);
        snap16(p + 2, st->pos_rec[i].y);
        snap16(p + 4, st->pos_rec[i].w4);
        snap16(p + 6, st->pos_rec[i].w6);
        p[8] = st->pos_rec[i].b8;
        p[9] = st->pos_rec[i].b9;
        snap16(snap->pos_save_x + i * 2u, st->pos_save_x[i]);
        snap16(snap->pos_save_y + i * 2u, st->pos_save_y[i]);
    }
    snap16(snap->pos_src + 0, st->pos_src_x);
    snap16(snap->pos_src + 2, st->pos_src_y);
    snap16(snap->pos_src + 4, st->pos_src_w4);
    snap16(snap->pos_src + 6, st->pos_src_w6);
    memcpy(snap->d457, st->d457, sizeof st->d457);
    memcpy(snap->d497, st->d497, sizeof st->d497);
    memcpy(snap->d4d7, st->d4d7, sizeof st->d4d7);
    memcpy(snap->d55e, st->d55e, sizeof st->d55e);
    memcpy(snap->d118, st->d118, sizeof st->d118);
    memcpy(snap->story_saved_3248, st->story_saved_3248,
           sizeof st->story_saved_3248);
    snap16(snap->entry_index, st->entry_index);
    snap16(snap->outer_ui_id, st->outer_ui_id);
    snap16(snap->outer_ui_arg, st->outer_ui_arg);
    snap16(snap->outer_135d_calls, st->outer_135d_calls);
    snap16(snap->ui_3992, st->ui_3992);
    snap16(snap->arena_render_10, st->arena_render_10);
    for (i = 0; i < BLD_SPAWN_N; i++) {
        snap16(snap->pos_4036 + i * 2u, st->pos_4036[i]);
        snap16(snap->pos_406a + i * 2u, st->pos_406a[i]);
        snap16(snap->pos_393c + i * 2u, st->pos_393c[i]);
        snap16(snap->pos_4004 + i * 2u, st->pos_4004[i]);
        snap16(snap->pos_407a + i * 2u, st->pos_407a[i]);
        snap16(snap->pos_4014 + i * 2u, st->pos_4014[i]);
        snap16(snap->pos_4046 + i * 2u, st->pos_4046[i]);
        snap16(snap->stream_0216 + i * 4u, st->stream_0216[i][0]);
        snap16(snap->stream_0216 + i * 4u + 2u, st->stream_0216[i][1]);
        snap->pos_40a2[i] = st->pos_40a2[i];
        snap->pos_3928[i] = st->pos_3928[i];
        snap->pos_3974[i] = st->pos_3974[i];
    }
    snap16(snap->pos_4074, st->pos_4074);
    snap->pos_3999 = st->pos_3999;
    snap->pos_3998 = st->pos_3998;
    for (i = 0; i < 9u; i++)
        snap->arena_grid[i] = st->arena_grid[i / 3u][i % 3u];
    snap16(snap->w014c, st->w014c);
    snap16(snap->w0150, st->w0150);
    memcpy(snap->pos_397c, st->pos_397c, sizeof st->pos_397c);
    memcpy(snap->pos_40aa, st->pos_40aa, sizeof st->pos_40aa);
    memcpy(snap->map4602, st->map4602, sizeof st->map4602);
    memcpy(snap->npc_name, st->npc_name, sizeof snap->npc_name);
    memcpy(snap->bldg_name, st->bldg_name, sizeof snap->bldg_name);
    snap16(snap->adapter, st->adapter);
    snap16(snap->w4fbc, st->w4fbc);
    snap16(snap->w014a, st->w014a);
    snap->unit_id_counter = st->unit_id_counter;
}

/* Returns 1 when this (ip, snapshot) was seen before: the walk from here
 * repeats exactly, so halt as HALT_LOOP. Otherwise records it. */
static int loop_seen(unsigned ip, const BldState *st)
{
    BldSnap snap;
    unsigned i;
    /* Host-owned answer sources advance state that is NOT in this snapshot
     * (BldLink and the staged callbacks are caller-owned), so a repeat
     * cannot be proven: never report HALT_LOOP in that mode. This is the
     * same guard the linked shared RNG already used; the menu/yesno/number
     * callbacks were the missing part (a self-looping F9 site with
     * alternating host answers false-HALTed on the second visit because the
     * answer is produced after the snapshot). The step cap still guards
     * runaway scripts. */
    if ((st->link && st->link->rng_next) || st->menu_cb || st->yesno_cb ||
        st->number_cb || st->room_handler_cb || st->cond_action_cb)
        return 0;
    snap_take(st, &snap);
    for (i = 0; i < (unsigned)BLD_LOOP_SLOTS; i++) {
        if (s_loop[i].used && s_loop[i].ip == ip &&
            memcmp(&s_loop[i].snap, &snap, sizeof snap) == 0)
            return 1;
    }
    s_loop[s_loop_next % (unsigned)BLD_LOOP_SLOTS].ip = ip;
    s_loop[s_loop_next % (unsigned)BLD_LOOP_SLOTS].snap = snap;
    s_loop[s_loop_next % (unsigned)BLD_LOOP_SLOTS].used = 1;
    s_loop_next++;
    return 0;
}

/* --- text/segment append --- */

static int seg_put(BldState *st, char c)
{
    if (st->seg_len + 1 >= (size_t)BLD_TEXT_CAP)
        return 0;
    st->seg[st->seg_len++] = c;
    return 1;
}

/* Flush pending segment: text stream gets seg + '\n'; trace gets a TEXT
 * line. Empty segments still trace (they mark render sites). */
static int flush_seg(BldState *st)
{
    size_t i;
    if (st->text_len + st->seg_len + 1 > (size_t)BLD_TEXT_CAP)
        return 0;
    memcpy(st->text + st->text_len, st->seg, st->seg_len);
    st->text_len += st->seg_len;
    st->text[st->text_len++] = '\n';
    if (!tr_s(st, "TEXT mode=") || !tr_s(st, S_MODES[st->mode & 5]) ||
        !tr_s(st, " len=") || !tr_udec(st, (u32)st->seg_len) ||
        !tr_s(st, " \""))
        return 0;
    for (i = 0; i < st->seg_len; i++) {
        char c = st->seg[i];
        if (c == '\\') {
            if (!tr_s(st, "\\\\"))
                return 0;
        } else if (c == '"') {
            if (!tr_s(st, "\\\""))
                return 0;
        } else if (c == '\n') {
            if (!tr_s(st, "\\n"))
                return 0;
        } else if (c == '\t') {
            if (!tr_s(st, "\\t"))
                return 0;
        } else if (c < 0x20 || c > 0x7E) {
            if (!tr_s(st, "\\x") || !tr_u8h(st, (u8)c))
                return 0;
        } else {
            if (!tr_c(st, c))
                return 0;
        }
    }
    if (!tr_s(st, "\"\n"))
        return 0;
    st->seg_len = 0;
    return 1;
}

static int tr_err(BldState *st, const char *why)
{
    /* Best effort: the ERR line is diagnostic, overflow keeps the code. */
    tr_s(st, "ERR ");
    tr_s(st, why);
    tr_c(st, '\n');
    return 1;
}

/* --- synchronous verified-event emit (renderer bridge) --- */
static u16 ev_s8(u8 v)
{
    /* Original opcodes push cbw-extended operand bytes for FE/FA/F0. */
    return (u16)(s16)(s8)v;
}

static void emit_event_full(BldState *st, BldEventKind kind, u8 op,
                            unsigned ip, u16 arg0, u16 arg1, u16 arg2,
                            u16 arg3, const u8 *str, size_t str_len)
{
    BldEvent ev;
    if (!st || !st->event_sink)
        return;
    ev.kind = kind;
    ev.op = op;
    ev.ip = ip;
    ev.arg0 = arg0;
    ev.arg1 = arg1;
    ev.arg2 = arg2;
    ev.arg3 = arg3;
    ev.str = str;
    ev.str_len = str_len;
    st->event_sink(st->event_ctx, &ev);
}

static void emit_event(BldState *st, BldEventKind kind, u8 op, unsigned ip,
                       u16 arg0, u16 arg1, const u8 *str, size_t str_len)
{
    emit_event_full(st, kind, op, ip, arg0, arg1, 0u, 0u, str, str_len);
}

void bld_decrypt(u8 *buf, size_t len)
{
    size_t i, n;
    if (!buf || len <= (size_t)BLD_BASE)
        return;
    /* Clamp the 0x2328 bound to the staged image size. */
    n = (size_t)BLD_BASE + (size_t)BLD_CRYPT_LEN;
    if (n > len)
        n = len;
    for (i = (size_t)BLD_BASE; i < n; i++)
        buf[i] = (u8)(((buf[i] + BLD_CRYPT_ADD) & 0xFFu) ^ BLD_CRYPT_XOR);
}

size_t bld_load_raw(u8 *dst, size_t cap, const u8 *raw, size_t raw_len)
{
    size_t plen;
    if (!dst || !raw || cap < (size_t)BLD_BASE || raw_len < 2u)
        return 0;
    plen = (size_t)raw[0] | ((size_t)raw[1] << 8);
    if (plen > cap - (size_t)BLD_BASE)
        return 0;
    if (raw_len - 2u < plen)
        return 0;
    memset(dst, 0, (size_t)BLD_BASE);
    if (plen > 0)
        memcpy(dst + (size_t)BLD_BASE, raw + 2u, plen);
    bld_decrypt(dst, (size_t)BLD_BASE + plen);
    return (size_t)BLD_BASE + plen;
}

/* Decrypted-domain bytes 0x81-0x87 / 0x90-0x96: KEPT as a no-effect
 * fallback (returns a letter), but a 26-file sweep (2026-12-15) shows every
 * occurrence in the decrypted payload is an opcode operand or jump-table byte
 * (COMSTAR 0x37e/0x3e4 = F9-table words, HOSPITAL 0x262 = ED target, TRAINING
 * F9 tables, etc.) — never a text character. The interpreter consumes those
 * as operands, so this path never fires on real text; decrypted
 * structural bytes (0x84/0x87/0x94 markers etc.) must be SKIPPED, not
 * letter-mapped. Original: none (dead fallback, do not extend).
 *   Full meta-domain table below is the RAW (pre-decrypt; raw file[2+]) map —
 * rows 0x57-0x5F, 0x60, 0x61-0x6A, 0x6C-0x7F turn raw bytes like 0x87 into
 * 'Y' ("You are standing..."). Applying those rows to DECRYPTED bytes
 * scrambles plain English (decrypted 0x59 in "Youngblood" must stay 'Y',
 * not 'k'; decrypted 0x6B is word-internal 'k' 19x in COMSTAR, never a
 * skip). It is vendored here for the FUTURE entry-display work order and is
 * NOT used by the interpreter stream path.
 *   Full meta-domain table (RAW domain; UNUSED by bld_decode_char):
 *   0x57-0x5F: i h k j m l o n a | 0x60: q
 *   0x61-0x6A: c b e d g f y x i z
 *   0x6C-0x7F: l m n o p s r u t w v I H K J M L O N A
 *   0x81-0x87: C B E D G F Y | 0x90-0x96: P S R U T W V
 * Original: Godot CipherDecoder.DecodeTable (meta domain). */
static int cipher_map_stream(u8 b, char *out)
{
    if (b >= 0x81u && b <= 0x87u) {
        static const char M[7] = { 'C', 'B', 'E', 'D', 'G', 'F', 'Y' };
        *out = M[b - 0x81u];
        return 1;
    }
    if (b >= 0x90u && b <= 0x96u) {
        static const char M[7] = { 'P', 'S', 'R', 'U', 'T', 'W', 'V' };
        *out = M[b - 0x90u];
        return 1;
    }
    return 0;
}

int bld_decode_char(u8 b, char *out)
{
    char c;
    if (!out)
        return 0;
    if (b == 0xA0u) {
        *out = ' ';
        return 1;
    }
    if (b == 0x00u)
        return 0;
    if (cipher_map_stream(b, &c)) {
        *out = c;
        return 1;
    }
    if (b == 0x0Du || b == 0x0Au || b == 0x02u || b == 0x06u) {
        *out = '\n';
        return 1;
    }
    if (b == 0x09u) {
        *out = '\t';
        return 1;
    }
    /* Decrypted bytes < 0x80 are literal ASCII (0x6B is 'k', 0x59 is 'Y'). */
    if (b < 0x80u) {
        *out = (char)b;
        return 1;
    }
    return 0;
}

void bld_units_clear(BldState *st)
{
    unsigned i;
    if (!st)
        return;
    /* Capacity: the whole aC614 storage (16 records), not the 8 ED walks. */
    memset(st->units, 0, sizeof st->units);
    for (i = 0; i < BLD_UNIT_CAP; i++)
        st->units[(size_t)i * BLD_UNIT_STRIDE] = (u8)BLD_UNIT_EMPTY;
}

int bld_unit_set(BldState *st, unsigned slot,
                 const u8 rec[BLD_UNIT_STRIDE])
{
    if (!st || !rec || slot >= BLD_UNIT_CAP)
        return 0;
    memcpy(st->units + (size_t)slot * BLD_UNIT_STRIDE, rec,
           BLD_UNIT_STRIDE);
    return 1;
}

int bld_units_load(BldState *st, const u8 *records, unsigned slots)
{
    if (!st || !records || slots > BLD_UNIT_CAP)
        return 0;
    bld_units_clear(st);
    if (slots > 0)
        memcpy(st->units, records, (size_t)slots * BLD_UNIT_STRIDE);
    return 1;
}

const u8 *bld_unit_record(const BldState *st, unsigned slot)
{
    if (!st || slot >= BLD_UNIT_CAP)
        return NULL;
    return st->units + (size_t)slot * BLD_UNIT_STRIDE;
}

void bld_room_reset(BldRoomState *room)
{
    unsigned i;
    if (!room)
        return;
    memset(room, 0, sizeof *room);
    for (i = 0; i < BLD_STORY_CAP; i++)   /* storage: all 8 story slots */
        room->story[i][0] = 0xFFu;
}

u8 *bld_room_story(BldRoomState *room, unsigned slot)
{
    if (!room || slot >= BLD_STORY_CAP)
        return NULL;
    return room->story[slot];
}

const u8 *bld_room_story_get(const BldRoomState *room, unsigned slot)
{
    if (!room || slot >= BLD_STORY_CAP)
        return NULL;
    return room->story[slot];
}

int bld_room_story_set(BldRoomState *room, unsigned slot, const u8 *bytes,
                       size_t n)
{
    if (!room || slot >= BLD_STORY_CAP || !bytes || n > BLD_STORY_STRIDE)
        return 0;
    memcpy(room->story[slot], bytes, n);
    return 1;
}

u8 bld_room_stored(const BldRoomState *room, unsigned i)
{
    if (!room || i >= BLD_ACTIVE_STORY)   /* aD452 model: 4 party bytes */
        return 0;
    return room->stored[i];
}

int bld_room_stored_set(BldRoomState *room, unsigned i, u8 v)
{
    if (!room || i >= BLD_ACTIVE_STORY)
        return 0;
    room->stored[i] = v;
    return 1;
}

void bld_pos_src_set(BldState *st, u16 x, u16 y, u16 w4, u16 w6)
{
    if (!st)
        return;
    st->pos_src_x = x;
    st->pos_src_y = y;
    st->pos_src_w4 = w4;
    st->pos_src_w6 = w6;
}

void bld_pos_4024_sync(BldState *st, int to_4014)
{
    unsigned i;
    if (!st)
        return;
    for (i = 0; i < BLD_POS_RECS; i++) {
        if (to_4014) {
            BLD_POS_4024_X(st, i) = st->pos_save_x[i];
            BLD_POS_4056_Y(st, i) = st->pos_save_y[i];
            st->pos_4004[0x10u + i] = st->pos_save_x[i];
            st->pos_4036[0x10u + i] = st->pos_save_y[i];
        } else {
            u16 x = BLD_POS_4024_X(st, i);
            u16 y = BLD_POS_4056_Y(st, i);
            st->pos_save_x[i] = x;
            st->pos_save_y[i] = y;
            st->pos_4004[0x10u + i] = x;
            st->pos_4036[0x10u + i] = y;
        }
    }
}

void bld_set_entry_index(BldState *st, int index)
{
    if (!st)
        return;
    st->entry_index = index < 0 ? (u16)BLD_ENTRY_INDEX_NONE : (u16)index;
}

void bld_outer_cleanup(BldState *st)
{
    unsigned i;
    if (!st)
        return;
    /* 0FDC:017A..0185: 0800:4CAC(1). The routine body is OPEN (see bld.h);
     * the request is recorded here instead of entering the interpreter's
     * generic BLD_EV_UI stream. */
    st->outer_ui_id = (u16)BLD_UI_0800_4CAC;
    st->outer_ui_arg = 1u;
    /* 0FDC:0186: cmp word ptr [bp+6h],14h; jnz. [bp+6] is the BLD index
     * after the slot map. */
    if (st->entry_index != 0x14u)
        return;
    /* 0FDC:0190: cmp byte ptr es:[0D342h],0; jz. D342 - D30C = 0x36. */
    if (st->state[0x36u] == 0u)
        return;
    /* 0FDC:0198..01B5: bx = i << 4; es:[bx + D118h] = 0. ONE byte per
     * 0x10-byte record. */
    for (i = 0; i < BLD_D118_N; i++)
        st->d118[i][0] = 0u;
    /* 0FDC:01B7: call far 135D:0004, state prefix only (file 0xE9D4). */
    for (i = 0; i < BLD_ACTIVE_STORY; i++) {  /* 135D:0014 loops 4 */
        st->story_saved_3248[i] = st->room.story[i][0];
        st->room.story[i][0] = 0xFFu;
    }
    for (i = 0; i < BLD_ACTIVE_UNITS; i++)    /* 135D:0051 loops 8 */
        st->units[(size_t)i * BLD_UNIT_STRIDE + 0x0Cu] = 0u;
    st->cursor_x = 0x0C06u;                   /* 135D:006C [54FE]:A44B */
    st->cursor_y = 0xC07Eu;                   /* 135D:0077 [5500]:A44D */
    /* 135D:007F..01E5 remaining provable state writes (the graphics chain
     * itself is OPEN/HARNESS):
     *   135D:00E5 [5506]:4FBCh = 1
     *   135D:013D [550A]:3988h = 2
     *   135D:0195 C620[i] = 8 for i < 8 (same loop as the 0051 zero pass)
     * The nested 0FDC:0008(0x17) at 135D:01B0 is a recursive BLD run and
     * the 135D:0AB6(id,x,y) calls for the 0xB D34F flags are presentation;
     * both stay OPEN. */
    st->w4fbc = 1u;                          /* [5506]:4FBC */
    st->pos_3988 = 2u;                       /* [550A]:3988 */
    for (i = 0; i < BLD_ACTIVE_UNITS; i++)
        st->units[(size_t)i * BLD_UNIT_STRIDE + 0x0Cu] = 8u;
    st->outer_135d_calls++;
}

void bld_pos_409a_aliases(BldState *st)
{
    if (!st)
        return;
    /* 409A[12..23] is 40A6[0..11]; 409A[16..23] is 40AA[0..7]. */
    memcpy(st->pos_40a6, st->pos_409a + 12, sizeof st->pos_40a6);
    memcpy(st->pos_40aa, st->pos_409a + 16, sizeof st->pos_40aa);
}

void bld_state_reset(BldState *st)
{
    memset(st, 0, sizeof *st);
    st->mode = (u8)BLD_MODE_THIRD;
    st->adapter = 2u;         /* EGA/VGA boot default (w4FBA) */
    st->unit_id_counter = 1u;  /* bD456 new-game init (0800:9354) */
    st->rng[0] = COMBAT_RNG_DEFAULT_S0;
    st->rng[1] = COMBAT_RNG_DEFAULT_S1;
    st->rng[2] = COMBAT_RNG_DEFAULT_S2;
    st->entry_index = (u16)BLD_ENTRY_INDEX_NONE;
    bld_units_clear(st);
    bld_room_reset(&st->room);
}

void bld_rng_seed_new_game(u8 state[3])
{
    if (!state)
        return;
    /* 0800:522C: mov word ptr es:[4FC0h],1325h; mov word ptr es:[4FC2h],90h
     * (es = the runtime DS segment holding the shared 207F:0BC0 state). */
    state[0] = 0x25u;
    state[1] = 0x13u;
    state[2] = 0x90u;
}

/* 207F:3C15 digit core: repeated division of the magnitude, digits 0-9 then
 * A-Z (`add al,30h; cmp al,39h; jbe; add al,27h`), '-' emitted first for a
 * negative decimal, no zero padding, NUL-terminated. */
static size_t bld_format_mag(char *out, size_t cap, u32 mag, unsigned base,
                             int neg)
{
    char tmp[34];
    size_t n = 0, i = 0;
    if (!out || cap == 0u)
        return 0;
    out[0] = '\0';
    if (base < 2u || base > 36u)
        return 0;
    do {
        unsigned d = (unsigned)(mag % base);
        mag /= base;
        tmp[n++] = (char)(d < 10u ? (unsigned)('0' + d)
                                 : (unsigned)('A' + d - 10u));
    } while (mag != 0u);
    if (neg)
        tmp[n++] = '-';
    if (n + 1u > cap)
        return 0;
    while (n > 0u)
        out[i++] = tmp[--n];
    out[i] = '\0';
    return i;
}

size_t bld_format_num16(char *out, size_t cap, u16 value, unsigned base)
{
    if (base == 10u) {
        /* 3BB6: cwd sign-extends the word; the 32-bit core negates DX:BX. */
        s16 v = (s16)value;
        u16 mag = (v < 0) ? (u16)(0u - (u16)v) : (u16)v;
        return bld_format_mag(out, cap, (u32)mag, base, v < 0);
    }
    /* 3BB6: xor dx,dx before the base check -> unsigned 16-bit digits. */
    return bld_format_mag(out, cap, (u32)value, base, 0);
}

size_t bld_format_num32(char *out, size_t cap, u32 value, unsigned base)
{
    if (base == 10u) {
        /* 3BD2: the high word decides the sign (`or dx,dx; jns`). */
        s32 v = (s32)value;
        u32 mag = (v < 0) ? (0u - value) : value;
        return bld_format_mag(out, cap, mag, base, v < 0);
    }
    return bld_format_mag(out, cap, value, base, 0);
}

u32 bld_fnv(const u8 *d, size_t n)
{
    u32 h = 0x811c9dc5u;
    size_t i;
    for (i = 0; i < n; i++) {
        h ^= d[i];
        h *= 0x01000193u;
    }
    return h;
}

const char *bld_op_name(u8 op)
{
    if (op < 0xE4u)
        return NULL;
    return S_OPS[op - 0xE4u];
}

/* Bounds: bytes [base+ip, base+ip+n) must exist. */
static int have(size_t len, unsigned ip, unsigned n)
{
    size_t base = (size_t)BLD_BASE;
    size_t end = len - base;
    return (size_t)ip <= end && (size_t)n <= end - (size_t)ip;
}

static u8 rd8(const u8 *img, unsigned ip)
{
    return img[(size_t)BLD_BASE + (size_t)ip];
}

static u16 rd16(const u8 *img, unsigned ip)
{
    return (u16)((u16)img[(size_t)BLD_BASE + (size_t)ip] |
                 ((u16)img[(size_t)BLD_BASE + (size_t)ip + 1u] << 8));
}

static int tr_op(BldState *st, unsigned ip, u8 op)
{
    return tr_s(st, "OP ") && tr_u16h(st, (u16)ip) &&
        tr_c(st, ' ') && tr_s(st, S_OPS[op - 0xE4u]);
}

/* F5 OP + HOOK trace lines (the legacy TEXT line comes from flush_seg and
 * is only emitted on the default no-dispatcher path). */
static int tr_f5(BldState *st, unsigned ip, u8 c)
{
    return tr_op(st, ip, 0xF5u) && tr_s(st, " case=") && tr_u8h(st, c) &&
        tr_c(st, '\n') && tr_s(st, "HOOK F5 case=") && tr_u8h(st, c) &&
        tr_c(st, '\n');
}

static int bld_unit_match(const BldState *st, u8 idx, u8 thresh)
{
    unsigned slot;
    /* Active bound: ED 0FDC:0539 loops only the first 8 records
     * (cmp [bp-0Ch],8) even though aC614 stores 16. */
    for (slot = 0; slot < BLD_ACTIVE_UNITS; slot++) {
        const u8 *rec = st->units + (size_t)slot * BLD_UNIT_STRIDE;
        int off;
        if (rec[0] == (u8)BLD_UNIT_EMPTY)
            continue;
        /* Original: si = slot*0x11; mov bx,idx; add bx,si;
         * mov al,es:[bx+0C618h]; cbw; cmp ax,thresh; jl skip.
         * 0xC618 = 0xC614 + 4 -> flat offset slot*0x11 + 4 + idx. */
        off = (int)(slot * BLD_UNIT_STRIDE) + 4 + (int)(s8)idx;
        if (off < 0 || (size_t)off >= sizeof st->units)
            continue;
        if ((int)(s8)st->units[off] >= (int)(s8)thresh)
            return 1;
    }
    return 0;
}

/* Unit record byte at slot*0x11 + off. The original indexes aC614 with no
 * bounds check (bD31A is normally 0..7 from case 0x0E); a staged slot >= 16
 * (the aC614 capacity) would read adjacent memory, which this model does not
 * represent (OPEN), so it reads as 0. */
static u8 bld_unit_byte(const BldState *st, u8 slot, unsigned off)
{
    if (!st || slot >= BLD_UNIT_CAP || off >= BLD_UNIT_STRIDE)
        return 0;
    return st->units[(size_t)slot * BLD_UNIT_STRIDE + off];
}

/* Mutable unit record byte for the dispatcher's `mov al,11h; imul byte
 * [bD31A]` index: slot base = (s16)((s8)bD31A * 0x11), SIGNED like imul.
 * The original writes aC614 + base unchecked; an index outside the 16
 * stored records touches adjacent memory, which this model does not
 * represent (OPEN), so it returns NULL and the caller skips the write. */
static u8 *bld_unit_mut(BldState *st, u8 slot, unsigned off)
{
    s16 base;
    if (!st || off >= BLD_UNIT_STRIDE)
        return NULL;
    base = (s16)((s8)slot * (s16)BLD_UNIT_STRIDE);
    if (base < 0 || (unsigned)base + off >= sizeof st->units)
        return NULL;
    return st->units + (unsigned)base + off;
}

/* --- F5 dispatch slice B text tables (verified EXE data) ---
 * DS-relative data: file = DS + 0x3A1B0. Bytes verified 2026-12-19 against
 * UNBTECH.exe (see bld.h BldPrintSource for the offsets). */
static const u8 s_greet_locust[] =
    "Locust, the results are hardly surprising. ";        /* DS:0x48B3 */
static const u8 s_greet_wasp[] = "Wasp";                   /* DS:0x48DF */
static const u8 s_greet_chameleon[] = "Chameleon";         /* DS:0x48E4 */
static const u8 s_greet_impressive[] =
    ", the results are all the more impressive. ";         /* DS:0x48EE */
static const u8 s_credits_suffix[] = { 0x06u, 0x0Fu, '.' }; /* DS:0x4C18 */
/* Pilot table DS:0x1CA entries 0..10 (text); 11..51 are non-text OPEN. */
static const char *const s_pilot_names[BLD_PILOT_TEXT_COUNT] = {
    "Jason", "Rex", "Edward", "Russ", "Rick", "Zeke", "Possum", "Marco",
    "Rusty", "Hunter", "Hawk"
};

/* --- F5 dispatch slice D1 text tables (verified EXE data 2026-12-19) ---
 * DS-relative data: file = DS + 0x3A1B0. Lengths are the bytes before NUL. */
static const u8 s_train_intro[] =
    "By looking at your transcript, I see you are "; /* DS:0x491A file
                                       * 0x3EACA (45 B) */
static const u8 s_train_maxed[] =
    "I'm afraid that we here can't possibly teach you any more than you "
    "already know.";                                 /* DS:0x4948 file
                                       * 0x3EAF8 (80 B) */
static const u8 s_train_poor[] =
    "\r\rI'm afraid you don't have enough C-bills for tuition.  ";
                                                      /* DS:0x4999 file
                                       * 0x3EB49 (57 B) */
static const u8 s_train_comeback[] =
    "Come back when you can afford it.";             /* DS:0x4F7E file
                                       * 0x3F12E (33 B); 1CD3:1809 */
static const u8 s_stock_none[] = "\rNone";           /* DS:0x49D3 file
                                       * 0x3EB83 (5 B) */
static const u8 s_newline[] = "\r";                  /* DS:0x4FA0 file
                                       * 0x3F150 (1 B); 1CD3:181E */
#define BLD_TRAIN_LEVEL_N 5u
#define BLD_TRAIN_SKILL_N 3u
/* DS:0x4EA2 far-pointer table (5 entries; segment word 0x36DB relocates to
 * runtime DS): level text indexed by units[4+bD314] 0..4. */
static const char *const s_train_level[BLD_TRAIN_LEVEL_N] = {
    "completely unskilled",  /* DS:0x46DC file 0x3E88C */
    "an amateur",            /* DS:0x46F1 file 0x3E8A1 */
    "competent",             /* DS:0x46FC file 0x3E8AC */
    "a whiz",                /* DS:0x4706 file 0x3E8B6 */
    "a grand master"         /* DS:0x470D file 0x3E8BD */
};
/* DS:0x4EB6 far-pointer table, indexed by bD314 0..2 (3 entries; entry 3
 * points at DS:0x478A "TRAINING.BLD", i.e. non-text). */
static const char *const s_train_skill[BLD_TRAIN_SKILL_N] = {
    " in the use of bows and blades.  ",          /* DS:0x471C */
    " when it comes to pistols and handguns.  ",  /* DS:0x473E */
    " with a rifle or submachinegun.  "           /* DS:0x4768 */
};
/* DS:0x4E7E far-pointer table, entries 0..2 (case 0x06); the CR byte is
 * part of each printed string. */
static const char *const s_stock_names[3] = {
    "DefHes\r",   /* DS:0x4689 file 0x3E839 (7 B) */
    "NasDiv\r",   /* DS:0x4691 file 0x3E841 (7 B) */
    "BakPhar\r"   /* DS:0x4699 file 0x3E849 (8 B) */
};
/* DS:0x4F26 (file 0x3F0D6) 32-bit prices indexed by menu 0x0E selection
 * ([56B6]:0178) or menu 0x0D selection ([56B6]:0168) when bD316 != 0.
 * Entry 0 is the far pointer 0x36DB48A6 (DS:0x48A6) compared as a price
 * anyway; the pointer's meaning is OPEN. Entries past 5 read adjacent DS
 * data (DS:0x4F3E..) of unknown runtime meaning: OPEN. */
#define BLD_ARMOR_PRICE_N 6u
static const u32 s_armor_price[BLD_ARMOR_PRICE_N] = {
    0x36DB48A6u, 50u, 150u, 200u, 10000u, 1000u
};
/* DS:0x4DDB (file 0x3EF8B) armour repair ceiling per type, read as (s8). */
static const u8 s_armor_max[BLD_ARMOR_PRICE_N] = {
    0u, 25u, 40u, 30u, 50u, 50u
};
/* DS:0x4F44 (file 0x3F0F4) 32-bit weapon prices indexed by sel-1.
 * Entry 10 (inferno, menu 0x12 selection 2 -> sel 11) reads the u32 at
 * DS:0x4F6C = 0x05DC 0x0000 = 1500 (EXE file 0x3F11C), matching the
 * payload text "it costs 1500 C-bills". Entry 11 onward overlaps the
 * hospital word table at DS:0x4F6E (0x4F70 = 50, 0x4F72 = 100, ... as the
 * high word): no menu reaches them, OPEN. */
#define BLD_WEAPON_PRICE_N 11u
static const u32 s_weapon_price[BLD_WEAPON_PRICE_N] = {
    2u, 10u, 100u, 10u, 20u, 35u, 40u, 80u, 250u, 1500u, 1500u
};

/* --- F5 dispatch slice D2 text tables (verified EXE data 2026-12-19) ---
 * DS-relative data: file = DS + 0x3A1B0. Lengths are the bytes before NUL. */
static const u8 s_stock_no_sell[] =
    "\r\rYou have no stock to sell.";                  /* DS:0x49D9 file 0x3EB89 (28 B) */
static const u8 s_stock_sell_which[] =
    "Sell which stock?\r";                             /* DS:0x49F6 file 0x3EBA6 (18 B) */
static const u8 s_stock_sell_how[] =
    "\r\rSell how much?  ";                            /* DS:0x4A09 file 0x3EBB9 (18 B) */
static const u8 s_stock_acct[] =
    "Stock account:";                                  /* DS:0x4A1C file 0x3EBCC (14 B) */
static const u8 s_stock_sell_all[] =
    "\r\rYou don't have that much, but you sell all that you do have.";
                                                       /* DS:0x4A2B file 0x3EBDB (62 B) */
static const u8 s_stock_sold[] =
    "\r\rYou have sold a total of ";                   /* DS:0x4A6A file 0x3EC1A (27 B) */
static const u8 s_stock_fg_of[] =
    "\x06\x0F" " of ";                                 /* DS:0x4A86 file 0x3EC36 (6 B) */
static const u8 s_stock_sell_balance[] =
    "stock, bringing your balance in that stock to ";
                                                       /* DS:0x4A8D file 0x3EC3D (46 B) */
static const u8 s_stock_fg_dot[] =
    "\x06\x0F.";                                       /* DS:0x4ABC (sell) and
                                                          DS:0x4C07 (buy), both 3 B */
static const u8 s_stock_sell_nothing[] =
    "\r\rYou sell";                                    /* DS:0x4AC0 file 0x3EC70 (10 B) */
static const u8 s_stock_cant_sell[] =
    "\r\rYou can't sell any stock you don't own!";     /* DS:0x4ACB file 0x3EC7B (41 B) */
static const u8 s_stock_need_cash[] =
    "\r\rYou need some cash in your C-bill account before you can buy "
    "stock.";                                          /* DS:0x4AF5 file 0x3ECA5 (69 B) */
static const u8 s_stock_buy_which[] =
    "Invest in which stock?";                          /* DS:0x4B3B file 0x3ECEB (22 B) */
static const u8 s_stock_invest_how[] =
    "\r\rInvest how much?  ";                          /* DS:0x4B52 file 0x3ED02 (20 B) */
static const u8 s_stock_cbill_acct[] =
    "C-bill account:";                                 /* DS:0x4B67 file 0x3ED17 (15 B) */
static const u8 s_stock_invest_all[] =
    "\r\rYou don't have that much, but you invest all that you do have.";
                                                       /* DS:0x4B77 file 0x3ED27 (64 B) */
static const u8 s_stock_invested[] =
    "\r\rYou have invested a total of ";               /* DS:0x4BB8 file 0x3ED68 (31 B) */
static const u8 s_stock_fg_in[] =
    "\x06\x0F" " in ";                                 /* DS:0x4BD8 file 0x3ED88 (6 B) */
static const u8 s_stock_balance[] =
    "bringing your balance in that stock to ";         /* DS:0x4BDF file 0x3ED8F (39 B) */
static const u8 s_stock_invest_nothing[] =
    "\r\rYou invest";                                  /* DS:0x4C0B file 0x3EDBB (12 B) */
static const u8 s_nothing_this_time[] =
    " nothing this time.";                             /* DS:0x1791 file 0x3B941
                                                        * (19 B) via 0FDC:19E1 */
static const u8 s_armor_new[] =
    "Why, this armor looks brand new to me!  It doesn't need any repair.";
                                                       /* DS:0x4C1C file 0x3EDCC (67 B) */
static const u8 s_armor_lost[] =
    "This armor has lost ";                            /* DS:0x4C60 file 0x3EE10 (20 B) */
static const u8 s_armor_all[] =
    "all";                                             /* DS:0x4C75 file 0x3EE25 (3 B) */
static const u8 s_armor_points[] =
    " points";                                         /* DS:0x4C79 file 0x3EE29 (7 B) */
static const u8 s_armor_cost_intro[] =
    " of its protective capacity.  It would cost ";
                                                       /* DS:0x4C81 file 0x3EE31 (44 B) */
static const u8 s_armor_cbills_have[] =
    " C-bills to repair it, and you have ";            /* DS:0x4CAE file 0x3EE5E (36 B) */
static const u8 s_armor_repair_q[] =
    "  Do you want it repaired?";                      /* DS:0x4CD3 file 0x3EE83 (26 B) */
static const u8 s_armor_not_enough[] =
    "\r\rYou did not have enough C-bills to ";         /* DS:0x4CEE file 0x3EE9E (37 B) */
static const u8 s_armor_finished[] =
    "finish the job, but we repaired all that you could afford.";
                                                       /* DS:0x4D14 file 0x3EEC4 (58 B) */
static const u8 s_armor_patched[] =
    "get your armor patched.";                         /* DS:0x4D4F file 0x3EEFF (23 B) */
static const u8 s_armor_good_new[] =
    "\r\rThere you are, sir, good as new!";            /* DS:0x4D67 file 0x3EF17 (34 B) */
/* DS:0x4DDC (file 0x3EF8C) armour repair ceiling indexed by type-1 (this is
 * DS:0x4DDB[type]; entry 5 covers type 6). Read as (s8). */
static const u8 s_armor_pts_max[6] = { 25u, 40u, 30u, 50u, 50u, 0u };
/* DS:0x4F3E (file 0x3F0EE) repair cost per armour point, same index, (s8).
 * Entry 5 (type 6) is 0; type 0 reads DS:0x4F3D = 0. */
static const u8 s_armor_cost[6] = { 1u, 2u, 5u, 20u, 20u, 0u };

/* --- F5 dispatch hospital (case 0x18 1CD3:0D44 file 0x18E74 + the
 * 1431:000A helper file 0xF71A; verified EXE bytes 2026-12-19 against
 * reko/segments/UNBTECH_1CD3.asm|c and UNBTECH_1431.asm|c, cross-checked
 * with an independent 16-bit disassembly of the same bytes) ---
 * DS-relative data: file = DS + 0x3A1B0. */

/* DS:0x4F6E (file 0x3F11E) 16-bit hospital fee indexed by the SIGNED
 * level byte D326 = state[0x1A] (`mov al,[D326]; cbw; mov si,ax; bx=si*2;
 * mov ax,[bx+4F6E]; cwd`). Entries past 7 read DS:0x4F7E ("Come back ...")
 * as fee words: OPEN. */
#define BLD_HOSPITAL_PRICE_N 8u
static const u16 s_hospital_price[BLD_HOSPITAL_PRICE_N] = {
    0u, 50u, 100u, 150u, 200u, 400u, 600u, 750u
};

/* DS:0x2601 (file 0x3C7B1) 32-byte treatment table read as
 * [0x2601 + 4*loc0C + loc8] (di = 4*loc0C, bx = loc8,
 * `mov al,[bx+di+2601]`). High nibble = damage multiplier (0 means 1),
 * low nibble = number of 1D6 rolls. Byte 0 (0x36) doubles as the high byte
 * of the DS:0x25EE far-pointer segment word. */
static const u8 s_hospital_dice[32] = {
    0x36u, 0x01u, 0x01u, 0x01u, 0x01u, 0x02u, 0x02u, 0x02u,
    0x02u, 0x02u, 0x02u, 0x03u, 0x04u, 0x03u, 0x04u, 0x06u,
    0xA1u, 0x06u, 0xA1u, 0xC1u, 0x82u, 0xA1u, 0xC1u, 0x82u,
    0xA2u, 0xC1u, 0x82u, 0xA2u, 0xC2u, 0x82u, 0xA2u, 0xC2u
};

/* Hospital sentences (1E56:03F5, NUL-terminated). */
static const u8 s_hosp_more_time[] =
    "Your characters need more time to recover.";   /* DS:0x25A4 file 0x3C754 */
static const u8 s_hosp_nobody_cf[] =
    "Nobody is wounded.";                           /* DS:0x25CF file 0x3C77F */
static const u8 s_hosp_nobody_91[] =
    "Nobody is wounded.";                           /* DS:0x2591 file 0x3C741 */
static const u8 s_hosp_doctor[] =
    "The doctor";                                   /* DS:0x252D file 0x3C6DD */
static const u8 s_hosp_uses_his[] =
    " uses his ";                                   /* DS:0x2538 file 0x3C6E8 */
static const u8 s_hosp_skill_his[] =
    " skill and his ";                              /* DS:0x2543 file 0x3C6F3 */
static const u8 s_hosp_fumbles[] =
    " fumbles with some bandages";                  /* DS:0x2553 file 0x3C703 */
static const u8 s_hosp_assist[] =
    " to assist the wounded.";                      /* DS:0x256F file 0x3C71F */
static const u8 s_hosp_healing[] =
    " healing.";                                    /* DS:0x2587 file 0x3C737 */
static const u8 s_press_key[] =
    "\rPress a key.";                               /* DS:0x050D file 0x3A6BD */

/* DS far-pointer text tables (segment word 0x36DB = link DS; runtime DS
 * 0x3858 = 0x36DB + 0x17D). 1431:000A reads the same 0x25DA..0x2601 region
 * with three bases:
 *   medical level text: 0x25DE + 4*loc0C (loc0C < 3),
 *                       0x25DA + 4*loc0C (loc0C 3..4),
 *                       0x25EE           (loc0C >= 5)
 *     so loc0C 3 re-reads the loc0C 2 entry (duplicate) and 5+ share one.
 *   treatment text:     0x25EE + 4*loc8 (loc8 1..4)
 * Verified pointer targets: 0x24B6 "First Aid", 0x24C0 "Adv. First Aid",
 * 0x24CF "Field Surgery", 0x24DD "Hospital Surgery", 0x2500 "MedKit",
 * 0x2507 "Field Surgery Kit", 0x2519 "Hospital Facilities" (stored twice,
 * entries 3 and 4). DS:0x25DE itself is inside "Nobody is wounded."
 * (DS:0x25CF); loc0C 0 would read garbage 002E:6465 but the code skips the
 * text at 0. "torn cloth strips" (DS:0x24EE) is not referenced here. */
static const char *const s_hosp_skill_text[5] = {
    NULL,                 /* loc0C 0: never printed */
    "First Aid",          /* pointer slot 0x25E2 */
    "Adv. First Aid",     /* slot 0x25E6 */
    "Adv. First Aid",     /* slot 0x25E6 again (loc0C 3 duplicate) */
    "Field Surgery"       /* slot 0x25EA */
};
static const char *const s_hosp_skill_high =
    "Hospital Surgery";   /* slot 0x25EE, loc0C >= 5 */
static const char *const s_hosp_treat_text[5] = {
    "Hospital Surgery",   /* slot 0x25EE, entry 0 (shared with level 5+) */
    "MedKit",             /* slot 0x25F2 */
    "Field Surgery Kit",  /* slot 0x25F6 */
    "Hospital Facilities",/* slot 0x25FA */
    "Hospital Facilities" /* slot 0x25FE (duplicate entry) */
};

static void bld_disp_print(BldState *st, BldPrintSource src, u16 index,
                           const u8 *str, size_t len)
{
    size_t i;
    /* Mirror of the text cursor [2A0F:3748/374E]: 03F5's 0x0D handler
     * flushes the line with linefeed=1 and 07CB (1E56:0A1F) sets cursorX=0,
     * cursorY++. The controls with one operand byte (0x02 bg, 0x06 fg,
     * 0x09 cursorX, 0x13 absolute column) are skipped so a 0x0D used as an
     * operand is not miscounted. Ordinary glyph advance and word wrap
     * depend on the live window width [3092:3990] and stay OPEN
     * (renderer-owned), as does the bit-7 mask. */
    for (i = 0; str && i < len; i++) {
        u8 b = str[i];
        if (b == 0x02u || b == 0x06u || b == 0x09u || b == 0x13u) {
            if (i + 1u < len)
                i++;    /* operand byte consumed by 03F5 */
            continue;
        }
        if (b == 0x0Du) {
            st->text_x = 0u;
            st->text_y++;
        }
    }
    emit_event(st, BLD_EV_PRINT, 0xF5u, st->ip, (u16)src, index, str, len);
}

/* F5 dispatch slice C: report a UI/mode routine call without running it. */
static void bld_disp_ui(BldState *st, BldUiId id, u16 arg)
{
    emit_event(st, BLD_EV_UI, 0xF5u, st->ip, (u16)id, arg, NULL, 0);
}

/* F5 dispatch slice D1: two-argument UI request (arg2 carries the second
 * pushed word, e.g. 0FDC:13DE(idx, max)). */
static void bld_disp_ui2(BldState *st, BldUiId id, u16 arg1, u16 arg2)
{
    emit_event_full(st, BLD_EV_UI, 0xF5u, st->ip, (u16)id, arg1, arg2, 0u,
                    NULL, 0);
}

/* 1CD3:0E54 tail shared by cases 0x1B and 0x2E: rewrite the [569C] party
 * flags from story slot byte 0 ('L' keeps 0, anything else becomes 0x92). */
static void bld_disp_d55e(BldState *st)
{
    unsigned i;
    /* Active bound: 1CD3:1529 loops 4 (cmp [bp-18h],4); D55E stores 24. */
    for (i = 0; i < BLD_ACTIVE_D55E; i++) {
        st->d55e[i] = 0u;
        if (st->room.story[i][0] != 0x4Cu)
            st->d55e[i] = 0x92u;
    }
}

/* 1CD3:13CE shared tail: PRINT the pilot-table far pointer for a signed id.
 * The original indexes DS:0x1CA unchecked (cbw; shl bx,1 twice): negative
 * ids read before the table, 11..51 point at non-text command data and >51
 * past the 52 entries. Those are OPEN here (NULL PRINT payload); only the
 * verified text ids 0..10 resolve to a string. */
static void bld_disp_pilot(BldState *st, int id)
{
    const u8 *name = NULL;
    size_t len = 0;
    if (id >= 0 && id < (int)BLD_PILOT_TEXT_COUNT) {
        name = (const u8 *)s_pilot_names[id];
        len = strlen(s_pilot_names[id]);
    }
    bld_disp_print(st, BLD_PRINT_PILOT_NAME, (u16)(s16)id, name, len);
}

/* --- F5 dispatch slice D2 helpers (stock trading 0x07/0x08, armour repair
 * 0x20; see bld.h for the verified case notes). --- */

static int bld_link_key(BldState *st); /* BldLink key source, defined below */
static u8 bld_rng_draw(BldState *st);   /* 207F:0BC0 draw, defined below */
static void bld_wait_frames(BldState *st, unsigned frames);
static void bld_link_drain(BldState *st);

/* 1F3D:0259 wait-for-any-key from a dispatcher case; the key is discarded
 * exactly like the original. Consumes the same key source as FB
 * (interactive key_read or scripted buffer, both no-hang headless). With no
 * BldLink attached the wait is a headless no-op. */
static void bld_disp_keywait(BldState *st)
{
    if (st->link)
        (void)bld_link_key(st);
}

/* Stock holding D374+4*sel = state[0x68+4*sel] (u32, little-endian). sel is
 * the wrapped menu-7 row 0..2, so the index stays inside the D30C block. */
static u32 bld_stock_get(const BldState *st, unsigned sel)
{
    unsigned o = 0x68u + sel * 4u;
    return (u32)st->state[o] | ((u32)st->state[o + 1u] << 8) |
           ((u32)st->state[o + 2u] << 16) | ((u32)st->state[o + 3u] << 24);
}

static void bld_stock_put(BldState *st, unsigned sel, u32 v)
{
    unsigned o = 0x68u + sel * 4u;
    st->state[o] = (u8)v;
    st->state[o + 1u] = (u8)(v >> 8);
    st->state[o + 2u] = (u8)(v >> 16);
    st->state[o + 3u] = (u8)(v >> 24);
}

/* 1E56:0B5E(7) against the static menu-7 record (descriptor file 0x2BAB0:
 * +6 rows = 3, +8 selection). The routine wraps the initial selection
 * (>= rows -> 0, negative -> rows-1) and stores the confirmed row at +8;
 * menu_sel[7] is that word (record 0x90+7*16+8 = 0x108). */
#define BLD_MENU7_ROWS 3u
static unsigned bld_disp_menu7(BldState *st)
{
    int sel = st->menu_cb ? st->menu_cb(st->cb_ctx, 7u) : 0;
    if (sel < 0)
        sel = (int)BLD_MENU7_ROWS - 1;
    else if ((unsigned)sel >= BLD_MENU7_ROWS)
        sel = 0;
    st->menu_sel[7] = (u16)sel;
    return (unsigned)sel;
}

/* 1543:0CDE numeric input editor (dx:ax result), file 0x1150E. The original
 * keeps a "0" buffer at [5574]:0012, prints it each pass and erases the
 * input rectangle (1F3D:01FB geometry from runtime pointers) before reading
 * 1F3D:0259; that rendering stays OPEN. The window-fg request it makes
 * ([5552]:37FE = 2, or 1 when adapter [5554]:4FBA == 0, restored to 0x0F) is
 * emitted as BLD_EV_WINDOW_FG. Verified key semantics:
 *   Enter 0x0D accepts.
 *   '0'..'9' append only while strlen < 7; a leading '0' is left-shifted
 *   away first, so redundant zeros collapse ("0","0","5" -> "5").
 *   ESC 0x1B resets the buffer to "0".
 *   Backspace 0x08 truncates the last byte (when non-empty).
 *   Every other key is ignored.
 * The return value is the 32-bit multiply-add over the final buffer digits
 * (7 digits max = 9,999,999). Keys come from the same BldLink source as
 * 1F3D:0259 (bld_link_key): the scripted [39F8] buffer or interactive
 * key_read. With no key source, or a dry one, the harness returns 0 instead
 * of blocking like the original. */
#define BLD_NUM_EDIT_KEYS 256u
static u32 bld_number_edit(BldState *st)
{
    char buf[8];
    u32 value = 0;
    unsigned len, n;
    BldLink *lk = st->link;
    int key;

    if (!lk || (lk->scripted ? !lk->key_buffer_read : !lk->key_read))
        return 0;
    buf[0] = '0';
    buf[1] = '\0';
    emit_event(st, BLD_EV_WINDOW_FG, 0xF5u, st->ip,
               (u16)(st->adapter == 0u ? 1u : 2u), 0u, NULL, 0u);
    for (n = 0; n < BLD_NUM_EDIT_KEYS; n++) {
        size_t blen = strlen(buf);
        /* 1543:0D3F: print the buffer at the saved cursor, then erase the
         * input rectangle through 1F3D:01FB(x1, y1, x2, y2, 0). */
        bld_disp_print(st, BLD_PRINT_NUM_EDIT_BUF, 0u, (const u8 *)buf,
                       blen);
        st->num_rect_x1 = (u16)((st->num_col_base + st->text_x) << 3);
        st->num_rect_y1 = (u16)((st->num_row_base + st->text_y) << 3);
        st->num_rect_x2 =
            (u16)(((st->num_col_base + st->num_width) << 3) - 1u);
        st->num_rect_y2 = (u16)(st->num_rect_y1 + 7u);
        key = bld_link_key(st);
        if (key < 0)
            return 0;        /* dry source: no-hang exit, nothing accepted */
        if (key == 0x0D)
            break;
        len = (unsigned)strlen(buf);
        if (key >= '0' && key <= '9') {
            if (len >= 7u)
                continue;
            if (buf[0] == '0')
                memmove(buf, buf + 1, len);      /* includes the NUL */
            len = (unsigned)strlen(buf);
            buf[len] = (char)key;
            buf[len + 1u] = '\0';
        } else if (key == 0x1B) {
            buf[0] = '0';
            buf[1] = '\0';
        } else if (key == 0x08) {
            if (len != 0u)
                buf[len - 1u] = '\0';
        }
    }
    if (n == BLD_NUM_EDIT_KEYS)
        return 0;            /* runaway key source guard, never blocks */
    for (n = 0; buf[n] != '\0'; n++)
        value = value * 10u + (u32)(buf[n] - '0');
    emit_event(st, BLD_EV_WINDOW_FG, 0xF5u, st->ip, 0x0Fu, 0u, NULL, 0u);
    return value;
}

/* Public entry to the internal 1543:0CDE editor (same key source and
 * geometry as the dispatcher uses). Returns the 32-bit value. */
u32 bld_number_input(BldState *st)
{
    return st ? bld_number_edit(st) : 0u;
}

/* 1543:0CDE numeric input editor (dx:ax result). number_cb is the host
 * override; NULL falls back to the internal editor above. */
static u32 bld_disp_number(BldState *st)
{
    if (st->number_cb)
        return st->number_cb(st->number_ctx);
    return bld_number_input(st);
}

/* 1E56:03F5 of a 207F:3BD2-formatted u32 (the original writes the text into
 * 3092:0x12 and prints that buffer). */
static void bld_disp_print_num32(BldState *st, u32 v)
{
    size_t n = bld_format_num32(st->fmt, sizeof st->fmt, v, 10u);
    bld_disp_print(st, BLD_PRINT_NUM32, 0u, (const u8 *)st->fmt, n);
}

/* 1F3D:0053: 207F:3BB6 signed 16-bit decimal into 3092:0x12, then 1E56:03F5. */
static void bld_disp_print_s16(BldState *st, s16 v)
{
    size_t n = bld_format_num16(st->fmt, sizeof st->fmt, (u16)v, 10u);
    bld_disp_print(st, BLD_PRINT_NUM16_SIGNED, 0u, (const u8 *)st->fmt, n);
}

/* 1F3D:00D5(str, col, row, fg, bg=0) direct text draw. */
static void bld_disp_draw(BldState *st, const u8 *str, size_t len, u16 col,
                          u16 row, u16 fg)
{
    emit_event_full(st, BLD_EV_DRAW_TEXT, 0xF5u, st->ip, col, row, fg, 0u,
                    str, len);
}

/* 1CD3:04AD (sell) / 1CD3:0725 (buy): stock trading. Both bodies prompt,
 * pick a stock with menu 7, read a u32 quantity from 1543:0CDE, clamp it to
 * the available credits (buy) or holding (sell), then move it between the
 * credit counter D370 and the holding D374+4*sel. No RNG. */
static int bld_stock_begin_prompts(BldState *st, int buy)
{
    unsigned i;
    if (buy) {
        if (st->credits == 0u) {          /* D370 | D372 */
            bld_disp_print(st, BLD_PRINT_STOCK_NEED_CASH, 0u,
                           s_stock_need_cash, sizeof s_stock_need_cash - 1u);
            return 0;
        }
    } else if (st->stock_count == 0u) {   /* [56AE]:E482 */
        bld_disp_print(st, BLD_PRINT_STOCK_NO_SELL, 0u, s_stock_no_sell,
                       sizeof s_stock_no_sell - 1u);
        return 0;
    }
    st->stock_buy = (u8)(buy ? 1u : 0u);
    emit_event(st, BLD_EV_CLEAR, 0xF5u, st->ip, 0u, 0u, NULL, 0u);
    if (buy)
        bld_disp_print(st, BLD_PRINT_STOCK_BUY_WHICH, 0u, s_stock_buy_which,
                       sizeof s_stock_buy_which - 1u);
    else
        bld_disp_print(st, BLD_PRINT_STOCK_SELL_WHICH, 0u, s_stock_sell_which,
                       sizeof s_stock_sell_which - 1u);
    for (i = 0; i < 3u; i++)               /* DS:0x4E7E far pointers */
        bld_disp_print(st, BLD_PRINT_STOCK_NAME, (u16)i,
                       (const u8 *)s_stock_names[i],
                       strlen(s_stock_names[i]));
    return 1;
}

static int bld_stock_after_menu(BldState *st, unsigned sel)
{
    u16 fg;
    u32 have;
    size_t n;
    st->stock_sel = (u8)sel;
    st->menu_sel[7] = (u16)sel;
    if (!st->stock_buy && bld_stock_get(st, sel) == 0u) {
        bld_disp_print(st, BLD_PRINT_STOCK_CANT_SELL, 0u, s_stock_cant_sell,
                       sizeof s_stock_cant_sell - 1u);
        return 0;
    }
    if (st->stock_buy)
        bld_disp_print(st, BLD_PRINT_STOCK_INVEST_HOW, 0u, s_stock_invest_how,
                       sizeof s_stock_invest_how - 1u);
    else
        bld_disp_print(st, BLD_PRINT_STOCK_SELL_HOW, 0u, s_stock_sell_how,
                       sizeof s_stock_sell_how - 1u);
    /* 00D5(account label, [56B4]:39A0, 0x17, 0x0F, 0); the column selector
     * identity is OPEN and staged as draw_col. */
    if (st->stock_buy)
        bld_disp_draw(st, s_stock_cbill_acct, sizeof s_stock_cbill_acct - 1u,
                      st->draw_col, 0x17u, 0x0Fu);
    else
        bld_disp_draw(st, s_stock_acct, sizeof s_stock_acct - 1u,
                      st->draw_col, 0x17u, 0x0Fu);
    fg = (st->adapter == 0u) ? 1u : 2u;    /* [56AC]:4FBA */
    have = st->stock_buy ? st->credits : bld_stock_get(st, sel);
    n = bld_format_num32(st->fmt, sizeof st->fmt, have, 10u);
    bld_disp_draw(st, (const u8 *)st->fmt, n, (u16)(0x27u - (u16)n), 0x17u,
                  fg);
    return 1;
}

static void bld_stock_finish(BldState *st, u32 qty)
{
    u32 have, hold;
    unsigned sel = st->stock_sel;
    int buy = st->stock_buy != 0;
    u16 fg;
    have = buy ? st->credits : bld_stock_get(st, sel); /* re-read at clamp */
    if (qty > have) {                     /* unsigned dx:ax compare */
        qty = have;
        if (buy)
            bld_disp_print(st, BLD_PRINT_STOCK_INVEST_ALL, 0u,
                           s_stock_invest_all, sizeof s_stock_invest_all - 1u);
        else
            bld_disp_print(st, BLD_PRINT_STOCK_SELL_ALL, 0u, s_stock_sell_all,
                           sizeof s_stock_sell_all - 1u);
    }
    if (qty == 0u) {
        if (buy)
            bld_disp_print(st, BLD_PRINT_STOCK_INVEST_NOTHING, 0u,
                           s_stock_invest_nothing,
                           sizeof s_stock_invest_nothing - 1u);
        else
            bld_disp_print(st, BLD_PRINT_STOCK_SELL_NOTHING, 0u,
                           s_stock_sell_nothing,
                           sizeof s_stock_sell_nothing - 1u);
        /* 0FDC:19E1 prints DS:0x1791. */
        bld_disp_print(st, BLD_PRINT_NOTHING_THIS_TIME, 0u,
                       s_nothing_this_time, sizeof s_nothing_this_time - 1u);
        return;
    }
    if (buy)
        bld_disp_print(st, BLD_PRINT_STOCK_INVESTED, 0u, s_stock_invested,
                       sizeof s_stock_invested - 1u);
    else
        bld_disp_print(st, BLD_PRINT_STOCK_SOLD, 0u, s_stock_sold,
                       sizeof s_stock_sold - 1u);
    fg = (st->adapter == 0u) ? 1u : 2u;
    emit_event(st, BLD_EV_WINDOW_FG, 0xF5u, st->ip, fg, 0u, NULL, 0u);
    bld_disp_print_num32(st, qty);
    if (buy)
        bld_disp_print(st, BLD_PRINT_STOCK_IN, 0u, s_stock_fg_in,
                       sizeof s_stock_fg_in - 1u);
    else
        bld_disp_print(st, BLD_PRINT_STOCK_OF, 0u, s_stock_fg_of,
                       sizeof s_stock_fg_of - 1u);
    bld_disp_print(st, BLD_PRINT_STOCK_NAME, (u16)sel,
                   (const u8 *)s_stock_names[sel], strlen(s_stock_names[sel]));
    if (buy)
        bld_disp_print(st, BLD_PRINT_STOCK_BALANCE, 0u, s_stock_balance,
                       sizeof s_stock_balance - 1u);
    else
        bld_disp_print(st, BLD_PRINT_STOCK_SELL_BALANCE, 0u,
                       s_stock_sell_balance,
                       sizeof s_stock_sell_balance - 1u);
    hold = bld_stock_get(st, sel);
    if (buy) {
        hold += qty;                      /* add es:[bx+D374] / adc D376 */
        st->credits -= qty;               /* sub D370 / sbb D372 */
    } else {
        hold -= qty;                      /* sub es:[bx+D374] / sbb D376 */
        st->credits += qty;               /* add D370 / adc D372 */
    }
    bld_stock_put(st, sel, hold);
    emit_event(st, BLD_EV_WINDOW_FG, 0xF5u, st->ip, fg, 0u, NULL, 0u);
    bld_disp_print_num32(st, hold);
    bld_disp_print(st, BLD_PRINT_STOCK_FG_DOT, 0u, s_stock_fg_dot,
                   sizeof s_stock_fg_dot - 1u);
    bld_disp_ui(st, BLD_UI_1631_1FDF, 0u);
}

static int bld_disp_stock(BldState *st, int buy)
{
    unsigned sel;
    u32 qty;

    if (!bld_stock_begin_prompts(st, buy))
        return 0;
    if (st->blocking_ui && st->resumable_active) {
        /* Real interactive loop: stage menu 7 (stock picker) for the host
         * and return wait; the loop feeds the chosen row and the 0CDE
         * digits through bld_stock_continue_menu/bld_stock_number_key. */
        st->stock_wait = BLD_STOCK_WAIT_MENU7;
        return 1;
    }
    sel = bld_disp_menu7(st);             /* 1E56:0B5E(7) */
    if (!bld_stock_after_menu(st, sel))
        return 0;
    qty = bld_disp_number(st);            /* 1543:0CDE */
    bld_stock_finish(st, qty);
    return 0;
}

int bld_stock_wait_kind(const BldState *st)
{
    return st ? (int)st->stock_wait : 0;
}

void bld_stock_continue_menu(BldState *st, int sel)
{
    if (!st || st->stock_wait != BLD_STOCK_WAIT_MENU7)
        return;
    if (sel < 0)
        sel = (int)BLD_MENU7_ROWS - 1;
    else if ((unsigned)sel >= BLD_MENU7_ROWS)
        sel = 0;
    if (!bld_stock_after_menu(st, (unsigned)sel)) {
        st->stock_wait = BLD_STOCK_WAIT_NONE;
        return;
    }
    st->stock_num_len = 1u;
    st->stock_num_buf[0] = '0';
    st->stock_num_buf[1] = '\0';
    /* 1543:0CDE entry: window fg 2 (1 on adapter 0); restored to 0x0F on
     * accept (below). The actual buffer display/erase is driven by the
     * loop pause with the same BldState.stock_num_buf bytes. */
    emit_event(st, BLD_EV_WINDOW_FG, 0xF5u, st->ip,
               (u16)(st->adapter == 0u ? 1u : 2u), 0u, NULL, 0u);
    st->stock_wait = BLD_STOCK_WAIT_NUMBER;
}

int bld_stock_number_key(BldState *st, int key)
{
    if (!st || st->stock_wait != BLD_STOCK_WAIT_NUMBER)
        return 0;
    if (key == 0x0D) {
        u32 v = 0u;
        unsigned i;
        for (i = 0; i < (unsigned)st->stock_num_len; i++)
            v = v * 10u + (u32)(st->stock_num_buf[i] - '0');
        emit_event(st, BLD_EV_WINDOW_FG, 0xF5u, st->ip, 0x0Fu, 0u,
                   NULL, 0u);
        st->stock_wait = BLD_STOCK_WAIT_NONE;
        bld_stock_finish(st, v);
        return 1;
    }
    if (key >= '0' && key <= '9') {
        if (st->stock_num_len < 7u) {
            if (st->stock_num_len != 0u && st->stock_num_buf[0] == '0') {
                memmove(st->stock_num_buf, st->stock_num_buf + 1u,
                        (size_t)st->stock_num_len);  /* copies NUL */
                st->stock_num_len--;
            }
            st->stock_num_buf[st->stock_num_len++] = (char)key;
            st->stock_num_buf[st->stock_num_len] = '\0';
        }
        return 0;
    }
    if (key == 0x1B) {
        st->stock_num_buf[0] = '0';
        st->stock_num_buf[1] = '\0';
        st->stock_num_len = 1u;
        return 0;
    }
    if (key == 0x08) {
        if (st->stock_num_len != 0u) {
            st->stock_num_len--;
            st->stock_num_buf[st->stock_num_len] = '\0';
        }
        return 0;
    }
    return 0;
}

/* 1CD3:0EF3 (file 0x19023): personal armour repair for unit slot bD31A.
 * Tables: DS:0x4DDC (max) and DS:0x4F3E (cost/point), both indexed type-1.
 * The original indexes aC614 and the DS tables unchecked; out-of-range slot
 * or type is guarded here (OPEN, no writes). No RNG. */
static void bld_disp_armor(BldState *st, void *ctx)
{
    int sel = (int)(s8)st->state[BLD_STATE_31A];  /* bD31A */
    s16 si = (s16)(sel * (s16)BLD_UNIT_STRIDE);   /* imul word */
    int type, idx;
    s16 cur, max, diff, cost;
    int done = 0;

    if (si < 0 || (unsigned)si + BLD_UNIT_STRIDE > sizeof st->units)
        return;                                  /* OPEN: adjacent memory */
    type = (int)(s8)st->units[(unsigned)si + 0x0Du]; /* C621 -> type */
    idx = type - 1;
    cur = (s16)(s8)st->units[(unsigned)si + 0x0Eu];  /* C622 -> current */
    if (idx < -1 || idx > 5)
        return;                  /* OPEN: DS:4DDC/4F3E beyond verified bytes */
    max = (idx < 0) ? 0 : (s16)(s8)s_armor_pts_max[idx];
    if (max == cur) {
        bld_disp_print(st, BLD_PRINT_ARMOR_NEW, 0u, s_armor_new,
                       sizeof s_armor_new - 1u);
        bld_disp_keywait(st);    /* 1F3D:0259 */
        return;
    }
    bld_disp_print(st, BLD_PRINT_ARMOR_LOST, 0u, s_armor_lost,
                   sizeof s_armor_lost - 1u);
    diff = (s16)(max - cur);
    if (cur == 0) {
        bld_disp_print(st, BLD_PRINT_ARMOR_ALL, 0u, s_armor_all,
                       sizeof s_armor_all - 1u);
    } else {
        bld_disp_print_s16(st, diff);   /* 1F3D:0053 */
        bld_disp_print(st, BLD_PRINT_ARMOR_POINTS, 0u, s_armor_points,
                       sizeof s_armor_points - 1u);
    }
    bld_disp_print(st, BLD_PRINT_ARMOR_COST_INTRO, 0u, s_armor_cost_intro,
                   sizeof s_armor_cost_intro - 1u);
    cost = (s16)((s16)(s8)((idx < 0) ? 0u : s_armor_cost[idx]) * diff);
    bld_disp_print_s16(st, cost);
    bld_disp_print(st, BLD_PRINT_ARMOR_CBILLS_HAVE, 0u, s_armor_cbills_have,
                   sizeof s_armor_cbills_have - 1u);
    (void)bld_dispatch_state(ctx, 0x0Au, st);   /* nested 1CD3:0004(0x0A) */
    bld_disp_print(st, BLD_PRINT_ARMOR_REPAIR_Q, 0u, s_armor_repair_q,
                   sizeof s_armor_repair_q - 1u);
    if (st->yesno_cb && st->yesno_cb(st->cb_ctx) == 0)
        return;                  /* 0800:1A13(1): No */
    while (diff != 0) {
        s16 c = (idx < 0) ? (s16)0 : (s16)(s8)s_armor_cost[idx];
        u32 cu = (u32)(s32)c;     /* cwd: unsigned 32-bit compare */
        u8 *p;
        if (cu > st->credits)
            break;
        done = 1;
        diff = (s16)((u16)diff - 1u);
        st->credits -= cu;       /* sub D370 / sbb D372 */
        p = bld_unit_mut(st, (u8)sel, 0x0Eu);
        if (p)
            (*p)++;              /* inc byte [bx+C622] */
        bld_disp_ui(st, BLD_UI_1631_1FDF, 0u);
    }
    if (diff != 0) {
        bld_disp_print(st, BLD_PRINT_ARMOR_NOT_ENOUGH, 0u, s_armor_not_enough,
                       sizeof s_armor_not_enough - 1u);
        if (done)
            bld_disp_print(st, BLD_PRINT_ARMOR_FINISHED, 0u, s_armor_finished,
                           sizeof s_armor_finished - 1u);
        else
            bld_disp_print(st, BLD_PRINT_ARMOR_PATCHED, 0u, s_armor_patched,
                           sizeof s_armor_patched - 1u);
    } else {
        bld_disp_print(st, BLD_PRINT_ARMOR_GOOD_NEW, 0u, s_armor_good_new,
                       sizeof s_armor_good_new - 1u);
    }
    bld_disp_keywait(st);
}

/* --- F5 dispatch room push/pop (cases 0x21/0x22, 1CD3:1052/105A bodies
 * 0FDC:1C9B / 0FDC:1A26; verified from the EXE bytes 2026-12-19) --- */

/* DS:0x17A5 file 0x3B955 (39 B): party-mech menu prompt printed by
 * 0FDC:1A26 (1A77) before the 1467:0B98 menu. The trailing CR advances the
 * text cursor Y like 03F5's 0x0D handler. */
static const u8 s_room_prompt[] = "Which 'Mech will you take into combat?\r";

/* [54B0]:02F0 mech template: [54B0] holds 0x27E8 (DS:0x54B0 file 0x3F660)
 * and the loader adds segment 0x17D, so runtime 2965:02F0 = EXE file
 * 0x2B570. One 0x7D-byte story record: "LOCUST         " + stats, with
 * +0x79 = 0 (pilot id), +0x7A = 0xFF and +0x7B = 0. 0FDC:1C9B copies all
 * 0x7D bytes over story slot 0; case 0x01 picks this record for D30E == 0.
 * FNV-1a/32 of the 0x7D bytes: 0x74bf06d6. */
static const u8 s_mech_locust[BLD_STORY_STRIDE] = {
    0x4Cu, 0x4Fu, 0x43u, 0x55u, 0x53u, 0x54u, 0x20u, 0x20u, 0x20u, 0x20u,
    0x20u, 0x20u, 0x20u, 0x20u, 0x20u, 0x00u, 0x14u, 0x04u, 0x08u, 0x08u,
    0x08u, 0x0Au, 0x04u, 0x08u, 0x08u, 0x02u, 0x02u, 0x02u, 0x03u, 0x05u,
    0x04u, 0x03u, 0x06u, 0x03u, 0x05u, 0x04u, 0xCFu, 0xCFu, 0x06u, 0x64u,
    0x64u, 0xFFu, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x08u,
    0x00u, 0x18u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x22u, 0x00u,
    0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x18u, 0x00u, 0x00u, 0x00u, 0x00u,
    0x00u, 0x00u, 0x22u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x22u,
    0x00u, 0x22u, 0x00u, 0x11u, 0x00u, 0x00u, 0x04u, 0x08u, 0x08u, 0x08u,
    0x0Au, 0x04u, 0x08u, 0x08u, 0x02u, 0x02u, 0x02u, 0x03u, 0x05u, 0x04u,
    0x03u, 0x06u, 0x03u, 0x05u, 0x04u, 0xCFu, 0xCFu, 0x64u, 0x64u, 0xFFu,
    0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u,
    0x01u, 0x00u, 0xFFu, 0x00u, 0x00u
};

/* [54B0]:036D WASP story template (runtime 2965:036D = EXE file 0x2B5ED):
 * "WASP           " + stats, +0x79 = 0, +0x7A = 0xFF, +0x7B = 1.
 * Case 0x01 uses it for D30E == 1 and every D30E >= 3 (the code only
 * overrides the pointer for 0 and 2). FNV-1a/32: 0x1059981c. */
static const u8 s_mech_wasp[BLD_STORY_STRIDE] = {
    0x57u, 0x41u, 0x53u, 0x50u, 0x20u, 0x20u, 0x20u, 0x20u, 0x20u, 0x20u,
    0x20u, 0x20u, 0x20u, 0x20u, 0x20u, 0x00u, 0x14u, 0x04u, 0x06u, 0x05u,
    0x04u, 0x06u, 0x04u, 0x06u, 0x05u, 0x02u, 0x04u, 0x02u, 0x03u, 0x05u,
    0x04u, 0x03u, 0x06u, 0x03u, 0x05u, 0x04u, 0xFFu, 0xFFu, 0x04u, 0xFFu,
    0x32u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x06u,
    0x06u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x22u, 0x22u,
    0x22u, 0x00u, 0x00u, 0x00u, 0x00u, 0x11u, 0x00u, 0x00u, 0x00u, 0x00u,
    0x00u, 0x00u, 0x22u, 0x22u, 0x22u, 0x00u, 0x00u, 0x00u, 0x00u, 0x1Eu,
    0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x04u, 0x06u, 0x05u, 0x04u,
    0x06u, 0x04u, 0x06u, 0x05u, 0x02u, 0x04u, 0x02u, 0x03u, 0x05u, 0x04u,
    0x03u, 0x06u, 0x03u, 0x05u, 0x04u, 0xFFu, 0xFFu, 0xFFu, 0x32u, 0x00u,
    0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u,
    0x01u, 0x00u, 0xFFu, 0x01u, 0x00u
};

/* [54B0]:04E4 CHAMELEON story template (runtime 2965:04E4 = EXE file
 * 0x2B764): "CHAMELEON      " + stats, +0x79 = 0, +0x7A = 0xFF,
 * +0x7B = 0xC8 (200). Case 0x01 uses it only for D30E == 2. FNV-1a/32:
 * 0x0f31c3b9. */
static const u8 s_mech_chameleon[BLD_STORY_STRIDE] = {
    0x43u, 0x48u, 0x41u, 0x4Du, 0x45u, 0x4Cu, 0x45u, 0x4Fu, 0x4Eu, 0x20u,
    0x20u, 0x20u, 0x20u, 0x20u, 0x20u, 0x00u, 0x32u, 0x0Au, 0x0Au, 0x0Cu,
    0x09u, 0x10u, 0x0Au, 0x0Au, 0x0Cu, 0x02u, 0x03u, 0x02u, 0x00u, 0x00u,
    0x00u, 0x01u, 0x01u, 0x00u, 0x00u, 0x00u, 0xFFu, 0xFFu, 0x00u, 0xFFu,
    0xFFu, 0xFFu, 0xFFu, 0xFFu, 0xFFu, 0xFFu, 0x64u, 0x64u, 0x00u, 0x06u,
    0x06u, 0x11u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x10u, 0x10u,
    0x22u, 0x22u, 0x22u, 0x00u, 0x00u, 0x12u, 0x11u, 0x00u, 0x00u, 0x00u,
    0x00u, 0x00u, 0x10u, 0x10u, 0x22u, 0x22u, 0x22u, 0x00u, 0x00u, 0x22u,
    0x22u, 0x22u, 0x22u, 0x18u, 0x18u, 0x00u, 0x0Au, 0x0Au, 0x0Cu, 0x09u,
    0x10u, 0x0Au, 0x0Au, 0x0Cu, 0x02u, 0x03u, 0x02u, 0x00u, 0x00u, 0x00u,
    0x01u, 0x01u, 0x00u, 0x00u, 0x00u, 0xFFu, 0xFFu, 0xFFu, 0xFFu, 0xFFu,
    0xFFu, 0xFFu, 0xFFu, 0xFFu, 0x64u, 0x64u, 0x00u, 0x00u, 0x00u, 0x00u,
    0x01u, 0x00u, 0xFFu, 0xC8u, 0x00u
};

/* Shared tail of 0FDC:1C9B / 0FDC:1A26 (1CE4/1AE9 loop slot 1..7):
 * unit[slot]+0xC = 3 and unit[slot-1]+0xC = 3 (C620/C60F with the 0x11
 * stride: the union makes all 8 slots' +0xC 3), then unit[slot] byte 0 goes
 * to the 3FE9 backup and the slot byte becomes 0xFF. Slot 0 byte 0 is
 * never touched. */
static void bld_disp_room_units(BldState *st)
{
    unsigned i;
    /* Active bound: 0FDC:1CE4/1AE9 loops slots 1..7 (8 records total). */
    for (i = 1; i < BLD_ACTIVE_UNITS; i++) {
        size_t o = (size_t)i * BLD_UNIT_STRIDE;
        st->units[o + 0x0Cu] = 3u;             /* C620[slot] */
        st->units[o - BLD_UNIT_STRIDE + 0x0Cu] = 3u; /* C60F[slot] */
        st->room.unit_backup[i] = st->units[o]; /* a3FE9 */
        st->units[o] = (u8)BLD_UNIT_EMPTY;      /* C614[slot] = 0xFF */
    }
}

/* 0FDC:1C9B (1CD3:1052 case 0x21): push the room. story[0] is backed up to
 * 2A0F:3780 and replaced by the LOCUST template, units are aliased/cleared
 * and room_active becomes 1. No arguments, UI or RNG. */
static void bld_disp_room_push(BldState *st)
{
    unsigned i;
    for (i = 0; i < BLD_STORY_STRIDE; i++) {
        st->room.story_backup[i] = st->room.story[0][i];
        st->room.story[0][i] = s_mech_locust[i];
    }
    bld_disp_room_units(st);
    st->room.room_active = 1u;                 /* 2A0F:E48E word */
}

/* DS:0x2900 (file 0x3CAB0) "'s " printed between the pilot and mech name
 * by the 1467:0B98 party-menu formatter. */
static const u8 s_party_pilot_suffix[] = "'s ";

/* 1467:0B98 per-candidate formatter (file 0x10608):
 *   pilot = DS:0x1CA[story[slot][0x79]]        (03F5; 0x79 zero-extended)
 *   03F5("'s ")                                (DS:0x2900)
 *   D324 == 0: 03F5(story[slot])               (from offset 0 to NUL)
 *   D324 != 0: 03F5(buffer) where buffer[0] = D452[slot] (stored char) and
 *              buffer+1 = strcpy(story[slot] + 1) (207F:3B68), reconstructing
 *              the mech name whose first byte was saved off into D452.
 * then 1CD3:181E prints the line break. The original strcpy/03F5 are
 * unbounded; C bounds both strings at the 0x7D story stride (OPEN guard). */
static void bld_party_print_candidate(BldState *st, unsigned slot)
{
    const u8 *s;
    size_t n;
    if (slot >= BLD_STORY_CAP)
        return;
    s = st->room.story[slot];
    bld_disp_pilot(st, (int)s[0x79u]);
    bld_disp_print(st, BLD_PRINT_ROOM_PILOT_SUFFIX, 0u,
                   s_party_pilot_suffix,
                   sizeof s_party_pilot_suffix - 1u);
    if (st->state[0x18u] == 0u) {
        n = 0;
        while (n < BLD_STORY_STRIDE && s[n] != 0u)
            n++;
        bld_disp_print(st, BLD_PRINT_ROOM_MECH, (u16)slot, s, n);
    } else {
        u8 buf[BLD_STORY_STRIDE + 1u];
        buf[0] = st->room.stored[slot];
        n = 1;
        while (n < BLD_STORY_STRIDE && s[n] != 0u) {
            buf[n] = s[n];
            n++;
        }
        buf[n] = 0u;
        bld_disp_print(st, BLD_PRINT_ROOM_MECH, (u16)slot, buf, n);
    }
    bld_disp_print(st, BLD_PRINT_NEWLINE, 0u, s_newline,
                   sizeof s_newline - 1u);
}

/* 1467:0B98 (file 0x10608; called at 0FDC:1A84 as 0C67:0B98): party-mech
 * menu. State modelled exactly: D558[4] zeroed; cur_story (2A0F:0068) = 0;
 * candidates from stored[i] (state[0x18] != 0) or story[i][0] != 0xFF;
 * cur_story = D558[0]; menu17_top = text_y ([2A0F:374E]); per candidate
 * pilot + "'s " + mech-name print (see bld_party_print_candidate) + newline
 * (1CD3:181E); menu17_rows = count; menu record 0x17 +8 = 0; sel =
 * 1E56:0B5E(0x17) (menu_cb, NULL = 0); cur_story = D558[sel];
 * menu17_top = 1. */
static void bld_disp_party_menu(BldState *st)
{
    u8 list[BLD_ACTIVE_STORY];   /* D558[4] list; 1467:0B98 loops 4 */
    unsigned count = 0, i;
    int sel;

    for (i = 0; i < BLD_ACTIVE_STORY; i++)
        list[i] = 0u;
    st->room.cur_story = 0u;
    if (st->state[0x18u] != 0u) {              /* D324 */
        for (i = 0; i < BLD_ACTIVE_STORY; i++)
            if (st->room.stored[i] != 0xFFu)
                list[count++] = (u8)i;
    } else {
        for (i = 0; i < BLD_ACTIVE_STORY; i++)
            if (st->room.story[i][0] != 0xFFu)
                list[count++] = (u8)i;
    }
    st->room.cur_story = list[0];              /* cbw D558[0], 0 when empty */
    st->menu17_top = st->text_y;               /* [56B6]:0202 = [374E] */
    for (i = 0; i < count; i++) {
        st->room.cur_story = list[i];          /* stored per printed row */
        bld_party_print_candidate(st, list[i]);
    }
    st->menu17_rows = (u16)count;              /* [56B6]:0206 */
    st->menu_sel[0x17u] = 0u;                  /* [56B6]:0208 = 0 */
    sel = st->menu_cb ? st->menu_cb(st->cb_ctx, 0x17u) : 0;
    if (sel >= 0 && (unsigned)sel < BLD_ACTIVE_STORY) {
        st->room.cur_story = list[sel];
        st->menu_sel[0x17u] = (u16)sel;        /* 0B5E stores the row */
    } else {
        /* Original reads D558[sel] unchecked (the list is 4 bytes): OPEN. */
        st->room.cur_story = 0u;
    }
    st->menu17_top = 1u;                       /* [56B6]:0202 = 1 */
}

/* 0FDC:1A26 (1CD3:105A case 0x22): pop the room. Saves +0x79/+0x7A of all
 * four story slots, shows the prompt and party menu, swaps the selected
 * slot into story[0] (byte 0 from D452), aliases/clears the units, sets
 * C79D = 0 / C79E = 0xFF and clears room_active. No arguments, no RNG. */
static void bld_disp_room_pop(BldState *st)
{
    unsigned i;
    unsigned slot;
    for (i = 0; i < BLD_ACTIVE_STORY; i++) {   /* 1A3D loops 4 */
        st->room.saved_primary[i] = st->room.story[i][0x79];
        st->room.saved_secondary[i] = st->room.story[i][0x7A];
    }
    emit_event(st, BLD_EV_CLEAR, 0xF5u, st->ip, 0, 0, NULL, 0); /* 1E56:0388 */
    bld_disp_print(st, BLD_PRINT_ROOM_PROMPT, 0u, s_room_prompt,
                   sizeof s_room_prompt - 1u);                  /* 1A77 */
    bld_disp_party_menu(st);                                    /* 1A84 */
    slot = st->room.cur_story;   /* guarded to 0..3 by the menu model */
    if (slot >= BLD_ACTIVE_STORY) /* original indexes 8 slots unchecked: OPEN */
        slot = 0u;
    for (i = 0; i < BLD_STORY_STRIDE; i++) {
        st->room.story_backup[i] = st->room.story[0][i];
        st->room.story[0][i] = st->room.story[slot][i];
    }
    st->room.story[0][0] = st->room.stored[slot];  /* C724 = D452[cur] */
    bld_disp_room_units(st);
    st->room.story[0][0x79] = 0u;                  /* C79D */
    st->room.story[0][0x7A] = 0xFFu;               /* C79E */
    st->room.room_active = 0u;                    /* 2A0F:E48E */
}

/* 0FDC:1B41 (file 0xCD01): room restore helper (case 0x23's normal-path
 * tail; the case itself is not implemented). No arguments, UI or RNG. */
void bld_room_restore(BldState *st)
{
    unsigned i;
    unsigned slot;

    if (!st)
        return;
    if (st->room.room_active != 0u) {
        /* E48E != 0: only story[0] comes back from the 3780 backup. */
        for (i = 0; i < BLD_STORY_STRIDE; i++)
            st->room.story[0][i] = st->room.story_backup[i];
    } else {
        slot = st->room.cur_story;   /* 2A0F:0068, word */
        /* Original: imul word [0068] and story[slot] unchecked; aD452 is
         * modelled as its 4 party bytes, so the guard keeps slot 0..3
         * (OPEN beyond). */
        if (slot >= BLD_ACTIVE_STORY)
            slot = 0u;
        /* story[slot] = story[0] (byte-wise; slot 0 is a self-copy). */
        for (i = 0; i < BLD_STORY_STRIDE; i++)
            st->room.story[slot][i] = st->room.story[0][i];
        if (st->room.story[0][0] == 0xFFu)     /* cmp byte es:[C724],0FFh */
            st->room.stored[slot] = 0xFFu;     /* aD452[cur] */
        st->room.story[slot][0] = 0xFFu;       /* mov byte es:[bx+C724],0FFh */
        if (slot != 0u) {                     /* cmp word es:[0068],0 */
            for (i = 0; i < BLD_STORY_STRIDE; i++)
                st->room.story[0][i] = st->room.story_backup[i];
        }
        /* 1C20 loop i<4: restore +0x79/+0x7A from 430E/3FFA. */
        for (i = 0; i < BLD_ACTIVE_STORY; i++) {
            st->room.story[i][0x79] = st->room.saved_primary[i];
            st->room.story[i][0x7A] = st->room.saved_secondary[i];
        }
    }
    /* 1C5B tail (both branches), slots 1..7: unit[slot]+0xC = 8 and
     * unit[slot-1]+0xC = 8 (all 8 slots' +0xC become 8), then unit[slot]
     * byte 0 = 3FE9[slot]; slot 0 byte 0 is never touched. */
    for (i = 1; i < BLD_ACTIVE_UNITS; i++) {
        size_t o = (size_t)i * BLD_UNIT_STRIDE;
        st->units[o + 0x0Cu] = 8u;                  /* C620[slot] */
        st->units[o - BLD_UNIT_STRIDE + 0x0Cu] = 8u; /* C60F[slot] */
        st->units[o] = st->room.unit_backup[i];      /* C614[slot] */
    }
}

/* --- F5 dispatch hospital (case 0x18 + 1431:000A; see bld.h) --- */

/* 0800:19F3 (1D6): do { ax = 207F:0BC0() & 7 } while (ax > 5); return
 * ax + 1. Every raw draw counts, rejections included. */
static u16 bld_disp_d6(BldState *st)
{
    u8 v;
    do {
        v = (u8)(bld_rng_draw(st) & 7u);
    } while (v > 5u);
    return (u16)v + 1u;
}

/* 1F3D:086A: 1F3D:0006(0x32) = 50 display retraces, then 0800:2A2B drains
 * pending keys. */
static void bld_disp_delay(BldState *st)
{
    bld_wait_frames(st, 50u);
    bld_link_drain(st);
}

/* 1CD3:17C6 (file 0x198F6): select window 7, clear it, frame 0. */
static void bld_disp_window7_reset(BldState *st)
{
    emit_event(st, BLD_EV_WINDOW, 0xF5u, st->ip, 7u, 0u, NULL, 0u);
    emit_event(st, BLD_EV_CLEAR, 0xF5u, st->ip, 0u, 0u, NULL, 0u);
    emit_event(st, BLD_EV_FRAME, 0xF5u, st->ip, 0u, 0u, NULL, 0u);
}

/* 1431:000A(level) (file 0xF71A): hospital treatment.
 * level = [bp+6h]: 0 = free (doctor on staff), 1..7 = paid fee tier.
 * D335 (state[0x29]) != 0 is a cooldown: window-7 reset + wounded/none
 * message + 50-frame delay + key wait, then return (D335 unchanged).
 * Otherwise find the doctor (occupied unit with the strictly greatest
 * signed Medical skill C61E = record +0xA; slot 0 when none), run the
 * nested wounded scan 1CD3:0004(0x17) into D325 (state[0x19]), bail when
 * nobody is wounded (silent when paid; window-7 reset + message + key
 * drain + key wait when free), then show the treatment window, print the
 * sentences and heal every occupied wounded unit:
 *   C623 (+0xF) = min(C623 + mult*sum(1D6), 10*C615 (+1)).
 * On the heal tail: fg 0x0F, 50-frame delay + drain, "\rPress a key." +
 * key wait, roster summary 0800:4CAC(0) (UI request; the loop runs the
 * M2.3a panel body) and
 * D335 = 0x3F. The 1D6 rolls are the only RNG draws (shared roller). */
static void bld_disp_hospital(BldState *st, s16 level)
{
    unsigned i;
    s16 doctor_skill = 0;   /* [bp-0Ch] */
    unsigned doctor = 0;    /* [bp-6h] */
    unsigned treat;         /* [bp-8h] */
    s16 skill;              /* [bp-0Ch] at the text/dice reads */

    if (st->state[BLD_STATE_335] != 0u) {   /* cmp byte es:[D335],0 */
        int wounded = 0;                    /* [bp-2h] */
        bld_disp_window7_reset(st);         /* 1431:02FB -> 1CD3:17C6 */
        for (i = 0; i < BLD_ACTIVE_UNITS && !wounded; i++) {
            const u8 *rec = st->units + (size_t)i * BLD_UNIT_STRIDE;
            if (rec[0] == (u8)BLD_UNIT_EMPTY)
                continue;
            if ((s16)(s8)rec[0x0Fu] != (s16)(10 * (s8)rec[1]))
                wounded = 1;               /* 1431:0331 */
        }
        if (wounded)
            bld_disp_print(st, BLD_PRINT_HOSP_MORE_TIME, 0u,
                           s_hosp_more_time, sizeof s_hosp_more_time - 1u);
        else
            bld_disp_print(st, BLD_PRINT_HOSP_NOBODY_CF, 0u,
                           s_hosp_nobody_cf, sizeof s_hosp_nobody_cf - 1u);
        bld_disp_delay(st);                /* 1CD3:17EA tail */
        bld_disp_keywait(st);              /* 1F3D:0259 */
        return;
    }
    /* Doctor scan slots 0..7: occupied, strictly greater signed +0xA. */
    for (i = 0; i < BLD_ACTIVE_UNITS; i++) {
        const u8 *rec = st->units + (size_t)i * BLD_UNIT_STRIDE;
        if (rec[0] == (u8)BLD_UNIT_EMPTY)
            continue;
        if (doctor_skill < (s16)(s8)rec[0x0Au]) {
            doctor = i;                    /* [bp-6h] = slot */
            doctor_skill = (s16)(s8)rec[0x0Au];
        }
    }
    (void)bld_dispatch_state(NULL, 0x17u, st); /* nested 1CD3:0004(0x17) */
    if (st->state[BLD_STATE_325] == 0u) {       /* cmp byte es:[D325],0 */
        if (level != 0)
            return;                        /* 1431:02DC paid silent return */
        bld_disp_window7_reset(st);
        bld_disp_print(st, BLD_PRINT_HOSP_NOBODY_91, 0u, s_hosp_nobody_91,
                       sizeof s_hosp_nobody_91 - 1u);
        bld_link_drain(st);                /* 0800:2A2B */
        bld_disp_keywait(st);
        return;
    }
    /* Treatment window: 1E56:0281(1), 1E56:0004(1), 1E56:0388. */
    emit_event(st, BLD_EV_WINDOW, 0xF5u, st->ip, 1u, 0u, NULL, 0u);
    emit_event(st, BLD_EV_FRAME, 0xF5u, st->ip, 1u, 0u, NULL, 0u);
    emit_event(st, BLD_EV_CLEAR, 0xF5u, st->ip, 0u, 0u, NULL, 0u);
    treat = 1u;
    if (st->training_complete)             /* bD450 */
        treat++;
    if (doctor_skill >= 3 && st->milestone) /* bD451 */
        treat = 3u;
    skill = doctor_skill;
    if (level != 0) {                      /* cmp word [bp+6h],0 */
        treat = 2u;
        if (level > 2)
            treat = 4u;
        bld_disp_print(st, BLD_PRINT_HOSP_DOCTOR, 0u, s_hosp_doctor,
                       sizeof s_hosp_doctor - 1u);
        skill = level;                     /* mov [bp-0Ch],[bp+6h] */
    } else {
        /* DS:0x1CA[unit[doctor].byte0] via [5524] */
        bld_disp_pilot(st,
                       (int)(s8)st->units[(size_t)doctor * BLD_UNIT_STRIDE]);
    }
    if (skill == 0) {
        bld_disp_print(st, BLD_PRINT_HOSP_FUMBLES, 0u, s_hosp_fumbles,
                       sizeof s_hosp_fumbles - 1u);
    } else {
        bld_disp_print(st, BLD_PRINT_HOSP_USES_HIS, 0u, s_hosp_uses_his,
                       sizeof s_hosp_uses_his - 1u);
        if (skill >= 5) {
            bld_disp_print(st, BLD_PRINT_HOSP_LEVEL_TEXT, 0x25EEu,
                           (const u8 *)s_hosp_skill_high,
                           strlen(s_hosp_skill_high));
        } else if (skill > 0) {
            /* Pointer slot: 0x25DE+4*n for n<3, 0x25DA+4*n for n 3..4. */
            u16 slot = (u16)(((skill < 3) ? 0x25DEu : 0x25DAu) +
                            4u * (u16)skill);
            const char *txt = s_hosp_skill_text[skill];
            bld_disp_print(st, BLD_PRINT_HOSP_LEVEL_TEXT, slot,
                           (const u8 *)txt, strlen(txt));
        } else {
            /* Unreachable: the max scan never goes negative and a paid
             * level <= 0 is the free branch. No string is invented. */
            bld_disp_print(st, BLD_PRINT_HOSP_LEVEL_TEXT, 0u, NULL, 0u);
        }
        bld_disp_print(st, BLD_PRINT_HOSP_SKILL_HIS, 0u, s_hosp_skill_his,
                       sizeof s_hosp_skill_his - 1u);
        {
            /* treat is 1..4 by construction (1/2/3 free, 2/4 paid). */
            unsigned ti = (treat < 5u) ? treat : 0u;
            bld_disp_print(st, BLD_PRINT_HOSP_TREAT_TEXT,
                           (u16)(0x25EEu + 4u * treat),
                           (const u8 *)s_hosp_treat_text[ti],
                           strlen(s_hosp_treat_text[ti]));
        }
    }
    bld_disp_print(st, BLD_PRINT_HOSP_ASSIST, 0u, s_hosp_assist,
                   sizeof s_hosp_assist - 1u);
    /* 0800:28A2: [5388]:37FE = 0x0A, or 1 when [53A0]:4FBA (adapter) == 0. */
    emit_event(st, BLD_EV_WINDOW_FG, 0xF5u, st->ip,
               (st->adapter == 0u) ? 1u : 0x0Au, 0u, NULL, 0u);
    /* Heal loop slots 0..7 (1431:020A..0210 bound, 0213 body). */
    for (i = 0; i < BLD_ACTIVE_UNITS; i++) {
        u8 *rec = st->units + (size_t)i * BLD_UNIT_STRIDE;
        s16 cap, cur, total, sum;
        unsigned dindex, mult, count;
        u8 raw;
        if (rec[0] == (u8)BLD_UNIT_EMPTY)
            continue;
        cap = (s16)(10 * (s8)rec[1]);       /* imul byte C615 */
        cur = (s16)(s8)rec[0x0Fu];          /* cbw C623 */
        if (cur == cap)
            continue;                      /* full: no message, no heal */
        bld_disp_print(st, BLD_PRINT_NEWLINE, 0u, s_newline,
                       sizeof s_newline - 1u);
        bld_disp_pilot(st, (int)(s8)rec[0]);
        bld_disp_print(st, BLD_PRINT_HOSP_HEALING, 0u, s_hosp_healing,
                       sizeof s_hosp_healing - 1u);
        dindex = (unsigned)(s16)(4 * skill + (s16)treat);
        if (dindex >= sizeof s_hospital_dice)
            continue;   /* OPEN: the original reads adjacent DS memory */
        raw = s_hospital_dice[dindex];
        mult = 1u;
        count = raw;
        if ((raw & 0xF0u) != 0u) {
            mult = (unsigned)(raw >> 4);
            count = raw & 0x0Fu;
        }
        total = 0;
        while (count-- > 0u)                /* 1431:01BC do-while */
            total = (s16)(total + (s16)bld_disp_d6(st));
        total = (s16)(total * (s16)mult);   /* imul word [bp-2] */
        sum = (s16)(cur + total);
        if (sum > cap)                     /* jle 01F5 */
            sum = cap;
        rec[0x0Fu] = (u8)sum;               /* mov es:[bx+C623],cl */
    }
    emit_event(st, BLD_EV_WINDOW_FG, 0xF5u, st->ip, 0x0Fu, 0u, NULL, 0u);
    bld_disp_delay(st);                    /* 1F3D:086A */
    bld_disp_print(st, BLD_PRINT_PRESS_KEY, 0u, s_press_key,
                   sizeof s_press_key - 1u); /* 0800:2A4F */
    bld_disp_keywait(st);                  /* 0800:2A4F tail 1F3D:0259 */
    bld_disp_ui(st, BLD_UI_0800_4CAC, 0u);  /* 0800:4CAC(0): panel */
    st->state[BLD_STATE_335] = 0x3Fu;       /* mov byte es:[D335],3Fh */
}

/* Public SPACE-menu entry for 1431:000A(0) (0800:2D72 calls the same helper
 * with argument 0 as F5 case 0x18's free branch; 2D72 has no other tail than
 * 2D9F -> 1F3D:06C3). The body and event/RNG/wait behaviour are shared. */
int bld_hospital_free(BldState *st)
{
    if (!st)
        return 0;
    bld_disp_hospital(st, 0);
    return 1;
}

/* --- F5 dispatch heavy cases (0x01 enter building, 0x29 combat equip;
 * verified EXE bytes 2026-12-19 against reko/segments/UNBTECH_1CD3.asm and
 * UNBTECH_0FDC.asm, cross-checked against the raw EXE) ---
 * DS-relative data: file = DS + 0x3A1B0. */
static const u8 s_combat_drop_intro[] =
    "Do you want to drop your ";                      /* DS:0x4D8A file 0x3EE3A (25 B) */
static const u8 s_combat_laser_q[] =
    " and take the Laser Rifle?";                     /* DS:0x4DA4 file 0x3EE54 (26 B) */
static const u8 s_equip_give[] = "Give ";             /* DS:0x16AE file 0x3B85E (5 B) */
static const u8 s_equip_to[] = " to:\r";              /* DS:0x16B4 file 0x3B864 (5 B) */
static const u8 s_equip_drop_it[] = "Drop it";        /* DS:0x16BA file 0x3B86A (7 B) */
static const u8 s_equip_already[] =
    "He already has that weapon.";                   /* DS:0x16C2 file 0x3B872 (25 B) */

/* --- F5 dispatch case 0x0C (0FDC:17B9 building talk, append-only; all
 * bytes verified 2026-12-19 against UNBTECH.exe, DS-relative data:
 * file = DS + 0x3A1B0). --- */
static const u8 s_nobody_interested[] =
    "Nobody here seems interested in talking to you."; /* DS:0x16DE file 0x3B88E (47 B) */
static const u8 s_look_around[] =
    "You look around and see:\r";                     /* DS:0x170E file 0x3B8BE (25 B) */
static const u8 s_done[] = "Done";                     /* DS:0x1728 file 0x3B8D8 (4 B) */
static const u8 s_hi_jason[] =
    "Hi, Jason, how are you?  I just stopped in here to "; /* DS:0x172D file 0x3B8DD (51 B) */
static const u8 s_after_here[] =
    "  After I'm done here, I'm going over to the ";   /* DS:0x1761 file 0x3B911 (45 B) */
static const u8 s_period[] = ".";                      /* DS:0x178F file 0x3B93F (1 B) */
/* DS:0x4E5E far-pointer table, 8 entries (file 0x3F00E): bump lines
 * printed when the world map is active (case 0x0C, index RNG & 7). */
static const char *const s_bump[8] = {
    "Go away, kid, you bother me.",                    /* DS:0x4504 */
    "Wait your turn.  I'll be done soon.  Kids these days...", /* DS:0x4521 */
    "Back offa me or I'll knock your block off.",      /* DS:0x4559 */
    "Excuse me, but I'm trying to do something here.  Please go away.", /* DS:0x4584 */
    "I don't have time to chat about the weather.",    /* DS:0x45C5 */
    "What's the big idea, bumpin' into me like that?", /* DS:0x45F2 */
    "Whatcha lookin' for, buried treasure?",           /* DS:0x4622 */
    "Know what you need?  A good, swift kick... hey!  Come back here!" /* DS:0x4648 */
};
/* DS:0x4E32 far-pointer table, 16 entries (file 0x3EFE2): activity lines
 * indexed by (s16)(s8)D319; entry 8 is the empty string. */
static const char *const s_activity[16] = {
    "go on a training mission.  Hey, you see that fool?  He took a Locust out on mission two!", /* DS:0x4375 */
    "hone some of my weapon skills in the combat class.", /* DS:0x43CE */
    "buy me some of that Baker stock.  I'll make a fortune if they don't go broke.", /* DS:0x4401 */
    "buy a new pistol.",                              /* DS:0x444F */
    "get me one of those flak vests.",                 /* DS:0x4461 */
    "watch the men work, and see if I can't learn something.", /* DS:0x4481 */
    "catch up on my sleep.",                          /* DS:0x44B9 */
    "boogie.",                                        /* DS:0x44CF */
    "",                                               /* DS:0x44D7 (empty) */
    "buy a MedKit.",                                  /* DS:0x44D8 */
    "watch some good 'Mech combat.",                  /* DS:0x44E6 */
    "Go away, kid, you bother me.",                    /* DS:0x4504 */
    "Wait your turn.  I'll be done soon.  Kids these days...", /* DS:0x4521 */
    "Back offa me or I'll knock your block off.",      /* DS:0x4559 */
    "Excuse me, but I'm trying to do something here.  Please go away.", /* DS:0x4584 */
    "I don't have time to chat about the weather."     /* DS:0x45C5 */
};

/* DS:0x2ED8 (file 0x3D088) weapon name table: 33 entries of 0x11 bytes,
 * NUL-terminated (entry 32 "Kick" pads with spaces). Indexed unchecked by
 * (s8)C61F in the original; out-of-table is OPEN. */
#define BLD_WEAPON_NAME_N 33u
static const char *const s_weapon_names[BLD_WEAPON_NAME_N] = {
    "Cudgel",     /* 0  DS:0x2ED8 */
    "Knife",      /* 1  DS:0x2EE9 */
    "Sword",      /* 2  DS:0x2EFA */
    "VibroBlade", /* 3  DS:0x2F0B */
    "Shortbow",   /* 4  DS:0x2F1C */
    "Longbow",    /* 5  DS:0x2F2D */
    "Crossbow",   /* 6  DS:0x2F3E */
    "Pistol",     /* 7  DS:0x2F4F */
    "Rifle",      /* 8  DS:0x2F60 */
    "MachineGun", /* 9  DS:0x2F71 */
    "SR Missile", /* 10 DS:0x2F82 */
    "Inferno",    /* 11 DS:0x2F93 */
    "LaserPistl", /* 12 DS:0x2FA4 */
    "LaserRifle", /* 13 DS:0x2FB5 */
    "Flamer",     /* 14 DS:0x2FC6 */
    "SmallLaser", /* 15 DS:0x2FD7 */
    "Med Laser",  /* 16 DS:0x2FE8 */
    "LargeLaser", /* 17 DS:0x2FF9 */
    "PPC",        /* 18 DS:0x300A */
    "AutoCann/2", /* 19 DS:0x301B */
    "AutoCann/5", /* 20 DS:0x302C */
    "AutoCann10", /* 21 DS:0x303D */
    "AutoCann20", /* 22 DS:0x304E */
    "MachineGun", /* 23 DS:0x305F */
    "Flamer",     /* 24 DS:0x3070 */
    "LRMissile5", /* 25 DS:0x3081 */
    "LRMissil10", /* 26 DS:0x3092 */
    "LRMissil15", /* 27 DS:0x30A3 */
    "LRMissil20", /* 28 DS:0x30B4 */
    "SRMissile2", /* 29 DS:0x30C5 */
    "SRMissile4", /* 30 DS:0x30D6 */
    "SRMissile6", /* 31 DS:0x30E7 */
    "Kick      "  /* 32 DS:0x30F8 */
};

/* Loop bound for the interactive 0FDC:15E6 chain when a host menu callback
 * never changes its answer; the original waits for the user (OPEN). */
#define BLD_EQUIP_PASS_GUARD 16u

/* 1E56:03F5 of DS:0x2ED8 + 0x11*(s8)idx (the original `mov al,11h; imul
 * byte`). Negative and >= 33 indices read adjacent DS data: OPEN (NULL). */
static void bld_disp_weapon(BldState *st, u8 idx)
{
    int n = (int)(s8)idx;
    const u8 *name = NULL;
    size_t len = 0;
    if (n >= 0 && n < (int)BLD_WEAPON_NAME_N) {
        name = (const u8 *)s_weapon_names[n];
        len = strlen(s_weapon_names[n]);
    }
    bld_disp_print(st, BLD_PRINT_WEAPON_NAME, (u16)(s16)n, name, len);
}

/* 0FDC:15E6 (file 0xC7A6): hand a weapon to the party. A local 8-word list is
 * filled with the occupied unit slots (C614 != 0xFF). With 0 or 1 occupied
 * the carried weapon is stored straight into C61F (unit slot 0 +0xB) and the
 * routine returns. With 2+ it is an interactive chain swap:
 *   CLEAR; "Give " + weapon name of C61F + " to:\r"; per occupied slot:
 *   pilot name, text cursor X = 0x0A, that slot's weapon name, newline;
 *   "Drop it"; menu 4 (row count = count+1) via menu_cb.
 * Selecting the last row cancels (the carried weapon is discarded).
 * Otherwise the selected slot's +0xB becomes the carried weapon; when that
 * equals the old weapon DS:0x16C2 is printed at (0x14,0) fg 0x0F with a
 * 50-frame delay and a key wait; the carried weapon becomes the old one and
 * the loop repeats while it is nonzero.
 * OPEN: the [54A0]:00D6 row-count write is mirrored only as menu_sel[4] for
 * an in-range row, the original indexes its list unchecked (out-of-range row
 * returns), and the pass guard bounds a callback that never changes answer. */
static void bld_disp_equip(BldState *st, s16 arg)
{
    u16 list[BLD_ACTIVE_UNITS];   /* local 8-word list (0FDC:15E6) */
    unsigned count = 0, i, guard = 0;

    for (i = 0; i < BLD_ACTIVE_UNITS; i++) {
        if (st->units[(size_t)i * BLD_UNIT_STRIDE] != (u8)BLD_UNIT_EMPTY)
            list[count++] = (u16)i;
    }
    while (arg != 0) {
        int sel;
        u16 slot;
        u8 *field;
        u8 old;
        if (count <= 1u) {                 /* cmp [bp-14h],1; jg */
            st->units[0x0Bu] = (u8)arg;    /* mov es:[C61F],al */
            return;                       /* [bp+6h] = 0 */
        }
        emit_event(st, BLD_EV_CLEAR, 0xF5u, st->ip, 0u, 0u, NULL, 0u);
        bld_disp_print(st, BLD_PRINT_EQUIP_GIVE, 0u, s_equip_give,
                       sizeof s_equip_give - 1u);
        bld_disp_weapon(st, st->units[0x0Bu]);  /* C61F */
        bld_disp_print(st, BLD_PRINT_EQUIP_TO, 0u, s_equip_to,
                       sizeof s_equip_to - 1u);
        for (i = 0; i < count; i++) {
            u8 *rec = st->units + (size_t)list[i] * BLD_UNIT_STRIDE;
            if (rec[0] == (u8)BLD_UNIT_EMPTY)   /* cmp al,0FFh; jz */
                continue;
            bld_disp_pilot(st, (int)(s8)rec[0]);
            st->text_x = 0x0Au;        /* [5468]:3748 = 0Ah */
            bld_disp_weapon(st, rec[0x0Bu]);
            bld_disp_print(st, BLD_PRINT_NEWLINE, 0u, s_newline,
                           sizeof s_newline - 1u); /* 1CD3:181E */
        }
        bld_disp_print(st, BLD_PRINT_EQUIP_DROP_IT, 0u, s_equip_drop_it,
                       sizeof s_equip_drop_it - 1u);
        sel = st->menu_cb ? st->menu_cb(st->cb_ctx, 4u) : 0;
        if (sel < 0 || (unsigned)sel > count)
            return;                   /* list[sel] unchecked: OPEN guard */
        st->menu_sel[4] = (u16)sel;    /* 0B5E stores the confirmed row */
        if ((unsigned)sel == count)
            return;                   /* cancel row: [bp+6h] = 0 */
        slot = list[sel];
        field = st->units + (size_t)slot * BLD_UNIT_STRIDE + 0x0Bu;
        old = *field;
        *field = (u8)arg;
        if ((u8)arg == old) {          /* cmp [bp+6h],ax */
            /* 0800:2867(0x14,0,DS:16C2): cursor (0x14,0), fg 0x0F. */
            st->text_x = 0x14u;
            st->text_y = 0u;
            emit_event(st, BLD_EV_WINDOW_FG, 0xF5u, st->ip, 0x0Fu, 0u,
                       NULL, 0u);
            bld_disp_print(st, BLD_PRINT_EQUIP_ALREADY, 0u,
                           s_equip_already,
                           sizeof s_equip_already - 1u);
            bld_disp_delay(st);       /* 1F3D:086A */
            bld_disp_keywait(st);     /* 1F3D:0259 */
        }
        arg = (s16)(s8)old;            /* cbw of the old weapon */
        if (++guard >= BLD_EQUIP_PASS_GUARD)
            return;                   /* OPEN: original waits on the user */
    }
}

/* Length of a 16-byte NUL-padded MTP name buffer (246C:A461/A561): the
 * original 03F5 stops at the first NUL; a buffer without one is bounded at
 * BLD_NAME_LEN. */
static size_t bld_name_len(const char *s)
{
    size_t n = 0;
    while (n < BLD_NAME_LEN && s[n] != '\0')
        n++;
    return n;
}

/* 0FDC:17B9 (file 0xC979), the only body of 1CD3:0AEA (case 0x0C). The
 * building-talk flow: group-filter the saved-position records against
 * D319, list the matching NPCs, run menu 0x14, then either the world-map
 * bump line (one raw RNG draw) or the activity/building line. See bld.h
 * for the full verified contract. The runtime tables [5460]:4602,
 * 246C:A461/A561 and the far-pointer tables [54A2]/[54A4] are staged by
 * the host (identities OPEN). */
static void bld_talk_fill_records(BldState *st, u16 *out_i, u16 *out_count,
                                  s16 *out_last_g)
{
    unsigned i, j, count = 0;
    s16 last_g = 0;
    u8 d319 = st->state[0x0Du];

    i = BLD_ACTIVE_UNITS;      /* 8 = no group matched */
    for (j = 0; j < BLD_ACTIVE_UNITS; j++) {
        if (st->map4602[j] == d319) {  /* cmp es:[bx+4602h],al */
            i = j;
            break;             /* duplicates resolve to the first match */
        }
    }
    emit_event(st, BLD_EV_CLEAR, 0xF5u, st->ip, 0u, 0u, NULL, 0u);
    for (j = 0; j < BLD_ACTIVE_UNITS; j++) {
        st->talk_flags[j] = 0u;
        if (st->pos_rec[j].b9 == 0u)   /* D399 activity flag */
            continue;
        /* mov al,D398; sub ah,ah; sar ax,4; and ax,7: the store happens
         * for EVERY active slot, so last_g ends as the last one's group. */
        last_g = (s16)((st->pos_rec[j].b8 >> 4) & 7u);
        if (last_g != (s16)i)
            continue;
        st->talk_flags[j] = 1u;
        count++;
    }
    st->talk_i = *out_i = (u16)i;
    st->talk_count = *out_count = (u16)count;
    st->talk_last_g = *out_last_g = last_g;
}

static void bld_talk_finish_selection(BldState *st, int sel, int async)
{
    u16 i = st->talk_i;
    u16 count = st->talk_count;
    s16 last_g = st->talk_last_g;
    unsigned j;
    u8 d319 = st->state[0x0Du];
    (void)i;

    if (sel < 0)
        sel = (int)count;
    else if (sel > (int)count)
        sel = 0;
    st->menu_sel[0x14] = (u16)sel;        /* 0B5E stores the row at +8 */
    if (sel == (int)count) {
        if (async)
            st->talk_wait = BLD_TALK_WAIT_NONE;
        return;                  /* jmp 19DB: no clear, no D33A write */
    }
    if (st->state[0x2Du] != 0u && last_g == 7 && sel == 0 &&
        st->talk_flags[0]) {
        st->state[0x2Eu] = 1u;    /* D33A = 1 */
        st->pos_rec[0].b9 = 0u;   /* D399[0] = 0 */
        if (async)
            st->talk_wait = BLD_TALK_WAIT_NONE;
        return;                  /* jmp 19DB: no clear */
    }
    st->state[0x2Eu] = 0u;        /* D33A = 0 */
    emit_event(st, BLD_EV_CLEAR, 0xF5u, st->ip, 0u, 0u, NULL, 0u);
    if (st->state[0x04] != 0u) {  /* D310 world-map active */
        u8 r = (u8)(bld_rng_draw(st) & 7u);  /* 19B2: ONE 207F:0BC0 draw */
        bld_disp_print(st, BLD_PRINT_BUMP, r, (const u8 *)s_bump[r],
                       strlen(s_bump[r]));
        if (async) {
            st->talk_wait = BLD_TALK_WAIT_KEY;
            return;
        }
        bld_disp_keywait(st);
        return;
    }
    bld_disp_print(st, BLD_PRINT_HI_JASON, 0u, s_hi_jason,
                   sizeof s_hi_jason - 1u);
    {
        /* cbw; shl bx,1 twice: (s16)(s8)D319 indexes the 16 far pointers
         * unchecked in the original (OOB reads adjacent DS data: OPEN). */
        int idx = (int)(s8)d319;
        if (idx >= 0 && idx < 16)
            bld_disp_print(st, BLD_PRINT_ACTIVITY, (u16)(s16)idx,
                           (const u8 *)s_activity[idx],
                           strlen(s_activity[idx]));
        else
            bld_disp_print(st, BLD_PRINT_ACTIVITY, (u16)(s16)idx, NULL, 0u);
    }
    bld_disp_print(st, BLD_PRINT_AFTER_HERE, 0u, s_after_here,
                   sizeof s_after_here - 1u);
    for (j = 0; j < BLD_ACTIVE_UNITS; j++) {
        unsigned k;
        if (!st->talk_flags[j])
            continue;
        sel--;                   /* dec word [bp-10h] */
        if (sel >= 0)            /* jns */
            continue;
        k = (unsigned)(st->pos_rec[j].b8 & 7u);
        bld_disp_print(st, BLD_PRINT_BLDG_NAME, (u16)k,
                       (const u8 *)st->bldg_name[k],
                       bld_name_len(st->bldg_name[k]));
        bld_disp_print(st, BLD_PRINT_PERIOD, 0u, s_period,
                       sizeof s_period - 1u);
        if (async) {
            st->talk_wait = BLD_TALK_WAIT_KEY;
            return;
        }
        bld_disp_keywait(st);
        break;
    }
}

int bld_talk_wait_kind(const BldState *st)
{
    return st ? (int)st->talk_wait : 0;
}

void bld_talk_continue(BldState *st, int result)
{
    if (!st)
        return;
    if (st->talk_wait == BLD_TALK_WAIT_KEY) {
        st->talk_wait = BLD_TALK_WAIT_NONE;
        return;
    }
    if (st->talk_wait == BLD_TALK_WAIT_MENU14) {
        bld_talk_finish_selection(st, result, 1);
        return;
    }
}

static int bld_disp_talk(BldState *st)
{
    u16 i, count;
    s16 last_g;
    int sel;

    bld_talk_fill_records(st, &i, &count, &last_g);
    if (st->blocking_ui && st->resumable_active) {
        /* Real interactive loop: stage the waits for the host instead of
         * letting the synchronous menu/keywait no-ops return immediately. */
        if (count == 0u) {
            bld_disp_print(st, BLD_PRINT_NOBODY_INTERESTED, 0u,
                           s_nobody_interested,
                           sizeof s_nobody_interested - 1u);
            st->talk_wait = BLD_TALK_WAIT_KEY;
            return 1;
        }
        bld_disp_print(st, BLD_PRINT_LOOK_AROUND, 0u, s_look_around,
                       sizeof s_look_around - 1u);
        for (unsigned j = 0; j < BLD_ACTIVE_UNITS; j++) {
            if (!st->talk_flags[j])
                continue;
            bld_disp_print(st, BLD_PRINT_NPC_NAME, (u16)j,
                           (const u8 *)st->npc_name[j],
                           bld_name_len(st->npc_name[j]));
            bld_disp_print(st, BLD_PRINT_NEWLINE, 0u, s_newline,
                           sizeof s_newline - 1u);  /* 1CD3:181E */
        }
        bld_disp_print(st, BLD_PRINT_DONE, 0u, s_done,
                       sizeof s_done - 1u);
        st->menu14_rows = (u16)(count + 1u);  /* [54A0]:01D6 */
        sel = (int)st->menu_sel[0x14];
        if (sel < 0)
            sel = (int)count;
        else if (sel > (int)count)
            sel = 0;
        st->menu_sel[0x14] = (u16)sel;
        st->talk_sel = (u16)sel;
        st->talk_wait = BLD_TALK_WAIT_MENU14;
        return 1;
    }

    /* Legacy/headless synchronous model (pins unchanged). */
    if (count == 0u) {
        bld_disp_print(st, BLD_PRINT_NOBODY_INTERESTED, 0u,
                       s_nobody_interested,
                       sizeof s_nobody_interested - 1u);
        bld_disp_keywait(st);  /* 1F3D:0259 */
        return 0;
    }
    bld_disp_print(st, BLD_PRINT_LOOK_AROUND, 0u, s_look_around,
                   sizeof s_look_around - 1u);
    for (unsigned j = 0; j < BLD_ACTIVE_UNITS; j++) {
        if (!st->talk_flags[j])
            continue;
        bld_disp_print(st, BLD_PRINT_NPC_NAME, (u16)j,
                       (const u8 *)st->npc_name[j],
                       bld_name_len(st->npc_name[j]));
        bld_disp_print(st, BLD_PRINT_NEWLINE, 0u, s_newline,
                       sizeof s_newline - 1u);  /* 1CD3:181E */
    }
    bld_disp_print(st, BLD_PRINT_DONE, 0u, s_done, sizeof s_done - 1u);
    st->menu14_rows = (u16)(count + 1u);  /* [54A0]:01D6 */
    sel = st->menu_cb ? st->menu_cb(st->cb_ctx, 0x14u) : 0;
    /* 1E56:0B9B/0BBA wraps the initial selection against the row count
     * before reading keys (>= rows -> 0, negative -> rows-1). */
    bld_talk_finish_selection(st, sel, 0);
    return 0;
}

/* One write to the [54EC] arena graphics staging buffer (identity OPEN:
 * runtime selector). Recorded in order for the host/tests. */
static void bld_arena_stage(BldState *st, u16 off, u8 val)
{
    unsigned n = st->arena_stage_n;
    if (n >= BLD_ARENA_STAGE_N)
        return;
    st->arena_stage_off[n] = off;
    st->arena_stage_val[n] = val;
    st->arena_stage_n = (u8)(n + 1u);
}

/* 11B8:137F (file 0xE2FF): ONE raw 207F:0BC0 draw, & 3, stored at
 * [54EA]:0010 (arena_render_10), then constant sprite ids in [54EC]:
 *   value 0: nothing
 *   value 1: [1C8F]=0x6F; [1C90+i]=0x6A i<5; [1CCD]=0x70
 *   value 2: [1A78]=0x6F; [1A79+i]=0x6A i<4; [1AB5+i]=0x6A i<6;
 *            [1ABB]=0x70
 *   value 3: [1AD9]=0x71; [1C9D+bx]=0x6B bx=4,12,20,28,36,44,52; [1CD9]=0x70
 * No other RNG and no game-state writes (UNBTECH_11B8.asm 137F..143D). */
static void bld_disp_arena_137f(BldState *st)
{
    unsigned i;
    st->arena_render_10 = (u16)(bld_rng_draw(st) & 3u);
    switch (st->arena_render_10) {
    case 1u:
        bld_arena_stage(st, 0x1C8F, 0x6Fu);
        for (i = 0; i < 5u; i++)
            bld_arena_stage(st, (u16)(0x1C90u + i), 0x6Au);
        bld_arena_stage(st, 0x1CCD, 0x70u);
        break;
    case 2u:
        bld_arena_stage(st, 0x1A78, 0x6Fu);
        for (i = 0; i < 4u; i++)
            bld_arena_stage(st, (u16)(0x1A79u + i), 0x6Au);
        for (i = 0; i < 6u; i++)
            bld_arena_stage(st, (u16)(0x1AB5u + i), 0x6Au);
        bld_arena_stage(st, 0x1ABB, 0x70u);
        break;
    case 3u:
        bld_arena_stage(st, 0x1AD9, 0x71u);
        for (i = 4; i < 0x3Cu; i += 8u)
            bld_arena_stage(st, (u16)(0x1C9Du + i), 0x6Bu);
        bld_arena_stage(st, 0x1CD9, 0x70u);
        break;
    default:
        break;
    }
}

/* 11B8:1441 (file 0xE3C1): switch on [54EA]:0010 (arena_render_10) and
 * draw 0/5/10/7 raw RNG bytes for values 0/1/2/3 (UNBTECH_11B8.asm
 * 1441..152B), storing (draw & 3) | 0x40 into the [54EC] staging buffer:
 *   value 1: 5 draws at [1C90+i]; [1C8F]=0x43; [1CCD]=0x42
 *   value 2: 10 draws (4 at [1A79+i], 6 at [1AB5+i]); [1A78]=0x41;
 *            [1ABB]=0x42
 *   value 3: 7 draws (bx=4,12,20,28,36,44,52 at [1C9D+bx]); [1AD9]=0x40;
 *            [1CD9]=0x41
 *   other (0 and >3): none. */
static void bld_disp_arena_1441(BldState *st)
{
    unsigned i;
    switch (st->arena_render_10) {
    case 1u:
        bld_arena_stage(st, 0x1C8F, 0x43u);
        for (i = 0; i < 5u; i++)
            bld_arena_stage(st, (u16)(0x1C90u + i),
                            (u8)((bld_rng_draw(st) & 3u) + 0x40u));
        bld_arena_stage(st, 0x1CCD, 0x42u);
        break;
    case 2u:
        bld_arena_stage(st, 0x1A78, 0x41u);
        for (i = 0; i < 4u; i++)
            bld_arena_stage(st, (u16)(0x1A79u + i),
                            (u8)((bld_rng_draw(st) & 3u) + 0x40u));
        for (i = 0; i < 6u; i++)
            bld_arena_stage(st, (u16)(0x1AB5u + i),
                            (u8)((bld_rng_draw(st) & 3u) + 0x40u));
        bld_arena_stage(st, 0x1ABB, 0x42u);
        break;
    case 3u:
        bld_arena_stage(st, 0x1AD9, 0x40u);
        for (i = 4; i < 0x3Cu; i += 8u)
            bld_arena_stage(st, (u16)(0x1C9Du + i),
                            (u8)((bld_rng_draw(st) & 3u) + 0x40u));
        bld_arena_stage(st, 0x1CD9, 0x41u);
        break;
    default:
        break;
    }
}

/* 0800:2DA8 (file 0x61A8): full body (M4.4b1) decoded from
 * UNBTECH_0800.asm fn0800_2DA8.  Arguments on the stack:
 *   [bp+6] = cell index (DS:0x170[arg6] far pointer; 0..8 for the 3x3
 *            grid; world callers pass 4)
 *   [bp+8] = map number (word, sign-extended by callers' cbw): signed 0x0E
 *            selects [0150]=0x21 / D346=1; 0x0B loads DESTRUCT.ICN.
 * The map file name is "MAP<decimal>[bp+8].MTP" (3B68 "MAP"+3BB6+3B22
 * ".MTP").  The MTP reads copy 0x80 NPC names, 0x100 building names,
 * 4x0x20 word tables (X/Y/altX/altY), 0x10 slot map, 0x08 tail8 and 0x1000
 * raw tiles to the runtime segments.  The grid ramp writes 0x90++ into the
 * DS:0x170[cell] cell at (header[2]<<3)+header[1], rows=height>>3,
 * cols=width>>3, row stride 8.  The [014C] gate guards only the eight
 * 207F:0BC0 draws.  Without a host (legacy BLD replays) the staged pos_*
 * tables are used and the file/segment/ICN side effects are not taken. */
static void bld_2da8_drive(BldState *st, const Bld2da8Host *host, void *ctx,
                           int arg)
{
    st->drive_select_calls++;
    st->drive_select_last = (u16)arg;
    if (arg >= 0 && arg < 4)
        st->drive_select_count[arg]++;
    else
        st->drive_select_other++;
    if (host && host->drive_select)
        host->drive_select(ctx, arg);
}

static void bld_2da8_icn(BldState *st, const Bld2da8Host *host, void *ctx,
                         int destruct)
{
    int ok = 1;
    if (host && host->icn_load)
        ok = host->icn_load(ctx, destruct);
    if (!ok)
        st->icn_load_failures++;
    if (destruct)
        st->icn_destruct_loads++;
    else
        st->icn_restore_loads++;
}

/* 0800:4621 body: 00D1(0x150,0x2FE8) (EGA tB764!=0 no-op), [4FBC]=1,
 * 28CC(2), BTTLTECH.ICN load/decode/expand, [3988]=0. */
static void bld_2da8_restore_4621(BldState *st, const Bld2da8Host *host,
                                  void *ctx)
{
    st->d1_2da8_calls++;
    st->w4fbc = 1u;
    bld_2da8_drive(st, host, ctx, 2);
    bld_2da8_icn(st, host, ctx, 0);
    st->pos_3988 = 0u;
}

int bld_invoke_0800_4621(BldState *st, const Bld2da8Host *host,
                         void *host_ctx)
{
    if (!st)
        return 0;
    bld_2da8_restore_4621(st, host, host_ctx);
    return 1;
}

static void bld_disp_0800_2da8(BldState *st, u16 vraw, u16 cellraw,
                               const Bld2da8Host *host, void *host_ctx)
{
    s16 sv = (s16)vraw;
    unsigned i;
    int found = 0;
    const u8 *raw = NULL;
    size_t raw_len = 0;
    u16 rows = 0, cols = 0;
    u8 col_origin = 0, row_origin = 0;

    st->map2da8_calls++;
    st->map2da8_last_map = vraw;
    st->map2da8_last_cell = cellraw;
    st->w0150 = 0x55u;
    st->state[0x3A] = 0u;               /* D346 - D30C = 0x3A */
    if (sv == 0x0E) {
        st->w0150 = 0x21u;
        st->state[0x3A] = 1u;
    }
    /* 207F:3B68("MAP") + 3BB6(decimal [bp+8]) + 3B22(".MTP"). */
    {
        char num[16];
        bld_format_num16(num, sizeof num, (u16)sv, 10u);
        snprintf(st->map2da8_file, sizeof st->map2da8_file, "MAP%s.MTP",
                 num);
    }
    /* 0800:2E1C: 28CC(2) before the ICN/latch branches. */
    bld_2da8_drive(st, host, host_ctx, 2);
    if (sv == 0x0B) {
        /* First n==0x0B load when [1DE9:3988] != 1 (0 or 2 load). */
        if (st->pos_3988 != 1u) {
            st->d1_2da8_calls++;
            st->w4fbc = 1u;
            bld_2da8_icn(st, host, host_ctx, 1);
            st->pos_3988 = 1u;
        }
    }
    if (sv != 0x0B && st->pos_3988 != 0u)
        bld_2da8_restore_4621(st, host, host_ctx);
    /* 0800:2EBE: 28CC(1); extra 28CC(2) for map 1 / 0x0B / signed >= 0x0E. */
    bld_2da8_drive(st, host, host_ctx, 1);
    if (sv == 1 || sv == 0x0B || sv >= 0x0E)
        bld_2da8_drive(st, host, host_ctx, 2);
    /* 0800:2EF0: 33D0/3580/3336 MTP read (always, every map number). */
    st->map2da8_last_found = 0u;
    if (host && host->read_mtp) {
        st->map2da8_attempts++;
        found = host->read_mtp(host_ctx, st->map2da8_file, (int)sv,
                               &raw, &raw_len);
        if (found && (raw == NULL || raw_len < WORLD_MTP_HEADER))
            found = 0;   /* truncated header: headless guard */
        if (!found) {
            /* 0800:2EE5 2913 error/retry loop: break instead of looping. */
            st->map2da8_failures++;
            bld_disp_ui2(st, BLD_UI_0800_2DA8, (u16)sv, (u8)cellraw);
            return;
        }
    }
    if (found) {
        st->map2da8_loads++;
        st->map2da8_last_found = 1u;
        st->map2da8_last_header[0] = raw[0];
        st->map2da8_last_header[1] = raw[1];
        st->map2da8_last_header[2] = raw[2];
        col_origin = raw[1];
        row_origin = raw[2];
        st->map2da8_last_width = raw[3];
        st->map2da8_last_height = raw[4];
        rows = (u16)(raw[4] >> 3);
        cols = (u16)(raw[3] >> 3);
        memcpy(st->npc_name, raw + 0x05, 0x80u);
        memcpy(st->bldg_name, raw + 0x85, 0x100u);
        for (i = 0; i < 16u; i++) {
            const u8 *p = raw + 0x185 + (size_t)i * 2u;
            st->pos_x_table[i] = (u16)((u16)p[0] | ((u16)p[1] << 8));
            p = raw + 0x1A5 + (size_t)i * 2u;
            st->pos_y_table[i] = (u16)((u16)p[0] | ((u16)p[1] << 8));
            p = raw + 0x1C5 + (size_t)i * 2u;
            st->alt_x_table[i] = (u16)((u16)p[0] | ((u16)p[1] << 8));
            p = raw + 0x1E5 + (size_t)i * 2u;
            st->alt_y_table[i] = (u16)((u16)p[0] | ((u16)p[1] << 8));
        }
        memcpy(st->map4602, raw + 0x205, 0x10u);
        memcpy(st->pos_cell_lookup, raw + 0x215, 0x08u);
        if (host->grid_ramp) {
            st->map2da8_grid_calls++;
            host->grid_ramp(host_ctx, (int)(u16)cellraw, (int)col_origin,
                            (int)row_origin, (int)rows, (int)cols,
                            raw + WORLD_MTP_HEADER,
                            raw_len - WORLD_MTP_HEADER);
        }
    }
    /* 0800:30D8 gate [014C]: overview skips the 8 draws only. */
    if (st->w014c == 0u) {
        for (i = 0; i < BLD_POS_RECS; i++) {
            u8 d = (u8)(bld_rng_draw(st) & 7u);
            u8 c = st->pos_cell_lookup[d];
            u16 x = st->pos_x_table[c];
            u16 y = st->pos_y_table[c];
            st->map2da8_rng_draws++;
            st->pos_rec[i].b9 = 1u;
            st->pos_rec[i].b8 = (u8)((d << 4) | c);
            st->pos_rec[i].w4 = x;
            st->pos_rec[i].w6 = y;
            st->pos_rec[i].x = x;
            st->pos_save_x[i] = x;
            st->pos_save_y[i] = y;
            st->pos_4004[0x10u + (unsigned)i] = x;
            st->pos_4036[0x10u + (unsigned)i] = y;
            st->pos_4014[8u + (unsigned)i] = x;
            st->pos_4046[8u + (unsigned)i] = y;
            st->pos_rec[i].y = y;
            st->pos_397c[i] = 0xFFu;
            st->pos_409a[16u + (unsigned)i] = 0x10u; /* 40AA[i] */
            if (sv > 0x0A) {
                st->pos_rec[i].b9 = 0u;
                st->pos_save_y[i] = 0u;
                st->pos_save_x[i] = 0u;
                st->pos_4004[0x10u + (unsigned)i] = 0u;
                st->pos_4036[0x10u + (unsigned)i] = 0u;
                st->pos_4014[8u + (unsigned)i] = 0u;
                st->pos_4046[8u + (unsigned)i] = 0u;
            }
        }
        bld_pos_409a_aliases(st);
    }
    bld_disp_ui2(st, BLD_UI_0800_2DA8, (u16)sv, (u8)cellraw);
}

void bld_invoke_0800_2da8(BldState *st, u8 v, u8 cell)
{
    const Bld2da8Host *host = NULL;
    void *ctx = NULL;
    if (!st)
        return;
    if (st->link) {
        host = st->link->host_2da8;
        ctx = st->link->host_2da8_ctx;
    }
    bld_disp_0800_2da8(st, (u16)(s16)(s8)v, (u16)cell, host, ctx);
}

void bld_invoke_0800_2da8_host(BldState *st, u8 v, u8 cell,
                               const Bld2da8Host *host, void *host_ctx)
{
    if (!st)
        return;
    bld_disp_0800_2da8(st, (u16)(s16)(s8)v, (u16)cell, host, host_ctx);
}

/* 1CD3:1062 (file 0x19192): case 0x23 arena/room combat setup. The P1
 * prefix (1CD3:1062..1120) always runs, then the D32F normal/escape split
 * (1CD3:1129..138C). Only verified state writes are ported; called routine
 * bodies that are not ported are reported as BLD_EV_UI requests.
 * Modelled RNG draws (raw 207F:0BC0): 0800:48B7's entry draw (0800:4900),
 * 11B8:137F's single draw (stored & 3 at [54EA]:0010) and 11B8:1441's
 * 0/5/10/7 draws in the normal path. OPEN draws, documented but not taken
 * here: 0FDC:0629(8) (0FDC:07F7 -> 0D49(0x81,0) variable + 183B:000A(2)).
 * Returns 0 always: the 0629(8) call is synchronous in the original
 * ([bp-10] is forced to 1 at 0FDC:0894, so the world inner loop never runs). */
static int bld_disp_arena(BldState *st)
{
    unsigned i, j, k;
    int flag;
    u8 v;

    /* P1 prefix. */
    st->d55e[0] = 0u;                    /* [569C]:D55E */
    if (st->room.story[0][0x7B] != 0u)   /* C79F = C724 + 0x7B */
        st->d55e[0] = 0x92u;
    st->units[0x0Cu] = 0u;               /* C620[0] */
    st->room.story[0][0x79] = 0u;        /* C79D */
    /* 0800:48B7(0,0): entry 0800:4900 draws exactly ONE raw RNG. There is
     * no [56A0]:3938 gate here (unlike case 0x01). */
    (void)bld_rng_draw(st);
    bld_disp_ui(st, BLD_UI_0800_48B7, 0u);
    st->cursor_x = 0x0A2Bu;              /* [56A6]:A44B */
    st->cursor_y = 0x8057u;              /* [56A2]:A44D */
    st->stream_01f6 = 0x02A0u;           /* [56A4]:01F6 */
    st->stream_01f8 = 0x27E8u;           /* [56A4]:01F8 (Reko prints 2FE8) */
    bld_disp_ui(st, BLD_UI_0800_1732, 0u); /* 0800:1732(0) */
    /* 11B8:137F: mov es:[54EA:0010],207F:0BC0() & 3, then sprite ids. */
    st->arena_stage_n = 0u;
    bld_disp_arena_137f(st);
    bld_disp_ui(st, BLD_UI_11B8_137F, 0u);
    /* 1CD3:1082 (file 0x191B2): push 8; lcall 0FDC:0629.  0FDC:07F7 runs
     * 0D49(0x81,0) then 183B:000A(2).  A mission host runs it (in the loop
     * host arg 8 completes synchronously, see loop_mission_begin); a NULL
     * host keeps the legacy UI request and the pinned replays.
     * 0D49 reads 4024/4056 and 183B:141A restores them; those are the
     * 4014/4046 arrays at +8 words in the original, so sync the two model
     * views around the call (see bld_pos_4024_sync). A host that cannot
     * finish synchronously is recorded (HARNESS: the suffix below still
     * runs while the host drives the mission). */
    if (st->link && st->link->mission) {
        bld_pos_4024_sync(st, 0);        /* 4024 <- 4014 view */
        if (st->link->mission(st->link->mission_ctx, st, 8))
            st->mission_pending = 1u;
        bld_pos_4024_sync(st, 1);        /* 141A wrote 4024 -> 4014 */
    } else {
        bld_disp_ui(st, BLD_UI_0FDC_0629, 8u);
    }
    /* Marker clear 1CD3:10EF: i < 0x40. */
    (void)story_marker_clear_tagged_id(st->d457, st->d497, st->d4d7,
                                      BLD_MARK_N, 0x8Au);
    /* P2 split 1CD3:1129. */
    if (st->w014a == 0u)                 /* [56BA]:014A */
        st->state[0x28] = 1u;            /* D334 */
    if (st->state[0x23] == 0u) {         /* D32F: normal path 1CD3:114B */
        bld_disp_arena_1441(st);        /* 11B8:1441 draws 0/5/10/7 */
        bld_disp_ui(st, BLD_UI_11B8_1441, 0u);
        bld_room_restore(st);           /* 0FDC:1B41 */
        st->cursor_x = 0x0A39u;
        st->cursor_y = 0x805Du;
    } else {
        /* Escape path 1CD3:116E. */
        st->cursor_x = 0x0970u;
        st->cursor_y = st->pos_4036[0];
        if (st->pos_406a[0] == 0u)
            st->cursor_y = st->pos_4036[4]; /* 403E entry 0 */
        /* 1CD3:11A5 unit restore, slots 1..7 (slot 0 byte 0 untouched). */
        for (i = 1; i < BLD_ACTIVE_UNITS; i++)
            st->units[(size_t)i * BLD_UNIT_STRIDE] = st->room.unit_backup[i];
        /* 1CD3:11D1..12D7 story copy matrix. flag = 1 iff every stored
         * byte is 0xFF. The i loop stops at the first empty stored[i]:
         * it writes stored[1..3] into story[1..3] byte 0, copies the 3780
         * backup over story[i], then puts stored[0] in story[i] byte 0.
         * When no empty slot exists, story[0] is the backup and every
         * story[i] byte 0 becomes stored[i]. */
        flag = 1;
        for (i = 0; i < BLD_ACTIVE_STORY; i++)
            if (st->room.stored[i] != 0xFFu)
                flag = 0;
        for (i = 1; i < BLD_ACTIVE_STORY; i++) {
            if (flag)
                continue;
            if (st->room.stored[i] != 0xFFu)
                continue;
            flag = 1;
            for (j = 1; j < BLD_ACTIVE_STORY; j++)
                st->room.story[j][0] = st->room.stored[j];
            for (k = 0; k < BLD_STORY_STRIDE; k++)
                st->room.story[i][k] = st->room.story_backup[k];
            st->room.story[i][0] = st->room.stored[0];
        }
        if (!flag) {
            for (k = 0; k < BLD_STORY_STRIDE; k++)
                st->room.story[0][k] = st->room.story_backup[k];
            for (i = 0; i < BLD_ACTIVE_STORY; i++)
                st->room.story[i][0] = st->room.stored[i];
        }
        bld_disp_ui(st, BLD_UI_207F_104E, 0x89u); /* 207F:104E(0x89) */
        for (i = 0; i < 3u; i++) {
            for (j = 0; j < 3u; j++) {
                v = st->arena_grid[i][j];
                if (v != 0u)
                    bld_disp_0800_2da8(st, (u16)(s16)(s8)v,
                                       (u16)(3u * i + j),
                                       st->link ? st->link->host_2da8 : NULL,
                                       st->link ? st->link->host_2da8_ctx
                                                : NULL);
            }
        }
        bld_disp_ui(st, BLD_UI_207F_1DA8, 0u);   /* 207F:1DA8 */
        bld_disp_ui(st, BLD_UI_1543_0C72, 0u);   /* 1543:0C72(0) */
        for (i = 0; i < BLD_ACTIVE_STORY; i++) {
            st->room.stored[i] = 0xFFu;          /* aD452 */
            st->room.story[i][0x7Au] = 0xFFu;    /* C79E */
            st->room.story[i][0x79u] = 0xFFu;    /* C79D */
        }
        for (i = 0; i < BLD_ACTIVE_UNITS; i++)
            st->units[(size_t)i * BLD_UNIT_STRIDE + 0x0Cu] = 8u; /* C620 */
    }
    st->room.room_active = 0u;           /* [56C6]:E48E, both paths */
    return 0;
}

/* --- F5 dispatch case 0x1E: 11B8:104E party generation ---
 * 1CD3:0ED2 (file 0x19002) calls 11B8:104E (EXE file 0xDFCE) with no
 * argument. Prefix/generation verified against UNBTECH_11B8.asm
 * 104E..136D (2026-12-19). The tail `push 0xFFFF; lcall 183B:000A`
 * (file 0xE2ED) stays delegated: its body has 4 direct 207F:0BC0 sites
 * (183B:0490/0660/0818/0EC2) plus callees and stages the battle map, so
 * only a UI request is emitted and no tail RNG is drawn. */

/* DS:1E7A (file 0x3C02A) and DS:1E82 (file 0x3C032). 104E reads [0..5]
 * into record 1 bytes +4..+9 and [i] for i=8..bound-1 as the spawn X/Y
 * bases (bound <= 0xD, so only these 13 bytes are read here). */
static const u8 s_ds1e7a[13] = {
    0x01u, 0x03u, 0x02u, 0x04u, 0x04u, 0x01u, 0x00u, 0x00u,
    0x00u, 0x01u, 0x02u, 0x00u, 0x01u
};
static const u8 s_ds1e82[13] = {
    0x00u, 0x01u, 0x02u, 0x00u, 0x01u, 0x02u, 0x00u, 0x01u,
    0x01u, 0x01u, 0x01u, 0x02u, 0x02u
};

/* STINGER story template 2965:0x3EA = EXE file 0x2B66A (0x7D bytes). The
 * selector [54F2] identity is not written in any exported routine, but the
 * template array at 2965:0x2F0 is verified for four entries by other cases:
 * +0x000 LOCUST (case 0x01/0x21), +0x07D WASP (case 0x01), +0x0FA STINGER
 * (this one), +0x177 COMMANDO (11B8:104E), +0x1F4 CHAMELEON (case 0x01),
 * and 0x3EA = 0x2F0 + 0xFA. So the bytes are verified; [54F2] == 2965 is
 * inferred from that layout (marked OPEN in bld.h). */
static const u8 s_mech_stinger[BLD_STORY_STRIDE] = {
    0x53u, 0x54u, 0x49u, 0x4Eu, 0x47u, 0x45u, 0x52u, 0x20u, 0x20u, 0x20u,
    0x20u, 0x20u, 0x20u, 0x20u, 0x20u, 0x00u, 0x14u, 0x04u, 0x06u, 0x05u,
    0x04u, 0x06u, 0x04u, 0x06u, 0x05u, 0x02u, 0x04u, 0x02u, 0x03u, 0x05u,
    0x04u, 0x03u, 0x06u, 0x03u, 0x05u, 0x04u, 0xFFu, 0xFFu, 0x04u, 0x64u,
    0xFFu, 0x64u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x06u,
    0x06u, 0x18u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x22u, 0x22u,
    0x22u, 0x00u, 0x00u, 0x00u, 0x00u, 0x11u, 0x18u, 0x00u, 0x00u, 0x00u,
    0x00u, 0x00u, 0x22u, 0x22u, 0x22u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u,
    0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x04u, 0x06u, 0x05u, 0x04u,
    0x06u, 0x04u, 0x06u, 0x05u, 0x02u, 0x04u, 0x02u, 0x03u, 0x05u, 0x04u,
    0x03u, 0x06u, 0x03u, 0x05u, 0x04u, 0xFFu, 0xFFu, 0x64u, 0xFFu, 0x64u,
    0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u,
    0x01u, 0x00u, 0xFFu, 0x02u, 0x00u,
};

/* COMMANDO story template 2965:0x467 = EXE file 0x2B6E7 (0x7D bytes; the
 * [54D6] selector holds the runtime segment). 104E copies it over one
 * story slot, then writes [0] = 0xFF and [0x79] = 1. Raw template FNV-1a/32
 * 0x4e9cf173; after those two writes 0x5248ffee. */
static const u8 s_mech_commando[BLD_STORY_STRIDE] = {
    0x43u, 0x4Fu, 0x4Du, 0x4Du, 0x41u, 0x4Eu, 0x44u, 0x4Fu, 0x20u, 0x20u,
    0x20u, 0x20u, 0x20u, 0x20u, 0x20u, 0x00u, 0x19u, 0x06u, 0x06u, 0x08u,
    0x06u, 0x08u, 0x06u, 0x06u, 0x08u, 0x03u, 0x04u, 0x03u, 0x04u, 0x06u,
    0x06u, 0x03u, 0x08u, 0x04u, 0x06u, 0x06u, 0xFFu, 0xFFu, 0x06u, 0xFFu,
    0x19u, 0x0Fu, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x06u,
    0x00u, 0x11u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x22u, 0x22u,
    0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x1Fu, 0x00u, 0x00u, 0x00u, 0x00u,
    0x00u, 0x00u, 0x22u, 0x22u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u,
    0x00u, 0x00u, 0x00u, 0x20u, 0x00u, 0x00u, 0x06u, 0x06u, 0x08u, 0x06u,
    0x08u, 0x06u, 0x06u, 0x08u, 0x03u, 0x04u, 0x03u, 0x04u, 0x06u, 0x06u,
    0x03u, 0x08u, 0x04u, 0x06u, 0x06u, 0xFFu, 0xFFu, 0xFFu, 0x19u, 0x0Fu,
    0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u,
    0x01u, 0x00u, 0xFFu, 0x03u, 0x00u,
};

static int bld_disp_104e(BldState *st)
{
    unsigned i;
    unsigned slot;
    u16 xbase, ybase, bound;
    u8 old_id = st->unit_id_counter;

    st->cursor_x = 0x0A69u;                 /* [54D0]:A44B */
    st->cursor_y = 0x805Eu;                 /* [54D4]:A44D */
    st->unit_id_counter = (u8)(old_id + 1u); /* inc [D456] */
    {
        u8 *r = st->units + BLD_UNIT_STRIDE; /* record 1 (aC625) */
        r[0x00] = old_id;
        r[0x01] = 0x0Cu;
        r[0x02] = 0x09u;
        r[0x03] = 0x08u;
        for (i = 0; i < 6u; i++)
            r[0x04u + i] = s_ds1e7a[i];
        r[0x0B] = 0x07u;
        r[0x0C] = 0x08u;
        r[0x0D] = 0x00u;
        r[0x0E] = 0x00u;
        r[0x0F] = 0x78u;
        r[0x10] = 0x00u;
        /* +0x0A is never written by 104E (no C62F store in the body). */
    }
    st->d55e[5] = 0u;                       /* D563 = D55E+5 */
    slot = 0;
    while (slot < BLD_ACTIVE_STORY && st->room.stored[slot] != 0xFFu)
        slot++;                             /* first FF, else 4 */
    memcpy(st->room.story[slot], s_mech_commando, BLD_STORY_STRIDE);
    if (slot < BLD_ACTIVE_STORY)
        st->room.stored[slot] = 0x43u;       /* aD452[slot] */
    else
        st->unit_id_counter = 0x43u;         /* aD452[4] aliases aD456 */
    st->room.story[slot][0] = 0xFFu;         /* C724[slot] */
    st->room.story[slot][0x79] = 1u;         /* C79D */
    st->d55e[slot] = 0x92u;                  /* D55E[slot] */
    for (i = 0; i < BLD_POS_RECS; i++) {
        st->pos_rec[i].x = st->pos_save_x[i]; /* [54D8]:4024 */
        st->pos_rec[i].y = st->pos_save_y[i]; /* [54DA]:4056 */
    }
    for (i = BLD_ACTIVE_STORY; i < BLD_STORY_CAP; i++)
        st->room.story[i][0] = 0xFFu;        /* C918 = C724+4*7D */
    for (i = BLD_ACTIVE_UNITS; i < BLD_UNIT_CAP; i++)
        st->units[(size_t)i * BLD_UNIT_STRIDE] = 0xFFu;
    for (i = 0; i < BLD_SPAWN_N; i++) {
        st->pos_393c[i] = 0u;
        st->pos_406a[i] = 0u;
        st->pos_4036[i] = 0xFFFFu;
        st->pos_4004[i] = 0xFFFFu;
        if (i < 16u) {
            st->pos_4046[i] = 0xFFFFu;
            st->pos_4014[i] = 0xFFFFu;
        }
        if (i < BLD_POS_RECS) {
            st->pos_save_x[i] = 0xFFFFu;
            st->pos_save_y[i] = 0xFFFFu;
        }
    }
    st->pos_4074 = 1u;
    st->pos_406a[4] = 1u; /* 4072 entry 0 */
    st->pos_3999 = 0u;
    st->pos_3998 = 0u;

    xbase = (u16)((bld_rng_draw(st) & 1u) + 0xA72u);
    ybase = (u16)((bld_rng_draw(st) & 1u) + 0x805Du);
    bound = (u16)((bld_rng_draw(st) & 3u) + 0x0Au);

    for (i = 8; i < bound; i++) {
        size_t o = (size_t)i * BLD_UNIT_STRIDE;
        unsigned j;
        u16 sum;
        st->units[o] = 0u;                  /* C614 byte 0 */
        st->units[o + 0x0Cu] = 8u;           /* C620 */
        st->d55e[8u + i] = 0xFEu;            /* D566 = D55E+8 */
        st->pos_40a2[i] = 0x1Cu;
        st->stream_0216[i][0] = 0x02E0u;     /* [i*4+0x216] */
        st->stream_0216[i][1] = 0x2FE8u;     /* [i*4+0x218] */
        st->pos_3928[i] = 6u;
        st->pos_3974[i] = 6u;
        st->pos_407a[i] = 1u;
        st->pos_4014[i] = (u16)((s16)(s8)s_ds1e7a[i] + (s16)xbase);
        st->pos_4046[i] = (u16)((s16)(s8)s_ds1e82[i] + (s16)ybase);
        /* 4014/4046 are 4004/4036 entries 8+i (and 4024/4056 for i>=8). */
        if (i < 16u) {
            st->pos_4004[8u + (unsigned)i] = st->pos_4014[i];
            st->pos_4036[8u + (unsigned)i] = st->pos_4046[i];
        }
        if (i >= 8u && i < 16u) {
            st->pos_save_x[i - 8u] = st->pos_4014[i];
            st->pos_save_y[i - 8u] = st->pos_4046[i];
        }
        for (j = 0; j < 6u; j++)             /* C618..C61D */
            st->units[o + 0x04u + j] = (u8)(bld_rng_draw(st) & 1u);
        sum = (u16)(bld_disp_d6(st) + bld_disp_d6(st)); /* 0800:19DD */
        st->units[o + 0x01u] = (u8)sum;      /* C615 */
        st->units[o + 0x0Fu] = (u8)(10u * sum); /* C623 = 10*C615 */
        /* 207F:0BC0 -> cwd; mov cx,8; idiv cx; store DL. The draw is
         * 0..0xFF (AH = 0), so the signed remainder is 0..7. */
        st->units[o + 0x0Bu] = (u8)((s16)bld_rng_draw(st) % 8);
    }
    /* 11B8:136D: push 0xFFFF; lcall 183B:000A. The body is the battle
     * setup/turn driver (see BldCombatSetupCb): with arg != 0 it skips the
     * 8-record position copy (183B:0057..00A1), clears the 24-slot path,
     * order and target arrays, then runs the state-dependent party/story
     * rebuild and its four conditional RNG sites. A host may run it; the
     * library records the call and otherwise keeps the UI request. */
    st->battle_setup_arg = 0xFFFFu;
    st->battle_setup_calls++;
    if (st->link && st->link->combat_setup) {
        if (st->link->combat_setup(st->link->combat_setup_ctx, st, -1))
            return 1;
        return 0;
    }
    bld_disp_ui(st, BLD_UI_183B_000A, 0xFFFFu);
    return 0;
}

/* 11B8:152F (file 0xE4AF): called by F5 case 0x28 (1CD3:13EC). Verified
 * prefix/tail from UNBTECH_11B8.asm 152F..16AE:
 *   for i=1..7: [3FE9+i]=C614[i].byte0; C614[i].byte0=FF
 *   for i=0..3: [D452+i]=C724[i].byte0; C724[i].byte0=FF
 *   cursor = (0xD10, 0x7024); C620[0] = 8
 *   0FDC:0629(9)                     (mission host or UI request)
 *   cursor = (0xD00, 0x7014)
 *   for i=1..7: C614[i].byte0=[3FE9+i]
 *   for i=0..3: C724[i].byte0=[D452+i]; [D452+i]=FF
 *   if [014A] != 0: for i=0..3 while C724[i].byte0 == FF:
 *       copy 0x7D bytes from [54F2]:03EA into C724[i]; then the original
 *       sets i=5, increments to 6 and exits (only the first empty slot is
 *       filled).
 * The [54F2]:03EA bytes are the STINGER template (see s_mech_stinger);
 * the selector identity is inferred. 0FDC:0629(9) is a synchronous mission
 * host call; if the host asks to yield, there is no continuation inside
 * this helper, so the request is recorded in mission_pending and the tail
 * still runs. */
static void bld_disp_152f(BldState *st)
{
    unsigned i, j;
    for (i = 1; i < BLD_ACTIVE_UNITS; i++) {
        u8 *rec = st->units + (size_t)i * BLD_UNIT_STRIDE;
        st->room.unit_backup[i] = rec[0];
        rec[0] = BLD_UNIT_EMPTY;
    }
    for (i = 0; i < BLD_ACTIVE_STORY; i++) {
        st->room.stored[i] = st->room.story[i][0];
        st->room.story[i][0] = 0xFFu;
    }
    st->cursor_x = 0x0D10u;
    st->cursor_y = 0x7024u;
    st->units[0x0Cu] = 8u;                    /* C620[0] */
    if (st->link && st->link->mission) {
        if (st->link->mission(st->link->mission_ctx, st, 9))
            st->mission_pending = 1u;
    } else {
        bld_disp_ui(st, BLD_UI_0FDC_0629, 9u);
    }
    st->cursor_x = 0x0D00u;
    st->cursor_y = 0x7014u;
    for (i = 1; i < BLD_ACTIVE_UNITS; i++)
        st->units[(size_t)i * BLD_UNIT_STRIDE] = st->room.unit_backup[i];
    for (i = 0; i < BLD_ACTIVE_STORY; i++) {
        st->room.story[i][0] = st->room.stored[i];
        st->room.stored[i] = 0xFFu;
    }
    if (st->w014a != 0u) {
        for (i = 0; i < BLD_ACTIVE_STORY; i++) {
            if (st->room.story[i][0] != 0xFFu)
                continue;
            for (j = 0; j < BLD_STORY_STRIDE; j++)
                st->room.story[i][j] = s_mech_stinger[j];
            break;   /* original sets i=5 then increments to 6 */
        }
    }
}

/* 1467:0002 (file 0xEED2) party-mech assignment screen, called by F5 cases
 * 0x1B (arg 0), 0x27 (arg 1) and 0x2E (arg 0). The verified state part
 * (UNBTECH_1467.asm 0002..00C2 and 0234):
 *   arg != 0: C620[i] = 8 for i<8; C724[i][0x79] = C724[i][0x7A] = FF for
 *             i<4.
 *   arg == 0: for i<4 with C724[i].byte0 != FF:
 *             if +0x79 != FF: C620[0x11 * +0x79] = i
 *             if +0x7A != FF: C620[0x11 * +0x7A] = i
 *   both: count occupied C614 slots -> menu 0x17 record +6 (rows) = count+1,
 *         record +2 (top) = current text cursor Y, then text cursor Y = 0x0A.
 * The rest of the routine is an interactive assignment loop (menu 0x17 and
 * Yes/No prompts); it is delegated as BLD_UI_1467_0002. It draws no RNG
 * itself (the nested 0FDC:0008(0x17) may). */
static void bld_disp_1467_0002(BldState *st, u16 arg)
{
    unsigned i, count = 0;
    if (arg != 0u) {
        for (i = 0; i < BLD_ACTIVE_UNITS; i++)
            st->units[(size_t)i * BLD_UNIT_STRIDE + 0x0Cu] = 8u;
        for (i = 0; i < BLD_ACTIVE_STORY; i++)
            st->room.story[i][0x79] = st->room.story[i][0x7A] = 0xFFu;
    } else {
        for (i = 0; i < BLD_ACTIVE_STORY; i++) {
            u8 p, q;
            if (st->room.story[i][0] == 0xFFu)
                continue;
            p = st->room.story[i][0x79];
            q = st->room.story[i][0x7A];
            if (p != 0xFFu)
                st->units[(size_t)p * BLD_UNIT_STRIDE + 0x0Cu] = (u8)i;
            if (q != 0xFFu)
                st->units[(size_t)q * BLD_UNIT_STRIDE + 0x0Cu] = (u8)i;
        }
    }
    for (i = 0; i < BLD_ACTIVE_UNITS; i++) {
        if (st->units[(size_t)i * BLD_UNIT_STRIDE] != BLD_UNIT_EMPTY)
            count++;
    }
    st->menu17_top = st->text_y;         /* [552C]:0202 */
    st->menu17_rows = (u16)(count + 1u); /* [552C]:0206 */
    st->text_y = 0x0Au;                 /* 2A0F:374E = 0x0A */
    bld_disp_ui(st, BLD_UI_1467_0002, arg);
}

void bld_assign_1467_0002(BldState *st, u16 arg)
{
    if (!st)
        return;
    bld_disp_1467_0002(st, arg);
}

unsigned bld_party_menu_candidates(const BldState *st,
                                   u8 list[BLD_ACTIVE_STORY])
{
    unsigned i, count = 0;
    if (!list)
        return 0;
    memset(list, 0, BLD_ACTIVE_STORY);
    if (!st)
        return 0;
    if (st->state[0x18u] != 0u) {          /* D324 stored-party filter */
        for (i = 0; i < BLD_ACTIVE_STORY; i++) {
            if (st->room.stored[i] != 0xFFu)
                list[count++] = (u8)i;
        }
    } else {
        for (i = 0; i < BLD_ACTIVE_STORY; i++) {
            if (st->room.story[i][0] != 0xFFu)
                list[count++] = (u8)i;
        }
    }
    return count;
}

/* 11B8:1762 (file 0xE752): ammo-purchase screen, called by F5 case 0x2C
 * (1CD3:0CE0). It first runs the 1467:0B98 party-mech menu (modelled below:
 * prompt, candidate list, menu 0x17, selected story slot), then scans
 * story[cur][0x33..0x55] for up to ten weapon ids in 0x10..0x20. Entries
 * 0x18 and >= 0x1A (the ammo-using weapons) are offered one by one:
 *   capacity = (u8)story[cur][0x6B] - (u8)story[cur][0x27+i]
 *   qty = 1543:0CDE()  (the internal editor or BldNumberCb)
 *   qty > capacity: print the carry warning + key wait, buy capacity
 *   buy loop: while rounds: price = DS:0x2046[weapon_id] (the 0x2060
 *             table for ids >= 0x1A, exact bytes below; 0x18 is constant 2);
 *             if price > credits stop; story[+0x27+i]++,
 *             credits -= price, rounds--, 1631:1FDF.
 *   leftover rounds: print the out-of-money line + key wait.
 * any weapon with bit 7 set sets the damaged flag: the damaged message is
 * printed (and waits) at the end. No RNG is drawn (0CDE draws none). */
/* DS:0x2046 + id for ids 0x18..0x20 (exact bytes, file 0x3C1F6..0x3C1FF;
 * no writer of DS:0x2046 exists in the exported code). The base sits in the
 * tail of the damaged-weapon message at DS:0x2008 ("...a waste." ends at
 * 0x205F) but only ids 0x18/0x19 would read the text bytes '.', NUL; 0x18
 * uses the constant 2 (18D5: cmp byte,18h skips the table read) and 0x19 is
 * never processed (19A9 skips < 0x1A). The real price table is
 * DS:0x2060..0x2066 = 0A 0F 19 1E 1E 3C 50 for LRM5, LRM10, LRM15, LRM20,
 * SRM2, SRM4, SRM6 (index id - 0x18 = 2..8 here). */
static const u8 s_ammo_price[9] = {
    0x2Eu, 0x00u, 0x0Au, 0x0Fu, 0x19u, 0x1Eu, 0x1Eu, 0x3Cu, 0x50u
};

/* 11B8:1762 entry filter. The scan masks raw & 0x7F and keeps only
 * 0x10..0x20; the processing branch is `raw == 0x18 || (s8)raw >= 0x1A`
 * (19B2 cmp/jl, signed), so damaged bit-7 values 0x90..0xA0 are skipped
 * before any name/price table access. Reachable processed raws are thus
 * 0x18 or 0x1A..0x20. The C helper keeps the upper bound explicit so a
 * malformed/staged array cannot read past s_ammo_price[9] or weapon names
 * (original indexes DS:0x2046+raw unchecked; OPEN guard). */
static int bld_ammo_weapon_ok(u8 raw)
{
    if (raw == 0x18u)
        return 1;
    if ((s8)raw < 0x1A)
        return 0;
    return raw <= 0x20u;
}

static u16 bld_ammo_price_for(u8 raw)
{
    if (raw == 0x18u)
        return 2u;
    if ((s8)raw < 0x1A || raw > 0x20u)
        return 0u;
    return (u16)s_ammo_price[(unsigned)raw - 0x18u];
}

static const char *const s_ammo_text[BLD_AMMO_YOUR + 1] = {
    "Buy ammo for:\r",
    " could use some ammunition.  You've expended ",
    "\x06\x0F" " rounds.\r\rReloads cost ",
    "\x06\x0F" " C-bills each.  How many do you want to buy? ",
    "\rThat's more than you can carry for that weapon.",
    "\r\rYou ran out of money before the ammo bay was filled.",
    "You don't have any functional weapons that require ammunition.",
    "\r\r\rSome of your weaponry is damaged, so selling you ammunition"
    " for it would be a waste.",
    " has maximum ammunition right now.",
    "Your "
};

static void bld_ammo_print(BldState *st, BldAmmoText id)
{
    bld_disp_print(st, BLD_PRINT_AMMO_TEXT, (u16)id,
                   (const u8 *)s_ammo_text[id], strlen(s_ammo_text[id]));
}

/* 1467:0B98 party-mech menu, as already modelled by F5 case 0x22: candidate
 * slots are D452[i] != FF when D324 (state[0x18]) != 0, else C724[i].byte0
 * != FF; menu 0x17 top = text_y, rows = count, then top = 1, selection
 * starts 0 and is read back from menu_cb; the selected candidate becomes
 * cur_story. Prints the same pilot + "'s " + mech formatter as the
 * blocking path (bld_party_print_candidate). */
static void bld_party_menu_model(BldState *st)
{
    u8 cand[BLD_ACTIVE_STORY];
    unsigned i, n = 0;
    int sel;

    for (i = 0; i < BLD_ACTIVE_STORY; i++) {
        int ok = st->state[0x18] != 0u
                     ? (st->room.stored[i] != 0xFFu)
                     : (st->room.story[i][0] != 0xFFu);
        if (ok)
            cand[n++] = (u8)i;
    }
    st->menu17_top = st->text_y;
    for (i = 0; i < n; i++)
        bld_party_print_candidate(st, cand[i]);
    st->menu17_rows = (u16)n;
    st->menu_sel[0x17] = 0u;
    sel = st->menu_cb ? st->menu_cb(st->cb_ctx, 0x17u) : 0;
    if (sel < 0 || (unsigned)sel >= n)
        sel = 0;
    st->menu_sel[0x17] = (u16)sel;
    st->party_cur_story = n ? (u16)cand[sel] : 0u;
    st->room.cur_story = (u8)(st->party_cur_story & 0x03u);
    st->menu17_top = 1u;
}

static void bld_disp_1762(BldState *st)
{
    u8 found[10];
    unsigned i, cur, idx;
    int any_ammo = 0, damaged = 0;

    /* 1762 entry: 1E56:0388, "Buy ammo for:\r", then 1467:0B98. */
    emit_event(st, BLD_EV_CLEAR, 0xF5u, st->ip, 0u, 0u, NULL, 0u);
    bld_ammo_print(st, BLD_AMMO_BUY);
    bld_party_menu_model(st);
    cur = st->party_cur_story;
    if (cur >= BLD_STORY_CAP)
        cur = 0;
    memset(found, 0, sizeof found);
    idx = 0x33;
    for (i = 0; i < 10; i++) {
        int got = 0;
        while (idx < 0x56) {
            u8 raw = st->room.story[cur][idx++];
            u8 v = (u8)(raw & 0x7Fu);
            if (v >= 0x10u && v <= 0x20u) {
                found[i] = raw;
                got = 1;
                break;
            }
        }
        if (!got)
            break;
    }
    for (i = 0; i < 10; i++) {
        if (found[i] == 0x18u || (s8)found[i] >= 0x1A)
            any_ammo = 1;
        if (found[i] & 0x80u)
            damaged = 1;
    }
    if (!any_ammo) {
        bld_disp_print(st, BLD_PRINT_AMMO_TEXT, BLD_AMMO_NONE,
                       (const u8 *)s_ammo_text[BLD_AMMO_NONE],
                       strlen(s_ammo_text[BLD_AMMO_NONE]));
        if (!damaged)
            bld_disp_keywait(st);
    } else {
        for (i = 0; i < 10; i++) {
            u8 raw = found[i];
            u8 id = (u8)(raw & 0x7Fu);
            u16 diff, price0;
            u32 qty;
            if (!bld_ammo_weapon_ok(raw))
                continue;   /* 19A9: only ammo-using weapons; damaged skip */
            diff = (u16)((u16)st->room.story[cur][0x6B] -
                         (u16)st->room.story[cur][0x27u + i]);
            bld_ammo_print(st, BLD_AMMO_YOUR);
            /* Name table base is DS:0x2EC7 = one 0x11 record before the
             * verified 0x2ED8 table, so weapon id `id` is table entry
             * id-1 (18E2: lea ax,[bx+2EC7h]). */
            bld_disp_weapon(st, (u8)(id - 1u));
            if (diff == 0u) {   /* 1A09: full magazine */
                bld_ammo_print(st, BLD_AMMO_MAX);
                bld_disp_keywait(st);
                continue;
            }
            st->party_points = diff;
            bld_ammo_print(st, BLD_AMMO_NEED);
            bld_disp_print_s16(st, (s16)diff);
            bld_ammo_print(st, BLD_AMMO_ROUNDS);
            emit_event(st, BLD_EV_WINDOW_FG, 0xF5u, st->ip, 0x0Au, 0u,
                       NULL, 0u);   /* 0800:28A2 */
            /* 18CE: raw 0x18 keeps the constant 2; >= 0x1A reads
             * DS:0x2046 + raw = the 0x2060 price table. */
            price0 = bld_ammo_price_for(raw);
            bld_disp_print_s16(st, (s16)price0);
            bld_ammo_print(st, BLD_AMMO_EACH);
            qty = bld_disp_number(st);
            if ((qty & 0xFFFFu) == 0u && (qty >> 16) == 0u)
                continue;
            /* 1911/1906: the 32-bit qty is compared against the SIGNED
             * 16-bit capacity (cwd); a negative capacity always warns. */
            if ((s32)qty > (s32)(s16)diff) {
                bld_disp_print(st, BLD_PRINT_AMMO_TEXT, BLD_AMMO_CARRY,
                               (const u8 *)s_ammo_text[BLD_AMMO_CARRY],
                               strlen(s_ammo_text[BLD_AMMO_CARRY]));
                bld_disp_keywait(st);
                st->party_points = diff;
            } else {
                st->party_points = (u16)qty;
            }
            while (st->party_points != 0u) {
                u16 price = price0;
                if ((u32)price > st->credits)
                    break;
                st->room.story[cur][0x27u + i]++;
                st->credits -= price;
                st->party_points--;
            }
            if (st->party_points != 0u) {
                bld_disp_print(st, BLD_PRINT_AMMO_TEXT, BLD_AMMO_MONEY,
                               (const u8 *)s_ammo_text[BLD_AMMO_MONEY],
                               strlen(s_ammo_text[BLD_AMMO_MONEY]));
                bld_disp_keywait(st);
            }
            bld_disp_ui(st, BLD_UI_1631_1FDF, 0u);
        }
    }
    if (damaged) {
        bld_disp_print(st, BLD_PRINT_AMMO_TEXT, BLD_AMMO_DAMAGED,
                       (const u8 *)s_ammo_text[BLD_AMMO_DAMAGED],
                       strlen(s_ammo_text[BLD_AMMO_DAMAGED]));
        bld_disp_keywait(st);
    }
}


/* --- Blocking 11B8:1762 ammo purchase (F5 case 0x2C, 2026-12-27k) ---
 * Mirrors the 11B8:1762 flow but hands each interactive wait to the loop:
 * the 1467:0B98 party menu 0x17 (candidates printed as story names + CR),
 * each 1543:0CDE quantity editor, and every 1F3D:0259 key wait (full bay,
 * carry warning, out of money, no ammo, damaged weapons). The flow is one
 * continuation state machine; legacy blocking_ui==0 keeps the synchronous
 * bld_disp_1762 above unchanged. */
#define BLD_AMMO_STAGE_NONE        0u
#define BLD_AMMO_STAGE_AFTER_MAX   1u
#define BLD_AMMO_STAGE_AFTER_CARRY 2u
#define BLD_AMMO_STAGE_AFTER_MONEY 3u
#define BLD_AMMO_STAGE_END         4u

static unsigned bld_ammo_party_candidates(const BldState *st,
                                          u8 list[BLD_ACTIVE_STORY])
{
    unsigned i, n = 0;
    for (i = 0; i < BLD_ACTIVE_STORY; i++) {
        int ok = st->state[0x18] != 0u
                     ? (st->room.stored[i] != 0xFFu)
                     : (st->room.story[i][0] != 0xFFu);
        if (ok)
            list[n++] = (u8)i;
    }
    return n;
}

static int bld_ammo_num_edit_key(char buf[8], u8 *len, int key, u32 *out)
{
    if (key == 0x0D) {
        u32 v = 0u;
        unsigned i;
        for (i = 0; i < (unsigned)*len; i++)
            v = v * 10u + (u32)(buf[i] - '0');
        if (out)
            *out = v;
        return 1;
    }
    if (key >= '0' && key <= '9') {
        if (*len < 7u) {
            if (*len != 0u && buf[0] == '0') {
                memmove(buf, buf + 1u, (size_t)*len);
                (*len)--;
            }
            buf[*len] = (char)key;
            (*len)++;
            buf[*len] = '\0';
        }
        return 0;
    }
    if (key == 0x1B) {
        buf[0] = '0';
        buf[1] = '\0';
        *len = 1u;
        return 0;
    }
    if (key == 0x08) {
        if (*len != 0u) {
            (*len)--;
            buf[*len] = '\0';
        }
        return 0;
    }
    return 0;
}

static int bld_ammo_run_next(BldState *st);

static void bld_ammo_run_buy(BldState *st)
{
    unsigned cur = st->party_cur_story;
    unsigned i = st->ammo_i;
    if (cur >= BLD_STORY_CAP)
        cur = 0u;
    while (st->party_points != 0u) {
        if ((u32)st->ammo_price > st->credits)
            break;
        st->room.story[cur][0x27u + i]++;
        st->credits -= (u32)st->ammo_price;
        st->party_points--;
        bld_disp_ui(st, BLD_UI_1631_1FDF, 0u); /* 1962: call 1FDF per round */
    }
    if (st->party_points != 0u) {
        bld_ammo_print(st, BLD_AMMO_MONEY);
        st->ammo_wait = (u8)BLD_AMMO_WAIT_KEY;
        st->ammo_stage = (u8)BLD_AMMO_STAGE_AFTER_MONEY;
        return;
    }
    bld_disp_ui(st, BLD_UI_1631_1FDF, 0u);     /* 1998: call 1FDF */
    st->ammo_i++;
    st->ammo_wait = (u8)BLD_AMMO_WAIT_NONE;
    st->ammo_stage = (u8)BLD_AMMO_STAGE_NONE;
    (void)bld_ammo_run_next(st);
}

static int bld_ammo_run_next(BldState *st)
{
    unsigned cur = st->party_cur_story;
    if (cur >= BLD_STORY_CAP)
        cur = 0u;
    while (st->ammo_i < 10u) {
        unsigned i = st->ammo_i;
        u8 raw = st->ammo_found[i];
        u8 id = (u8)(raw & 0x7Fu);
        u16 diff, price;
        if (!bld_ammo_weapon_ok(raw))
            goto next;
        emit_event(st, BLD_EV_CLEAR, 0xF5u, st->ip, 0u, 0u, NULL, 0u);
        bld_ammo_print(st, BLD_AMMO_YOUR);
        bld_disp_weapon(st, (u8)(id - 1u));
        diff = (u16)((u16)st->room.story[cur][0x6B] -
                     (u16)st->room.story[cur][0x27u + i]);
        if (diff == 0u) {
            st->ammo_raw = raw;
            bld_ammo_print(st, BLD_AMMO_MAX);
            st->ammo_wait = (u8)BLD_AMMO_WAIT_KEY;
            st->ammo_stage = (u8)BLD_AMMO_STAGE_AFTER_MAX;
            return 1;
        }
        st->ammo_raw = raw;
        st->ammo_diff = diff;
        st->party_points = diff;
        bld_ammo_print(st, BLD_AMMO_NEED);
        bld_disp_print_s16(st, (s16)diff);
        bld_ammo_print(st, BLD_AMMO_ROUNDS);
        emit_event(st, BLD_EV_WINDOW_FG, 0xF5u, st->ip, 0x0Au, 0u,
                   NULL, 0u);   /* 0800:28A2 */
        price = bld_ammo_price_for(raw);
        st->ammo_price = price;
        bld_disp_print_s16(st, (s16)price);
        bld_ammo_print(st, BLD_AMMO_EACH);
        st->ammo_num_len = 1u;
        st->ammo_num_buf[0] = '0';
        st->ammo_num_buf[1] = '\0';
        emit_event(st, BLD_EV_WINDOW_FG, 0xF5u, st->ip,
                   (u16)(st->adapter == 0u ? 1u : 2u), 0u, NULL, 0u);
        st->ammo_wait = (u8)BLD_AMMO_WAIT_NUMBER;
        st->ammo_stage = (u8)BLD_AMMO_STAGE_NONE;
        return 1;
next:
        st->ammo_i++;
    }
    if (st->ammo_damaged) {
        bld_ammo_print(st, BLD_AMMO_DAMAGED);
        st->ammo_wait = (u8)BLD_AMMO_WAIT_KEY;
        st->ammo_stage = (u8)BLD_AMMO_STAGE_END;
        return 1;
    }
    st->ammo_wait = (u8)BLD_AMMO_WAIT_NONE;
    st->ammo_stage = (u8)BLD_AMMO_STAGE_NONE;
    return 0;
}

static int bld_ammo_scan_start(BldState *st)
{
    unsigned cur = st->party_cur_story;
    unsigned i, idx;
    int any_ammo = 0, damaged = 0;
    if (cur >= BLD_STORY_CAP)
        cur = 0u;
    st->party_cur_story = (u16)cur;
    memset(st->ammo_found, 0, sizeof st->ammo_found);
    idx = 0x33;
    for (i = 0; i < 10u; i++) {
        int got = 0;
        while (idx < 0x56u) {
            u8 raw = st->room.story[cur][idx++];
            u8 v = (u8)(raw & 0x7Fu);
            if (v >= 0x10u && v <= 0x20u) {
                st->ammo_found[i] = raw;
                got = 1;
                break;
            }
        }
        if (!got)
            break;
    }
    for (i = 0; i < 10u; i++) {
        if (st->ammo_found[i] == 0x18u ||
            (s8)st->ammo_found[i] >= 0x1A)
            any_ammo = 1;
        if (st->ammo_found[i] & 0x80u)
            damaged = 1;
    }
    st->ammo_damaged = (u8)(damaged ? 1u : 0u);
    if (!any_ammo) {
        bld_ammo_print(st, BLD_AMMO_NONE);
        if (damaged)
            bld_ammo_print(st, BLD_AMMO_DAMAGED);
        st->ammo_wait = (u8)BLD_AMMO_WAIT_KEY;
        st->ammo_stage = (u8)BLD_AMMO_STAGE_END;
        return 1;
    }
    st->ammo_i = 0u;
    return bld_ammo_run_next(st);
}

static int bld_disp_1762_blocking(BldState *st)
{
    u8 list[BLD_ACTIVE_STORY];
    unsigned i, n;
    emit_event(st, BLD_EV_CLEAR, 0xF5u, st->ip, 0u, 0u, NULL, 0u);
    bld_ammo_print(st, BLD_AMMO_BUY);
    n = bld_ammo_party_candidates(st, list);
    st->party_cur_story = n ? (u16)list[0] : 0u;
    st->room.cur_story = (u8)(st->party_cur_story & 0x03u);
    st->menu17_top = st->text_y;   /* [56B6]:0202 = [374E] before prints */
    for (i = 0; i < n; i++) {
        st->room.cur_story = list[i];
        bld_party_print_candidate(st, list[i]);
    }
    st->menu17_rows = (u16)n;
    st->menu_sel[0x17] = 0u;
    st->ammo_wait = (u8)BLD_AMMO_WAIT_NONE;
    st->ammo_stage = (u8)BLD_AMMO_STAGE_NONE;
    if (n == 0u) {
        st->menu17_top = 1u;   /* 1467:0B98 tail */
        return bld_ammo_scan_start(st);
    }
    st->ammo_wait = (u8)BLD_AMMO_WAIT_MENU17;
    return 1;
}

int bld_ammo_wait_kind(const BldState *st)
{
    return st ? (int)st->ammo_wait : 0;
}

void bld_ammo_continue_menu(BldState *st, int sel)
{
    u8 list[BLD_ACTIVE_STORY];
    unsigned n;
    if (!st || st->ammo_wait != BLD_AMMO_WAIT_MENU17)
        return;
    n = bld_ammo_party_candidates(st, list);
    if (sel < 0 || (unsigned)sel >= n)
        sel = 0;
    st->menu_sel[0x17] = (u16)sel;
    st->party_cur_story = n ? (u16)list[sel] : 0u;
    st->room.cur_story = (u8)(st->party_cur_story & 0x03u);
    st->menu17_top = 1u;          /* 1467:0B98 tail write */
    st->ammo_wait = (u8)BLD_AMMO_WAIT_NONE;
    st->ammo_stage = (u8)BLD_AMMO_STAGE_NONE;
    (void)bld_ammo_scan_start(st);
}

int bld_ammo_number_key(BldState *st, int key)
{
    u32 v = 0u;
    if (!st || st->ammo_wait != BLD_AMMO_WAIT_NUMBER)
        return 0;
    if (!bld_ammo_num_edit_key(st->ammo_num_buf, &st->ammo_num_len, key,
                               &v))
        return 0;
    emit_event(st, BLD_EV_WINDOW_FG, 0xF5u, st->ip, 0x0Fu, 0u, NULL, 0u);
    st->ammo_wait = (u8)BLD_AMMO_WAIT_NONE;
    st->ammo_stage = (u8)BLD_AMMO_STAGE_NONE;
    if (v == 0u) {                 /* 1903: jump 199D (next weapon) */
        st->ammo_i++;
        (void)bld_ammo_run_next(st);
        return 1;
    }
    if ((s32)v > (s32)(s16)st->ammo_diff) {
        bld_ammo_print(st, BLD_AMMO_CARRY);
        st->party_points = st->ammo_diff;
        st->ammo_wait = (u8)BLD_AMMO_WAIT_KEY;
        st->ammo_stage = (u8)BLD_AMMO_STAGE_AFTER_CARRY;
        return 1;
    }
    st->party_points = (u16)v;
    bld_ammo_run_buy(st);
    return 1;
}

void bld_ammo_key_dismiss(BldState *st)
{
    u8 stage;
    if (!st || st->ammo_wait != BLD_AMMO_WAIT_KEY)
        return;
    st->ammo_wait = (u8)BLD_AMMO_WAIT_NONE;
    stage = st->ammo_stage;
    st->ammo_stage = (u8)BLD_AMMO_STAGE_NONE;
    switch (stage) {
    case BLD_AMMO_STAGE_AFTER_MAX:
        st->ammo_i++;
        (void)bld_ammo_run_next(st);
        break;
    case BLD_AMMO_STAGE_AFTER_CARRY:
        bld_ammo_run_buy(st);
        break;
    case BLD_AMMO_STAGE_AFTER_MONEY:
        bld_disp_ui(st, BLD_UI_1631_1FDF, 0u); /* 1998 */
        st->ammo_i++;
        (void)bld_ammo_run_next(st);
        break;
    case BLD_AMMO_STAGE_END:
    default:
        break;
    }
}

int bld_dispatch_state(void *ctx, u8 case_id, BldState *st)
{
    unsigned i;
    (void)ctx;
    if (!st)
        return 0;
    switch (case_id) {
    case 0x01u: { /* 1CD3:0027 (file 0x18157): enter building / arena prep.
                   * Reko prints the template segment as 2FE8h (link+0x800);
                   * the encoded word is 0x27E8 (runtime 2965). */
        const u8 *tpl = s_mech_locust;      /* [bp-12h/-10h] = 2F0:27E8 */
        unsigned k;
        st->d55e[0] = 0u;                   /* [569C]:D55E */
        if (st->state[0x02] != 0u) {        /* cmp byte es:[D30E],0 */
            st->d55e[0] = 0x92u;
            tpl = s_mech_wasp;             /* [bp-12h] = 36Dh */
            if (st->state[0x02] == 2u)      /* cmp byte es:[D30E],2 */
                tpl = s_mech_chameleon;    /* [bp-12h] = 4E4h */
        }
        st->units[0x0Cu] = 0u;             /* mov byte es:[C620],0 */
        for (i = 0; i < BLD_STORY_STRIDE; i++)
            st->room.story[0][i] = tpl[i];   /* es:[bx+C724] */
        st->room.story[0][0x79] = 0u;      /* mov byte es:[C79D],0 */
        /* [56A0]:3938 == 0 (BldLink.scripted; no link stages 0): 0800:48B7
         * (0,0). Its entry 0800:4900 draws exactly one raw RNG; the rest of
         * the body is a text screen (OPEN, reported as a UI request). */
        if (!(st->link && st->link->scripted)) {
            (void)bld_rng_draw(st);
            bld_disp_ui(st, BLD_UI_0800_48B7, 0u);
        }
        st->cursor_y = 0xC04Fu;            /* [56A2]:A44D */
        st->stream_01f6 = 0x0280u;         /* [56A4]:01F6 */
        st->stream_01f8 = 0x27E8u;         /* [56A4]:01F8 (runtime 2965) */
        st->cursor_x = 0x0C3Cu;            /* [56A6]:A44B */
        st->render_passes = 0u;
        while (st->cursor_x < 0x0C40u) {   /* cmp [A44B],0C40h; jnc */
            bld_disp_ui(st, BLD_UI_0800_1732, 0u); /* 0800:1732(0) */
            for (k = 0; k < 6u; k++) {
                /* 0800:240B, 207F:1314(A44D,A44B), 207F:18EF,
                 * 0800:051B, 1F3D:06C3: presentation only (the verified
                 * direct bodies are RNG-free). */
                st->render_passes++;
                if ((s16)st->render_3ff4 > 8)   /* jle 00E2h */
                    bld_wait_frames(st, 3u);    /* 1F3D:0006(3) */
            }
            st->cursor_x++;
        }
        bld_disp_ui(st, BLD_UI_0800_1732, 0u); /* final 0800:1732(0) */
        /* 0FDC:0629((s8)D30C[0]) mission engine.  A BldLink.mission host
         * runs/drives it: a nonzero return asks the resumable walk to yield
         * dispatch until the host finishes the mission (then bld_resume
         * continues the script at the byte after F5 01).  No host keeps the
         * legacy UI request and the pinned replay text/trace. */
        if (st->link && st->link->mission) {
            if (st->link->mission(st->link->mission_ctx, st,
                                  (int)(s8)st->state[0x00]))
                return 1;
            break;
        }
        bld_disp_ui(st, BLD_UI_0FDC_0629, (u16)(s16)(s8)st->state[0x00]);
        break;
    }
    case 0x02u: /* 1CD3:0187: greeting by story slot 0 byte 0. Reads only. */
        if (st->room.story[0][0] == 'L') {
            bld_disp_print(st, BLD_PRINT_LOCUST, 0u, s_greet_locust,
                           sizeof s_greet_locust - 1u);
        } else {
            if (st->room.story[0][0] == 'W')
                bld_disp_print(st, BLD_PRINT_WASP, 0u, s_greet_wasp,
                               sizeof s_greet_wasp - 1u);
            else
                bld_disp_print(st, BLD_PRINT_CHAMELEON, 0u, s_greet_chameleon,
                               sizeof s_greet_chameleon - 1u);
            bld_disp_print(st, BLD_PRINT_IMPRESSIVE, 0u, s_greet_impressive,
                           sizeof s_greet_impressive - 1u);
        }
        break;
    case 0x03u: /* 1CD3:01C2: exit building: clear story slot 0, mark unit
                 * 0 +0xC, reset the cursor, and (only when state[4],
                 * aD310, is 0) drop the marker entries tagged 0x7C. */
        st->room.story[0][0] = 0xFFu;
        st->units[0x0Cu] = 8u;         /* C620 = C614 + 0xC, slot 0 */
        st->cursor_x = 0x0C2Eu;       /* [56A6]:0A44B */
        st->cursor_y = 0xC076u;       /* [56A2]:0A44D */
        if (st->state[0x04u] == 0u) {  /* D310 - D30C = 4 */
            (void)story_marker_clear_tagged(st->d457, st->d497, st->d4d7,
                                            BLD_MARK_N);
        }
        break;
    case 0x04u: /* 1CD3:0231: three direct-drawn decimal lines. Reads only.
                 * C618 = C614+4, so the flat bytes are units[4..6] (the
                 * original indexes es:[bx+0C618h] with bx = i, no stride). */
        for (i = 0; i < 3u; i++) {
            u16 prod = (u16)((int)(s8)st->units[4u + i] * 0x7D);
            s16 val = (s16)(u16)(prod + 0x4Bu);
            size_t n = bld_format_num16(st->fmt, sizeof st->fmt,
                                        (u16)val, 10u);
            /* 1F3D:00D5(str 3092:0x12, col 0x27-strlen, row i+5,
             * fg 0x0A, bg 0). */
            emit_event_full(st, BLD_EV_DRAW_TEXT, 0xF5u, st->ip,
                            (u16)(0x27u - (u16)n), (u16)(i + 5u),
                            0x0Au, 0x00u, (const u8 *)st->fmt, n);
        }
        break;
    case 0x05u: { /* 1CD3:02A5 (file 0x183D5): training purchase. */
        int cat = (int)(s8)st->state[0x08u];  /* bD314 */
        int uidx = 4 + cat;                   /* C618 - C614 = 4 */
        int level;
        bld_disp_print(st, BLD_PRINT_TRAIN_INTRO, 0u, s_train_intro,
                       sizeof s_train_intro - 1u);
        if (uidx < 0 || (unsigned)uidx >= sizeof st->units) {
            /* Original reads aC614[4 + (s8)bD314] unchecked: OPEN. No level
             * byte was read, so the level event carries index 0xFFFF (the
             * doc'd "no id read" marker); the skill table index is bD314. */
            bld_disp_print(st, BLD_PRINT_TRAIN_LEVEL, 0xFFFFu, NULL, 0u);
            bld_disp_print(st, BLD_PRINT_TRAIN_SKILL, (u16)(s16)cat, NULL,
                           0u);
            break;
        }
        level = (int)(s8)st->units[(unsigned)uidx];
        /* DS:0x4EA2[level] far pointer; only 0..4 are level text. */
        if (level >= 0 && level < (int)BLD_TRAIN_LEVEL_N)
            bld_disp_print(st, BLD_PRINT_TRAIN_LEVEL, (u16)(s16)level,
                           (const u8 *)s_train_level[level],
                           strlen(s_train_level[level]));
        else
            bld_disp_print(st, BLD_PRINT_TRAIN_LEVEL, (u16)(s16)level,
                           NULL, 0u);
        /* DS:0x4EB6[bD314] far pointer; only 0..2 are skill text. */
        if (cat >= 0 && cat < (int)BLD_TRAIN_SKILL_N)
            bld_disp_print(st, BLD_PRINT_TRAIN_SKILL, (u16)(s16)cat,
                           (const u8 *)s_train_skill[cat],
                           strlen(s_train_skill[cat]));
        else
            bld_disp_print(st, BLD_PRINT_TRAIN_SKILL, (u16)(s16)cat, NULL,
                           0u);
        if (level == 4) {
            bld_disp_print(st, BLD_PRINT_TRAIN_MAXED, 0u, s_train_maxed,
                           sizeof s_train_maxed - 1u);
            st->state[0x09u] = 0u;       /* D315 */
            break;
        }
        {
            /* mov al,7Dh; imul byte [C618+bx]; add ax,4Bh; cwd;
             * cmp dx,D372 / ja fail / jc ok / cmp ax,D370 / ja fail:
             * UNSIGNED 32-bit price compare (dx:ax = sign-extended). */
            s16 p16 = (s16)(u16)((0x7Du *
                                 (int)(s8)st->units[(unsigned)uidx] +
                                 0x4Bu) & 0xFFFFu);
            u32 price = (u32)(s32)p16;
            if (price > st->credits) {
                bld_disp_print(st, BLD_PRINT_TRAIN_POOR, 0u, s_train_poor,
                               sizeof s_train_poor - 1u);
                bld_disp_print(st, BLD_PRINT_TRAIN_COMEBACK, 0u,
                               s_train_comeback,
                               sizeof s_train_comeback - 1u);
                st->state[0x09u] = 0u;
            } else {
                st->state[0x09u] = 1u;
                st->units[(unsigned)uidx]++;  /* inc byte [bx+C618] */
                st->credits -= price;         /* sub D370 / sbb D372 */
                bld_disp_ui(st, BLD_UI_1631_1FDF, 0u);
            }
        }
        break;
    }
    case 0x06u: { /* 1CD3:037A (file 0x184AA): stock holdings display.
                   * The y row of each holding draw is the live text cursor
                   * [56B2]:374E (mirrored in text_y). */
        u16 fg = (st->adapter == 0u) ? 1u : 2u; /* [56AC]:4FBA */
        size_t n = bld_format_num32(st->fmt, sizeof st->fmt, st->credits,
                                    10u);
        /* 1F3D:00D5(3092:12, col 0x27-strlen, row 1, fg, bg 0) */
        emit_event_full(st, BLD_EV_DRAW_TEXT, 0xF5u, st->ip,
                        (u16)(0x27u - (u16)n), 1u, fg, 0u,
                        (const u8 *)st->fmt, n);
        st->stock_count = 0u;           /* [56AE]:E482 = 0 */
        for (i = 0; i < 3u; i++) {
            unsigned o = 0x68u + i * 4u; /* D374 - D30C */
            u32 holding = (u32)st->state[o] |
                          ((u32)st->state[o + 1u] << 8) |
                          ((u32)st->state[o + 2u] << 16) |
                          ((u32)st->state[o + 3u] << 24);
            if (holding == 0u)      /* or ax,[si+D376] then jnz */
                continue;
            emit_event(st, BLD_EV_WINDOW_FG, 0xF5u, st->ip, 0x0Fu, 0u,
                       NULL, 0u);   /* [56B0]:37FE = 0x0F */
            bld_disp_print(st, BLD_PRINT_STOCK_NAME, (u16)i,
                           (const u8 *)s_stock_names[i],
                           strlen(s_stock_names[i]));
            n = bld_format_num32(st->fmt, sizeof st->fmt, holding, 10u);
            emit_event_full(st, BLD_EV_DRAW_TEXT, 0xF5u, st->ip,
                            (u16)(0x27u - (u16)n), st->text_y, fg, 0u,
                            (const u8 *)st->fmt, n);
            st->stock_count++;      /* inc word [56AE]:E482 */
        }
        if (st->stock_count == 0u)
            bld_disp_print(st, BLD_PRINT_STOCK_NONE, 0u, s_stock_none,
                           sizeof s_stock_none - 1u); /* DS:0x49D3 */
        break;
    }
    case 0x07u: /* 1CD3:0725 (file 0x18855): buy stock (see bld_disp_stock). */
        return bld_disp_stock(st, 1);
    case 0x08u: /* 1CD3:04AD (file 0x185DD): sell stock; 04BF is the shared
                 * body both directions run after their guards. */
        return bld_disp_stock(st, 0);
    case 0x0Au: { /* 1CD3:096F: credits decimal, window fg, suffix. */
        size_t n = bld_format_num32(st->fmt, sizeof st->fmt, st->credits,
                                    10u);
        u16 fg = (st->adapter == 0u) ? 1u : 2u; /* [56B0]:37FE; CGA -> 1 */
        emit_event(st, BLD_EV_WINDOW_FG, 0xF5u, st->ip, fg, 0u, NULL, 0u);
        bld_disp_print(st, BLD_PRINT_CREDITS_DIGITS, 0u,
                       (const u8 *)st->fmt, n);
        bld_disp_print(st, BLD_PRINT_CREDITS_SUFFIX, 0u, s_credits_suffix,
                       sizeof s_credits_suffix);
        break;
    }
    case 0x09u: { /* 1CD3:09C7 (file 0x18AF7): armour purchase. */
        u16 idx = st->menu_sel[0x0Eu];    /* [56B6]:0178 menu 0x0E sel */
        if (st->state[0x0Au] != 0u)       /* bD316 */
            idx = st->menu_sel[0x0Du];    /* [56B6]:0168 menu 0x0D sel */
        st->state[0x0Bu] = 0u;            /* D317 */
        if ((unsigned)idx >= BLD_ARMOR_PRICE_N)
            break;   /* DS:0x4F26 beyond the table is adjacent data: OPEN */
        if (st->credits < s_armor_price[idx])
            break;   /* silent return (jnc/ja 32-bit compare) */
        st->credits -= s_armor_price[idx];
        st->state[0x0Bu] = 1u;
        bld_disp_ui(st, BLD_UI_1631_1FDF, 0u);
        /* DS:0x4DDB[idx] read as (s8) (bx = idx, not idx*4). */
        bld_disp_ui2(st, BLD_UI_0FDC_13DE, idx,
                     (u16)(s16)(s8)s_armor_max[idx]);
        break;
    }
    case 0x0Bu: { /* 1CD3:0A4B (file 0x18B7B): weapon purchase. */
        u16 sel = st->menu_sel[0x10u];    /* [56B6]:0198 menu 0x10 sel */
        u16 idx;
        if (st->state[0x0Cu] == 6u)       /* bD318 */
            sel = (u16)(st->menu_sel[0x11u] + 6u); /* [56B6]:01A8 */
        if (st->state[0x0Cu] == 9u)
            sel = (u16)(st->menu_sel[0x12u] + 9u); /* [56B6]:01B8 */
        idx = (u16)(sel - 1u);            /* dec word [bp+6h] */
        st->state[0x0Bu] = 0u;            /* D317 */
        if ((unsigned)idx >= BLD_WEAPON_PRICE_N)
            break;   /* DS:0x4F44 beyond the table overlaps 0x4F6E: OPEN */
        if (st->credits < s_weapon_price[idx])
            break;   /* silent return */
        st->credits -= s_weapon_price[idx];
        st->state[0x0Bu] = 1u;
        bld_disp_ui(st, BLD_UI_1631_1FDF, 0u);
        bld_disp_ui2(st, BLD_UI_0FDC_15E6, (u16)(idx + 1u), 0u);
        break;
    }
    case 0x0Cu: /* 1CD3:0AEA (file 0x18C1A): lcall 0FDC:17B9; jmp 17C0.
                 * Building talk / NPC list (only caller). */
        return bld_disp_talk(st);
    case 0x0Du: { /* 1CD3:0B26 (file 0x18C56): unit-slot picker. */
        u8 list[BLD_ACTIVE_UNITS];
        unsigned n = 0;
        int sel;
        (void)bld_dispatch_state(ctx, 0x0Eu, st); /* call 1CD3:0004(0x0E) */
        for (i = 0; i < BLD_ACTIVE_UNITS; i++)
            list[i] = 0u;
        /* [56B6]:0202 = [56B2]:374E (text cursor Y);
         * [56B6]:0206 = D31A+1; [56B6]:0208 = 0. */
        st->menu17_top = st->text_y;
        st->menu17_rows =
            (u16)((u16)(s16)(s8)st->state[0x0Eu] + 1u);
        st->menu_sel[0x17u] = 0u;
        for (i = 0; i < BLD_ACTIVE_UNITS; i++) {
            u8 id = st->units[(size_t)i * BLD_UNIT_STRIDE];
            if (id == (u8)BLD_UNIT_EMPTY)
                continue;
            bld_disp_pilot(st, (int)(s8)id);  /* DS:0x1CA[id*4] */
            bld_disp_print(st, BLD_PRINT_NEWLINE, 0u, s_newline,
                           sizeof s_newline - 1u); /* 1CD3:181E */
            list[n++] = (u8)i;
        }
        sel = st->menu_cb ? st->menu_cb(st->cb_ctx, 0x17u) : 0;
        if (sel >= 0 && sel < (int)BLD_ACTIVE_UNITS) {
            st->state[0x0Eu] = list[sel]; /* byte write D31A */
            /* 0B5E stores the confirmed selection in record +8. */
            st->menu_sel[0x17u] = (u16)sel;
        }
        /* sel outside 0..7 indexes the local list unchecked: OPEN, leaves
         * state[0x0E] unchanged. */
        break;
    }
    case 0x0Fu: /* 1CD3:0BFC: buy equipment for unit slot bD31A (slot 5). */
    case 0x15u: { /* 1CD3:0C5C: same for slot 6 (+0xA, C624 bit 2). */
        u8 slot = st->state[BLD_STATE_31A];
        unsigned stat_off = (case_id == 0x0Fu) ? 0x09u : 0x0Au;
        u8 bit = (case_id == 0x0Fu) ? 0x01u : 0x02u;
        /* Original: D372 != 0 or D370 >= 0x1F4 (unsigned pair compare),
         * i.e. the 32-bit credit counter is >= 500. */
        if (st->credits >= 500u) {
            u8 *p;
            st->credits -= 500u;       /* sub D370,1F4; sbb D372,0 */
            p = bld_unit_mut(st, slot, stat_off);
            if (p)
                (*p)++;               /* C61D (+9) / C61E (+0xA) */
            p = bld_unit_mut(st, slot, 0x10u);
            if (p)
                *p |= bit;            /* C624 |= 1 / 2 */
            st->state[BLD_STATE_31A] = 1u;
            bld_disp_ui(st, BLD_UI_1631_1FDF, 0u); /* 1CD3:0961 tail */
        } else {
            st->state[BLD_STATE_31A] = 0u; /* 1CD3:0C3D */
        }
        break;
    }
    case 0x17u: /* 1CD3:0CF8: wounded-unit scan -> D325 (state 0x19). */
        st->state[0x19u] = 0u;
        for (i = 0; i < BLD_ACTIVE_UNITS; i++) {
            const u8 *rec = st->units + (size_t)i * BLD_UNIT_STRIDE;
            s16 have;
            if (rec[0] == (u8)BLD_UNIT_EMPTY)
                continue;
            /* mov al,C623 (+0xF); cbw; mov cx,ax; mov al,0Ah;
             * imul byte C615 (+1); cmp ax,cx */
            have = (s16)(s8)rec[0x0Fu];
            if ((s16)(10 * (s8)rec[1]) != have)
                st->state[0x19u] = 1u;
        }
        break;
    case 0x18u: { /* 1CD3:0D44 (file 0x18E74): hospital heal; the 1431:000A
                   * helper is the only RNG source (transitive 1D6). */
        s16 level = (s16)(s8)st->state[BLD_STATE_326]; /* cbw D326 */
        if (level == 0) {
            bld_disp_hospital(st, 0);   /* 1431:000A(0) free */
            break;                     /* 0DB7 jumps to the 0181 epilogue:
                                        * no 1631:1FDF */
        }
        if (level < 0 || level >= (s16)BLD_HOSPITAL_PRICE_N)
            break;   /* DS:0x4F6E beyond the verified words: OPEN */
        {
            /* mov ax,[bx+4F6E]; cwd -> SIGNED word extended to 32 bits. */
            s32 price = (s32)(s16)s_hospital_price[level];
            if (st->credits < (u32)price) {
                /* 0D92: newline, comeback, delay, key wait, then the
                 * witnessed +25 credit quirk (add word / adc word carry). */
                bld_disp_print(st, BLD_PRINT_NEWLINE, 0u, s_newline,
                               sizeof s_newline - 1u);
                bld_disp_print(st, BLD_PRINT_TRAIN_COMEBACK, 0u,
                               s_train_comeback,
                               sizeof s_train_comeback - 1u);
                bld_disp_delay(st);        /* 1F3D:086A */
                bld_disp_keywait(st);      /* 1F3D:0259 */
                st->credits += 0x19u;      /* add D370,19 / adc D372,0 */
            } else {
                st->credits -= (u32)price;
                bld_disp_hospital(st, level); /* 1431:000A(level) */
            }
            bld_disp_ui(st, BLD_UI_1631_1FDF, 0u); /* shared 0961 tail */
        }
        break;
    }
    case 0x24u: { /* 1CD3:13B2: pilot name by unit slot bD331 = state[0x25].
                   * imul byte is signed: slot = (s16)((s8)byte * 0x11). */
        s16 slot = (s16)((s8)st->state[0x25] * 0x11);
        if (slot < 0 || (unsigned)slot >= sizeof st->units) {
            /* Original reads adjacent memory unchecked: OPEN. 0xFFFF
             * marks "no pilot id read". */
            bld_disp_print(st, BLD_PRINT_PILOT_NAME, 0xFFFFu, NULL, 0u);
        } else {
            bld_disp_pilot(st, (int)(s8)st->units[(unsigned)slot]);
        }
        break;
    }
    case 0x26u: /* 1CD3:13C6: pilot name by bD456 counter (cbw, signed). */
        bld_disp_pilot(st, (int)(s8)st->unit_id_counter);
        break;
    /* UI/mode request cases: the original far-calls a screen/menu routine.
     * The request is reported; the routine body (state writes, text, RNG)
     * is OPEN and delegated to the host. */
    case 0x12u: /* 1CD3:0CD8: 11B8:0002 */
        bld_disp_ui(st, BLD_UI_11B8_0002, 0u);
        break;
    case 0x13u: /* 1CD3:0CE8: 11B8:080A */
        bld_disp_ui(st, BLD_UI_11B8_080A, 0u);
        break;
    case 0x14u: /* 1CD3:0CF0: 11B8:0925 */
        bld_disp_ui(st, BLD_UI_11B8_0925, 0u);
        break;
    case 0x2Cu: /* 1CD3:0CE0: 11B8:1762 ammo purchase (party menu, ten
                 * weapon slots, 0CDE quantity, per-round price table).
                 * Real interactive (blocking_ui) path stages waits and
                 * returns 1; legacy path stays synchronous. */
        if (st->blocking_ui && st->resumable_active)
            return bld_disp_1762_blocking(st);
        bld_disp_1762(st);
        break;
    case 0x2Du: /* 1CD3:15DD (file 0x1970D): renderer/sound/wait
                 * transition. The persistent writes are [56CE]:4FBC = 0
                 * then = 1 around the chain; the chain itself (loads,
                 * palette, blits, 0800:28CC(2), delay, key wait,
                 * 207F:1FBE, 0800:4CAC(1), clear) is a delegated UI
                 * request (body OPEN). No RNG, no story/unit writes. */
        st->w4fbc = 0u;
        bld_disp_ui(st, BLD_UI_1CD3_2D, 0u);
        st->w4fbc = 1u;
        break;
    case 0x27u: /* 1CD3:13E6: 1467:0002(1) */
        bld_disp_1467_0002(st, 1u);
        break;
    case 0x28u: /* 1CD3:13EC: 11B8:152F (party save/clear, 0629(9), restore,
                 * optional STINGER fill), then D334 = 1 iff w014A == 0. */
        bld_disp_152f(st);
        bld_disp_ui(st, BLD_UI_11B8_152F, 0u);
        if (st->w014a == 0u)
            st->state[0x28u] = 1u;    /* D334 - D30C = 0x28 */
        break;
    case 0x2Au: /* 1CD3:1515: save 8 cursor positions, then ONE
                 * cursor_y increment (after the loop, not per record). */
        for (i = 0; i < BLD_POS_RECS; i++) {
            st->pos_save_x[i] = st->cursor_x;    /* [56C8]:4024 */
            st->pos_save_y[i] = st->cursor_y;    /* [56BC]:4056 */
            st->pos_rec[i].x = st->cursor_x;     /* D390 + i*0x1A */
            st->pos_rec[i].y = st->cursor_y;     /* D392 */
            st->pos_rec[i].b9 = (u8)i;           /* D399 */
            st->pos_rec[i].b8 = 0x77u;           /* D398 */
        }
        st->cursor_y++;
        break;
    case 0x2Bu: /* 1CD3:157E: restore entry 0 from the [56CA]/[56CC]
                 * tables (no cursor increment, no RNG). */
        st->pos_save_x[0] = st->pos_src_x;  /* [56C8]:4024 = [56CA]:4572 */
        st->pos_rec[0].x = st->pos_src_x;   /* D390 */
        st->pos_save_y[0] = st->pos_src_y;  /* [56BC]:4056 = [56CC]:45A4 */
        st->pos_rec[0].y = st->pos_src_y;   /* D392 */
        st->pos_rec[0].b9 = 0xFFu;          /* D399 */
        st->pos_rec[0].b8 = 0x70u;          /* D398 */
        st->pos_rec[0].w4 = st->pos_src_w4; /* D394 = [56CA]:4564 */
        st->pos_rec[0].w6 = st->pos_src_w6; /* D396 = [56CC]:4596 */
        break;
    case 0x0Eu: { /* 1CD3:0AF2 (table 1CD3:177C): count occupied unit
                   * slots 1..7 into bD31A (slot 0 not counted). */
        u8 n = 0;
        for (i = 1; i < BLD_ACTIVE_UNITS; i++) {
            if (st->units[(size_t)i * BLD_UNIT_STRIDE] != BLD_UNIT_EMPTY)
                n++;
        }
        st->state[BLD_STATE_31A] = n;
        break;
    }
    case 0x10u: /* 1CD3:0BE1: bD31B = C624[bD31A*0x11] & 1 (unit +0x10). */
        st->state[BLD_STATE_31B] =
            (u8)(bld_unit_byte(st, st->state[BLD_STATE_31A], 0x10u) & 0x01u);
        break;
    case 0x11u: { /* 1CD3:0CA4: count story slots 0..3 whose byte 0 is
                   * not the 0xFF empty sentinel into bD31C. */
        u8 n = 0;
        for (i = 0; i < BLD_ACTIVE_STORY; i++) {
            if (st->room.story[i][0] != 0xFFu)
                n++;
        }
        st->state[BLD_STATE_31C] = n;
        break;
    }
    case 0x16u: /* 1CD3:0C46: bD31B = C624[bD31A*0x11] & 2. */
        st->state[BLD_STATE_31B] =
            (u8)(bld_unit_byte(st, st->state[BLD_STATE_31A], 0x10u) & 0x02u);
        break;
    case 0x19u: /* 1CD3:0DC2: bD450 = 1. */
        st->training_complete = 1u;
        break;
    case 0x1Au: /* 1CD3:0DCF: bD451 = 1. */
        st->milestone = 1u;
        break;
    case 0x1Bu: /* 1CD3:0E54: party flags from story slot byte 0, then
                 * 1467:0002(0). */
        bld_disp_d55e(st);
        bld_disp_1467_0002(st, 0u);
        break;
    case 0x2Eu: /* 1CD3:0E2C: restore story slot byte 0 from D452, then
                 * the 0x1B tail (falls into it in the original). */
        for (i = 0; i < BLD_ACTIVE_STORY; i++)
            st->room.story[i][0] = st->room.stored[i];
        bld_disp_d55e(st);
        bld_disp_1467_0002(st, 0u);
        break;
    case 0x1Cu: /* 1CD3:0DDC: move story byte 0 into D452, clear the story
                 * slot, and set +0xC = 8 on all 8 unit slots. C664 is
                 * C614+0x50 = slot 4 +0xC, so the two stores together cover
                 * slots 0..3 (C620) and 4..7 (C664). */
        for (i = 0; i < BLD_ACTIVE_STORY; i++) {
            st->room.stored[i] = st->room.story[i][0];
            st->room.story[i][0] = 0xFFu;
            st->units[(size_t)i * BLD_UNIT_STRIDE + 0x0Cu] = 8u;
            st->units[(size_t)(i + 4u) * BLD_UNIT_STRIDE + 0x0Cu] = 8u;
        }
        break;
    case 0x1Du: { /* 1CD3:0E9B: count D452 bytes in SIGNED 'A'..'Z' into
                   * bD31C (byte reads + jl/jg, so >= 0x80 never counts). */
        u8 n = 0;
        for (i = 0; i < BLD_ACTIVE_STORY; i++) {
            s8 v = (s8)st->room.stored[i];
            if (v >= 0x41 && v <= 0x5A)
                n++;
        }
        st->state[BLD_STATE_31C] = n;
        break;
    }
    case 0x1Eu: /* 1CD3:0ED2 (file 0x19002): lcall 11B8:104E party
                 * generation. Prefix/generation implemented; the tail
                 * 183B:000A(0xFFFF) runs through a host or stays a
                 * BLD_UI_183B_000A request. */
        if (bld_disp_104e(st))
            return 1;
        break;
    case 0x1Fu: /* 1CD3:0EDA: bD32B = C621[bD31A*0x11] (unit +0x0D). */
        st->state[BLD_STATE_32B] =
            bld_unit_byte(st, st->state[BLD_STATE_31A], 0x0Du);
        break;
    case 0x20u: /* 1CD3:0EF3 (file 0x19023): personal armour repair. */
        bld_disp_armor(st, ctx);
        break;
    case 0x21u: /* 1CD3:1052 (file 0x19182): lcall 0FDC:1C9B; jmp 17C0.
                 * Room push (no args/UI/RNG). */
        bld_disp_room_push(st);
        break;
    case 0x22u: /* 1CD3:105A (file 0x1918A): lcall 0FDC:1A26; jmp 17C0.
                 * Room pop with the 1467:0B98 party menu (no args/RNG). */
        bld_disp_room_pop(st);
        break;
    case 0x23u: /* 1CD3:1062 (file 0x19192): arena/room combat setup
                 * (see bld_disp_arena; always synchronous). */
        (void)bld_disp_arena(st);
        break;
    case 0x29u: { /* 1CD3:140D (file 0x1953D): combat equip / HP clamp. */
        u8 raw31a = st->state[BLD_STATE_31A];   /* bD31A */
        if (raw31a != 0u) {                     /* cmp byte es:[D31A],0 */
            s16 n = (s16)(s8)raw31a;            /* mov al,..; cbw */
            s16 j;
            for (j = 0; n >= j; j++) {          /* cmp ax,[bp-18h]; jl */
                s16 arg = 0x0Du;                /* [bp-1Eh] = 0Dh */
                if (j != 0)                    /* cmp [bp-18h],0 */
                    arg = (s16)(arg -
                        (s16)(bld_rng_draw(st) & 1u)); /* 207F:0BC0 */
                bld_disp_equip(st, arg);        /* 0FDC:15E6 */
            }
        } else {
            /* 1454 branch B (no RNG): CLEAR, prompt, yesno defaults Yes. */
            emit_event(st, BLD_EV_CLEAR, 0xF5u, st->ip, 0u, 0u, NULL, 0u);
            bld_disp_print(st, BLD_PRINT_COMBAT_DROP_INTRO, 0u,
                           s_combat_drop_intro,
                           sizeof s_combat_drop_intro - 1u);
            bld_disp_weapon(st, st->units[0x0Bu]);   /* C61F */
            bld_disp_print(st, BLD_PRINT_COMBAT_LASER_Q, 0u,
                           s_combat_laser_q,
                           sizeof s_combat_laser_q - 1u);
            if (!st->yesno_cb || st->yesno_cb(st->cb_ctx) != 0)
                st->units[0x0Bu] = 0x0Du;       /* C61F = LaserRifle */
        }
        /* Heal loop 14AB..1501: every occupied slot, one raw draw, then
         * cap = (s16)((s8)C615 * ((draw & 1) + 6)) (single-operand imul)
         * and a DOWNWARD 8-bit-truncating clamp when hp > cap. */
        for (i = 0; i < BLD_ACTIVE_UNITS; i++) {
            u8 *rec = st->units + (size_t)i * BLD_UNIT_STRIDE;
            s16 cap;
            u8 raw;
            if (rec[0] == (u8)BLD_UNIT_EMPTY)   /* cmp byte [si+C614],0FFh */
                continue;
            raw = bld_rng_draw(st);             /* 207F:0BC0 */
            cap = (s16)(u16)((u16)(s16)(s8)rec[1] *
                            (u16)((raw & 1u) + 6u)); /* imul cx */
            if ((s16)(s8)rec[0x0Fu] > cap)      /* cmp ax,[bp-1Eh]; jle */
                rec[0x0Fu] = (u8)cap;           /* mov es:[bx+C623],cl */
        }
        break;
    }
    case 0x25u: /* 1CD3:139A: [56BA]:014A (w014A) = 0; C614[0] = 0xFF. */
        st->w014a = 0;
        st->units[0] = BLD_UNIT_EMPTY;
        break;
    case 0x2Fu: { /* 1CD3:174E: if (s8)C623[0] > 5: C623[0] -= 4. */
        s8 v = (s8)st->units[0x0Fu];
        if (v > 5)
            st->units[0x0Fu] = (u8)(v - 4);
        break;
    }
    default:
        /* Case 0 and > 0x2F return in the original; the remaining 1CD3
         * bodies are later slices (documented no-op, never pretended). */
        break;
    }
    return 0;
}

/* --- opt-in runtime link (BldLink, see bld.h) ---
 * The default NULL link keeps the legacy HARNESS behavior byte-identical
 * for the 26 pinned replays: E8 draws from the private BldState.rng and
 * F2/FB only flush/yield. With a link attached, the verified original
 * services run synchronously at the opcode. */

/* One 207F:0BC0 raw draw: shared linked source when installed, else the
 * private roller. The linked path does not touch BldState.rng (the shared
 * 3-byte state lives in the host). */
static u8 bld_rng_draw(BldState *st)
{
    if (st->link && st->link->rng_next) {
        st->link->rng_draws++;
        return st->link->rng_next(st->link->rng_ctx);
    }
    return combat_rng_next(st->rng);
}

/* 1F3D:0006(n): n display retraces via 207F:0B40 (one full vertical-retrace
 * cycle each). [32AC] selects the retrace entry phase (0 = wait through the
 * current retrace, 1 = wait for the next start); it is constant during the
 * synchronous loop, so frames are counted per phase and the host callback is
 * invoked once. The count is always accumulated; the host callback performs
 * the actual wait when installed (NULL = headless count-only no-op). */
static void bld_wait_frames(BldState *st, unsigned frames)
{
    if (!st->link)
        return;
    st->link->frames_waited += frames;
    if (st->link->wait_phase)
        st->link->frames_phase1 += frames;
    else
        st->link->frames_phase0 += frames;
    if (st->link->wait_frames)
        st->link->wait_frames(st->link->wait_ctx, frames);
}

/* One 1F3D:0259 key acquisition.
 * Interactive ([3938] == 0): int 16h read (207F:0B8A); the original blocks,
 * the callback returns < 0 instead so headless walks never hang. When the
 * demo recorder is armed ([458C] != 0, BldLink.demo_recorder) the key is
 * stored through key_record and 0x68 ('h') is rewritten to 0x48 ('H');
 * a stored 0x48 makes the original re-read immediately (delay marker).
 * Scripted buffer ([3938] != 0): read the staged byte; 0x48 is a delay
 * marker (0x1E retraces, then read the next byte, never returned); a real
 * pending key is discarded with [0152] = 1; one retrace is waited; 0x50
 * sets [0152] = 1. Returns the key or -1. */
static int bld_link_key(BldState *st)
{
    BldLink *lk = st->link;
    int key;
    if (!lk)
        return -1;
    if (lk->scripted) {
        do {
            key = lk->key_buffer_read ? lk->key_buffer_read(lk->key_ctx) : -1;
            if (key < 0) {
                lk->key_timeouts++;
                lk->last_key = -1;
                return -1;
            }
            lk->buffer_keys_read++;
            if (key == 0x48)
                bld_wait_frames(st, 0x1Eu);
        } while (key == 0x48);
        if (lk->key_ready && lk->key_ready(lk->key_ctx)) {
            if (lk->key_pending)
                lk->key_pending(lk->key_ctx);
            if (lk->key_read && lk->key_read(lk->key_ctx) >= 0)
                lk->keys_read++;
        }
        bld_wait_frames(st, 1u);
        if (key == 0x50 && lk->key_pending)
            lk->key_pending(lk->key_ctx);
        lk->last_key = key;
        return key;
    }
    for (;;) {
        key = lk->key_read ? lk->key_read(lk->key_ctx) : -1;
        if (key < 0) {
            lk->key_timeouts++;
            lk->last_key = -1;
            return -1;
        }
        lk->keys_read++;
        if (lk->demo_recorder) {
            u8 rec = (u8)key;
            if (rec == 0x68u) {          /* 'h' -> 'H' (NOT F10) */
                rec = 0x48u;
                lk->demo_h_remaps++;
            }
            if (lk->key_record)
                lk->key_record(lk->key_ctx, rec);
            lk->demo_keys_recorded++;
            key = (int)rec;
            if (rec == 0x48u)            /* delay marker: re-read at once */
                continue;
        }
        lk->last_key = key;
        return key;
    }
}

/* 0800:2A2B: after F2's 50 retraces, drain pending keys through the FB
 * reader unless the scripted key buffer is active ([3938] != 0 returns
 * immediately). The original loops while 1F3D:002F reports a key; the cap
 * only guards a host callback that never clears (int 16h cannot stay ready
 * forever). */
#define BLD_LINK_DRAIN_MAX 4096u
static void bld_link_drain(BldState *st)
{
    BldLink *lk = st->link;
    unsigned guard = 0;
    if (!lk || lk->scripted)
        return;
    while (lk->key_ready && lk->key_ready(lk->key_ctx)) {
        if (guard++ >= BLD_LINK_DRAIN_MAX) {
            lk->drain_overflows++;
            break;
        }
        if (bld_link_key(st) < 0)
            break;   /* claimed ready but produced nothing: no spin */
        lk->keys_drained++;
    }
}

/* Shared interpreter core. resumable=0 is the one-shot bld_run walk;
 * resumable=1 enables yields at flush boundaries and interactive sites.
 * The caller validates img/len and initializes/resets session fields. */
static BldStatus bld_exec(const u8 *img, size_t len, BldState *st,
                          int step_cap, int resumable)
{
    unsigned end;   /* max valid _ip (== len - base); jump targets > end
                     * are BLD_ERR_OOB. No implicit zero-filled slack:
                     * original 1D30's fixed 0x2328 decrypt window beyond
                     * the loaded payload is stale memory, not zero; a
                     * caller may pass a zero-padded image explicitly. */
    unsigned ip = st->ip;
    int steps = 0;
    end = (unsigned)(len - (size_t)BLD_BASE);

    for (;;) {
        u8 b;
        if (resumable && st->halt_pending) {
            st->halt_pending = 0;
            return BLD_HALT_FF;
        }
        if (step_cap > 0 && steps >= step_cap) {
            tr_err(st, "steps");
            return BLD_ERR_STEPS;
        }
        steps++;
        st->ip = ip;
        if (ip >= end) {
            if (!tr_s(st, "HALT END\n"))
                return BLD_ERR_OVERFLOW;
            return BLD_HALT_END;
        }
        b = img[(size_t)BLD_BASE + (size_t)ip];

        /* Cipher text (< 0x80): accumulate, never traced per byte. */
        if (b < 0x80u) {
            char c;
            if (bld_decode_char(b, &c) && !seg_put(st, c))
                return BLD_ERR_OVERFLOW;
            ip++;
            continue;
        }
        /* Narrative mode switches (higher-layer no-ops in the original). */
        if (b == 0x9Eu || b == 0x9Cu || b == 0x9Bu || b == 0x9Fu || b == 0xA5u) {
            u8 m = (u8)BLD_MODE_THIRD;
            if (b == 0x9Cu)
                m = (u8)BLD_MODE_SPEECH;
            else if (b == 0x9Bu)
                m = (u8)BLD_MODE_THOUGHT;
            else if (b == 0x9Fu)
                m = (u8)BLD_MODE_DIRECTED;
            else if (b == 0xA5u)
                m = (u8)BLD_MODE_CONT;
            if (m != st->mode) {
                st->mode = m;
                if (!tr_s(st, "MODE ") || !tr_s(st, S_MODES[m]) ||
                    !tr_c(st, '\n'))
                    return BLD_ERR_OVERFLOW;
            }
            ip++;
            continue;
        }
        /* Structural markers / mapped uppercase cipher bytes (< 0xE4). */
        if (b < 0xE4u) {
            char c;
            if (bld_decode_char(b, &c) && !seg_put(st, c))
                return BLD_ERR_OVERFLOW;
            ip++;
            continue;
        }

        /* Opcode range 0xE4-0xFF. */
        switch (b) {
        case 0xE4u: { /* PLAY_SOUND: operand byte -> 0800:19BF (NOT a text
                       * char; legacy harness trace/seg still treats it as
                       * "ch=" to preserve pinned replay streams). */
            u8 ob;
            char c;
            if (!have(len, ip, 2u)) {
                tr_err(st, "e4-trunc");
                return BLD_ERR_TRUNC;
            }
            ob = rd8(img, ip + 1u);
            emit_event(st, BLD_EV_SOUND, b, ip, (u16)ob, 0, NULL, 0);
            /* 0FDC:0599 pushes the signed operand and calls 0800:19BF
             * synchronously. The event bridge owns the cue when a sink is
             * installed (loop.c calls audio_play_cue for BLD_EV_SOUND);
             * without a sink (legacy one-shot/scripted runs) the
             * interpreter calls the same sequencer directly so E4 is never
             * silently dropped. 0800:19BF consumes no RNG. */
            if (!st->event_sink)
                (void)audio_play_cue((int)ob);
            if (!tr_op(st, ip, b) || !tr_s(st, " ch=") ||
                !tr_u8h(st, ob) || !tr_c(st, '\n'))
                return BLD_ERR_OVERFLOW;
            if (bld_decode_char(ob, &c)) {
                if (!seg_put(st, c))
                    return BLD_ERR_OVERFLOW;
            } else if (!seg_put(st, '?')) {
                return BLD_ERR_OVERFLOW;
            }
            ip += 2u;
            break;
        }
        case 0xE5u: { /* ADD_CREDITS: signed word added to tD370. */
            s16 v;
            s32 acc;
            if (!have(len, ip, 3u)) {
                tr_err(st, "e5-trunc");
                return BLD_ERR_TRUNC;
            }
            v = (s16)rd16(img, ip + 1u);
            acc = (s32)st->credits + (s32)v;
            st->credits = acc < 0 ? 0u : (u32)acc;
            if (!tr_op(st, ip, b) || !tr_s(st, " val=") ||
                !tr_sdec(st, (s32)v) || !tr_s(st, " credits=") ||
                !tr_udec(st, st->credits) || !tr_c(st, '\n'))
                return BLD_ERR_OVERFLOW;
            ip += 3u;
            break;
        }
        case 0xE6u: { /* SET_CURSOR_XY: two signed words to tA44B/tA44D. */
            s16 x, y;
            if (!have(len, ip, 5u)) {
                tr_err(st, "e6-trunc");
                return BLD_ERR_TRUNC;
            }
            x = (s16)rd16(img, ip + 1u);
            y = (s16)rd16(img, ip + 3u);
            st->cursor_x = (u16)x;
            st->cursor_y = (u16)y;
            if (!tr_op(st, ip, b) || !tr_s(st, " x=") ||
                !tr_sdec(st, (s32)x) || !tr_s(st, " y=") ||
                !tr_sdec(st, (s32)y) || !tr_c(st, '\n'))
                return BLD_ERR_OVERFLOW;
            ip += 5u;
            break;
        }
        case 0xE7u: { /* CMP_CURSOR_X: jump iff cursor_x == value word. */
            u16 v, tgt;
            int taken;
            if (!have(len, ip, 5u)) {
                tr_err(st, "e7-trunc");
                return BLD_ERR_TRUNC;
            }
            v = rd16(img, ip + 1u);
            tgt = rd16(img, ip + 3u);
            taken = (st->cursor_x == v);
            if (!tr_op(st, ip, b) || !tr_s(st, " val=") ||
                !tr_u16h(st, v) || !tr_s(st, " cur=") ||
                !tr_u16h(st, st->cursor_x) || !tr_s(st, " ->") ||
                !tr_u16h(st, tgt) || !tr_s(st, taken ? " taken=1\n" : " taken=0\n"))
                return BLD_ERR_OVERFLOW;
            if (taken) {
                if ((unsigned)tgt > end) {
                    tr_err(st, "e7-oob");
                    return BLD_ERR_OOB;
                }
                ip = (unsigned)tgt;
            } else {
                ip += 5u;
            }
            break;
        }
        case 0xE8u: { /* RNG_CHECK: one 19FC draw; jump iff (draw&mask)!=0.
                       * Original 0FDC:04E2 calls 207F:0BC0 exactly once
                       * (shared state), then tests the mask byte. */
            u8 mask, draw;
            u16 tgt;
            int taken;
            if (!have(len, ip, 4u)) {
                tr_err(st, "e8-trunc");
                return BLD_ERR_TRUNC;
            }
            mask = rd8(img, ip + 1u);
            tgt = rd16(img, ip + 2u);
            draw = bld_rng_draw(st);
            taken = ((draw & mask) != 0u);
            if (!tr_op(st, ip, b) || !tr_s(st, " mask=") ||
                !tr_u8h(st, mask) || !tr_s(st, " draw=") ||
                !tr_u8h(st, draw) || !tr_s(st, " ->") ||
                !tr_u16h(st, tgt) || !tr_s(st, taken ? " taken=1\n" : " taken=0\n"))
                return BLD_ERR_OVERFLOW;
            if (taken) {
                if ((unsigned)tgt > end) {
                    tr_err(st, "e8-oob");
                    return BLD_ERR_OOB;
                }
                ip = (unsigned)tgt;
            } else {
                ip += 4u;
            }
            break;
        }
        case 0xE9u: { /* CALL_ROOM_HANDLER: 0FDC:04CC reads the index and
                       * calls 11B8:0D58(idx). The body is a UI/keyboard
                       * hireling generator owned by the host; the hook
                       * runs it when installed. */
            u8 idx;
            if (!have(len, ip, 2u)) {
                tr_err(st, "e9-trunc");
                return BLD_ERR_TRUNC;
            }
            idx = rd8(img, ip + 1u);
            if (!tr_op(st, ip, b) || !tr_s(st, " idx=") ||
                !tr_u8h(st, idx) || !tr_c(st, '\n') ||
                !tr_s(st, "HOOK E9 idx=") || !tr_u8h(st, idx) ||
                !tr_c(st, '\n'))
                return BLD_ERR_OVERFLOW;
            if (st->room_handler_cb)
                (void)st->room_handler_cb(st->room_handler_ctx, idx, st);
            ip += 2u;
            break;
        }
        case 0xEAu: { /* COND_STATE_ACTION: 0FDC:0494 reads cond, then the
                       * action, and calls 0800:48B7(cond, action) only when
                       * [5462]:3938 is zero. */
            u8 cond, act;
            if (!have(len, ip, 3u)) {
                tr_err(st, "ea-trunc");
                return BLD_ERR_TRUNC;
            }
            cond = rd8(img, ip + 1u);
            act = rd8(img, ip + 2u);
            if (!tr_op(st, ip, b) || !tr_s(st, " cond=") ||
                !tr_u8h(st, cond) || !tr_s(st, " act=") ||
                !tr_u8h(st, act) || !tr_c(st, '\n') ||
                !tr_s(st, "HOOK EA cond=") || !tr_u8h(st, cond) ||
                !tr_s(st, " act=") || !tr_u8h(st, act) ||
                !tr_c(st, '\n'))
                return BLD_ERR_OVERFLOW;
            if (st->cond_block == 0u && st->cond_action_cb)
                (void)st->cond_action_cb(st->cond_action_ctx, cond, act, st);
            ip += 3u;
            break;
        }
        case 0xEBu:
        case 0xECu: { /* CHECK_FLAG_EB/EC: jump iff milestone/training. */
            u16 tgt;
            int flag, taken;
            if (!have(len, ip, 3u)) {
                tr_err(st, "ebc-trunc");
                return BLD_ERR_TRUNC;
            }
            tgt = rd16(img, ip + 1u);
            flag = (b == 0xEBu) ? (st->milestone != 0u)
                                : (st->training_complete != 0u);
            taken = flag;
            if (!tr_op(st, ip, b) || !tr_s(st, " flag=") ||
                !tr_udec(st, (u32)(flag ? 1 : 0)) || !tr_s(st, " ->") ||
                !tr_u16h(st, tgt) || !tr_s(st, taken ? " taken=1\n" : " taken=0\n"))
                return BLD_ERR_OVERFLOW;
            if (taken) {
                if ((unsigned)tgt > end) {
                    tr_err(st, "ebc-oob");
                    return BLD_ERR_OOB;
                }
                ip = (unsigned)tgt;
            } else {
                ip += 3u;
            }
            break;
        }
        case 0xEDu: { /* UNIT_CHECK_LOOP: idx+thresh+target; match -> jump.
                       * Original 0FDC:041A..0473, loop core at file
                       * 0xb601..0xb63a (sentinel cmp at 0xb609, signed
                       * C618 compare 0xb61a): 8 slots stride 0x11; skip
                       * slot byte0 == 0xFF; signed compare
                       * C618[slot*0x11+idx] (record byte +4+idx) via
                       * mov al,..; cbw; cmp ax,[bp-4h]; jl; matched slot
                       * continues the scan and any match jumps to the LE
                       * target. No-match consumes all 5 bytes (target is
                       * not validated). */
            u8 idx, thresh;
            u16 tgt;
            int match;
            if (!have(len, ip, 5u)) {
                tr_err(st, "ed-trunc");
                return BLD_ERR_TRUNC;
            }
            idx = rd8(img, ip + 1u);
            thresh = rd8(img, ip + 2u);
            tgt = rd16(img, ip + 3u);
            match = bld_unit_match(st, idx, thresh);
            if (!tr_op(st, ip, b) || !tr_s(st, " idx=") ||
                !tr_u8h(st, idx) || !tr_s(st, " thresh=") ||
                !tr_u8h(st, thresh) || !tr_s(st, " ->") ||
                !tr_u16h(st, tgt) || !tr_s(st, match ? " taken=1\n" : " taken=0\n"))
                return BLD_ERR_OVERFLOW;
            if (match) {
                if ((unsigned)tgt > end) {
                    tr_err(st, "ed-oob");
                    return BLD_ERR_OOB;
                }
                ip = (unsigned)tgt;
            } else {
                ip += 5u;
            }
            break;
        }
        case 0xEEu: { /* SPEND_CREDITS: deduct; insufficient zeroes both. */
            s16 v;
            s32 acc;
            if (!have(len, ip, 3u)) {
                tr_err(st, "ee-trunc");
                return BLD_ERR_TRUNC;
            }
            v = (s16)rd16(img, ip + 1u);
            acc = (s32)st->credits - (s32)v;
            st->credits = acc < 0 ? 0u : (u32)acc;
            if (!tr_op(st, ip, b) || !tr_s(st, " val=") ||
                !tr_sdec(st, (s32)v) || !tr_s(st, " credits=") ||
                !tr_udec(st, st->credits) || !tr_c(st, '\n'))
                return BLD_ERR_OVERFLOW;
            ip += 3u;
            break;
        }
        case 0xEFu: { /* CHECK_CREDITS: value+target; jump iff affordable. */
            s16 v;
            u16 tgt;
            int taken;
            if (!have(len, ip, 5u)) {
                tr_err(st, "ef-trunc");
                return BLD_ERR_TRUNC;
            }
            v = (s16)rd16(img, ip + 1u);
            tgt = rd16(img, ip + 3u);
            taken = ((s32)st->credits >= (s32)v);
            if (!tr_op(st, ip, b) || !tr_s(st, " val=") ||
                !tr_sdec(st, (s32)v) || !tr_s(st, " credits=") ||
                !tr_udec(st, st->credits) || !tr_s(st, " ->") ||
                !tr_u16h(st, tgt) || !tr_s(st, taken ? " taken=1\n" : " taken=0\n"))
                return BLD_ERR_OVERFLOW;
            if (taken) {
                if ((unsigned)tgt > end) {
                    tr_err(st, "ef-oob");
                    return BLD_ERR_OOB;
                }
                ip = (unsigned)tgt;
            } else {
                ip += 5u;
            }
            break;
        }
        case 0xF0u: { /* SET_TEXT_CURSOR: two cbw bytes -> 2A0F:3748 (X) /
                       * 374E (Y), NOT margins. Legacy harness stores raw
                       * bytes in margin_l/margin_r and traces l=/r=. */
            u8 l, r;
            if (!have(len, ip, 3u)) {
                tr_err(st, "f0-trunc");
                return BLD_ERR_TRUNC;
            }
            l = rd8(img, ip + 1u);
            r = rd8(img, ip + 2u);
            st->margin_l = l;
            st->margin_r = r;
            emit_event(st, BLD_EV_CURSOR, b, ip, ev_s8(l), ev_s8(r),
                       NULL, 0);
            if (!tr_op(st, ip, b) || !tr_s(st, " l=") ||
                !tr_u8h(st, l) || !tr_s(st, " r=") ||
                !tr_u8h(st, r) || !tr_c(st, '\n'))
                return BLD_ERR_OVERFLOW;
            ip += 3u;
            break;
        }
        case 0xF1u: { /* ADD_TO_STATE: state[idx] += val (u8 wrap). */
            u8 idx, v;
            if (!have(len, ip, 3u)) {
                tr_err(st, "f1-trunc");
                return BLD_ERR_TRUNC;
            }
            idx = rd8(img, ip + 1u);
            v = rd8(img, ip + 2u);
            st->state[idx] = (u8)(st->state[idx] + v);
            if (!tr_op(st, ip, b) || !tr_s(st, " idx=") ||
                !tr_u8h(st, idx) || !tr_s(st, " val=") ||
                !tr_u8h(st, v) || !tr_s(st, " now=") ||
                !tr_u8h(st, st->state[idx]) || !tr_c(st, '\n'))
                return BLD_ERR_OVERFLOW;
            ip += 3u;
            break;
        }
        case 0xF2u: { /* WAIT_DELAY: original 1F3D:086A delay 0006(0x32) +
                       * 0800:2A2B wait loop (no text render/flush). Legacy
                       * harness flushes its accumulated segment and yields. */
            size_t old_text;
            emit_event(st, BLD_EV_WAIT, b, ip, 0, 0, NULL, 0);
            if (!tr_op(st, ip, b) || !tr_c(st, '\n'))
                return BLD_ERR_OVERFLOW;
            old_text = st->text_len;
            if (!flush_seg(st))
                return BLD_ERR_OVERFLOW;
            ip += 1u;
            if (st->link) {
                /* Verified 1F3D:086A: 1F3D:0006(0x32) = 50 display
                 * retraces, then 0800:2A2B drains pending keys. */
                bld_wait_frames(st, 50u);
                bld_link_drain(st);
            }
            if (resumable) {
                st->ip = ip;
                st->yield_op = b;
                st->yield_text_off = old_text;
                st->yield_text_len = st->text_len - old_text;
                return BLD_YIELD_TEXT;
            }
            break;
        }
        case 0xF3u: { /* SHOP_INTERACTION: WORD at base+ip+2+(s8)state*2.
                       * Original 0FDC:0311 at file 0xb4d1: after reading
                       * the index byte bp-0Ah is op+2; state[idx] is
                       * cbw/shled left 1 (0xb4e9..0xb4ee) and added to
                       * bp-0Ah (0xb4ef..0xb4f4) before the WORD read. */
            u8 idx;
            s32 t;
            u16 tgt;
            if (!have(len, ip, 2u)) {
                tr_err(st, "f3-trunc");
                return BLD_ERR_TRUNC;
            }
            idx = rd8(img, ip + 1u);
            t = (s32)(ip + 2u) + (s32)(s8)st->state[idx] * 2;
            if (!tr_op(st, ip, b) || !tr_s(st, " idx=") ||
                !tr_u8h(st, idx) || !tr_s(st, " sval=") ||
                !tr_sdec(st, (s32)(s8)st->state[idx]))
                return BLD_ERR_OVERFLOW;
            if (t < 0 || (unsigned)t + 2u > end) {
                tr_err(st, "f3-tab");
                return BLD_ERR_TRUNC;
            }
            tgt = rd16(img, (unsigned)t);
            if (!tr_s(st, " ->") || !tr_u16h(st, tgt) || !tr_c(st, '\n'))
                return BLD_ERR_OVERFLOW;
            if ((unsigned)tgt > end) {
                tr_err(st, "f3-oob");
                return BLD_ERR_OOB;
            }
            ip = (unsigned)tgt;
            break;
        }
        case 0xF4u: { /* SET_STATE_VALUE: state[idx] = val. */
            u8 idx, v;
            if (!have(len, ip, 3u)) {
                tr_err(st, "f4-trunc");
                return BLD_ERR_TRUNC;
            }
            idx = rd8(img, ip + 1u);
            v = rd8(img, ip + 2u);
            st->state[idx] = v;
            if (!tr_op(st, ip, b) || !tr_s(st, " idx=") ||
                !tr_u8h(st, idx) || !tr_s(st, " val=") ||
                !tr_u8h(st, v) || !tr_c(st, '\n'))
                return BLD_ERR_OVERFLOW;
            ip += 3u;
            break;
        }
        case 0xF5u: { /* DISPATCH: synchronous 1CD3:0004(case) call in the
                       * original (0FDC:02D3: read case, ip past operand,
                       * cbw, call far, no text flush). With dispatch_cb
                       * installed the callback runs after the operand and a
                       * nonzero ("wait") return yields BLD_YIELD_DISPATCH in
                       * resumable walks (ip is already past F5). The
                       * default NULL path keeps the legacy HARNESS
                       * flush/yield so the 26 replay pins are unchanged. */
            u8 c;
            if (!have(len, ip, 2u)) {
                tr_err(st, "f5-trunc");
                return BLD_ERR_TRUNC;
            }
            c = rd8(img, ip + 1u);
            emit_event(st, BLD_EV_DISPATCH, b, ip, (u16)c, 0, NULL, 0);
            if (st->dispatch_cb) {
                int wait = st->dispatch_cb(st->dispatch_ctx, c, st) != 0;
                if (!tr_f5(st, ip, c))
                    return BLD_ERR_OVERFLOW;
                ip += 2u;
                if (wait && resumable) {
                    st->ip = ip;
                    st->yield_op = b;
                    st->yield_dispatch_case = c;
                    st->yield_text_off = st->text_len;
                    st->yield_text_len = 0;
                    return BLD_YIELD_DISPATCH;
                }
                break;
            }
            {
                size_t old_text = st->text_len;
                if (!flush_seg(st) || !tr_f5(st, ip, c))
                    return BLD_ERR_OVERFLOW;
                ip += 2u;
                if (resumable) {
                    st->ip = ip;
                    st->yield_op = b;
                    st->yield_text_off = old_text;
                    st->yield_text_len = st->text_len - old_text;
                    return BLD_YIELD_TEXT;
                }
            }
            break;
        }
        case 0xF6u: { /* CHECK_CONDITION: Yes/No prompt; jump on Yes. */
            u16 tgt;
            int ans, taken;
            if (resumable && st->input_pending) {
                st->input_pending = 0;   /* loop_seen already recorded */
            } else {
                if (loop_seen(ip, st)) {
                    if (!tr_s(st, "HALT LOOP at=") ||
                        !tr_u16h(st, (u16)ip) || !tr_s(st, " op=F6\n"))
                        return BLD_ERR_OVERFLOW;
                    return BLD_HALT_LOOP;
                }
                if (resumable) {
                    if (!have(len, ip, 3u)) {
                        tr_err(st, "f6-trunc");
                        return BLD_ERR_TRUNC;
                    }
                    st->ip = ip;
                    st->input_pending = 1;
                    st->yield_op = b;
                    st->yield_input_arg = 1u; /* F6 calls 0800:1A13(1) */
                    st->yield_text_off = st->text_len;
                    st->yield_text_len = 0;
                    return BLD_YIELD_INPUT;
                }
            }
            if (!have(len, ip, 3u)) {
                tr_err(st, "f6-trunc");
                return BLD_ERR_TRUNC;
            }
            tgt = rd16(img, ip + 1u);
            ans = st->yesno_cb ? st->yesno_cb(st->cb_ctx) : 1;
            taken = (ans != 0);
            if (!tr_op(st, ip, b) || !tr_s(st, " answer=") ||
                !tr_udec(st, (u32)(taken ? 1 : 0)) || !tr_s(st, " ->") ||
                !tr_u16h(st, tgt) || !tr_s(st, taken ? " taken=1\n" : " taken=0\n"))
                return BLD_ERR_OVERFLOW;
            if (taken) {
                if ((unsigned)tgt > end) {
                    tr_err(st, "f6-oob");
                    return BLD_ERR_OOB;
                }
                ip = (unsigned)tgt;
            } else {
                ip += 3u;
            }
            break;
        }
        case 0xF7u: { /* STATE_COND_CHECK: jump iff state[idx] != 0. */
            u8 idx;
            u16 tgt;
            int taken;
            if (!have(len, ip, 4u)) {
                tr_err(st, "f7-trunc");
                return BLD_ERR_TRUNC;
            }
            idx = rd8(img, ip + 1u);
            tgt = rd16(img, ip + 2u);
            taken = (st->state[idx] != 0u);
            if (!tr_op(st, ip, b) || !tr_s(st, " idx=") ||
                !tr_u8h(st, idx) || !tr_s(st, " is=") ||
                !tr_u8h(st, st->state[idx]) || !tr_s(st, " ->") ||
                !tr_u16h(st, tgt) || !tr_s(st, taken ? " taken=1\n" : " taken=0\n"))
                return BLD_ERR_OVERFLOW;
            if (taken) {
                if ((unsigned)tgt > end) {
                    tr_err(st, "f7-oob");
                    return BLD_ERR_OOB;
                }
                ip = (unsigned)tgt;
            } else {
                ip += 4u;
            }
            break;
        }
        case 0xF8u: { /* JUMP_FORWARD: absolute _ip. */
            u16 tgt;
            if (!have(len, ip, 3u)) {
                tr_err(st, "f8-trunc");
                return BLD_ERR_TRUNC;
            }
            tgt = rd16(img, ip + 1u);
            if (!tr_op(st, ip, b) || !tr_s(st, " ->") ||
                !tr_u16h(st, tgt) || !tr_c(st, '\n'))
                return BLD_ERR_OVERFLOW;
            if ((unsigned)tgt > end) {
                tr_err(st, "f8-oob");
                return BLD_ERR_OOB;
            }
            ip = (unsigned)tgt;
            break;
        }
        case 0xF9u: { /* JUMP_INDEXED: WORD at base+ip+2+index*2.
                       * Original 0FDC:0268..028C at file 0xb428..0xb457:
                       * call fn1E56_0B5E(menu) (0xb436), shl ax,1, add
                       * ax,ip_after_operand, read WORD via 05F7 (0xb44f).
                       * No table length scan, no maxEntries clamp, no
                       * bounds check in original; harness keeps explicit
                       * image bounds only (entry must fit inside
                       * [ip+2, end), target <= end). */
            u8 menu;
            int idx;
            size_t avail, off;
            u16 tgt;
            if (resumable && st->input_pending) {
                st->input_pending = 0;   /* loop_seen already recorded */
            } else {
                if (loop_seen(ip, st)) {
                    if (!tr_s(st, "HALT LOOP at=") ||
                        !tr_u16h(st, (u16)ip) || !tr_s(st, " op=F9\n"))
                        return BLD_ERR_OVERFLOW;
                    return BLD_HALT_LOOP;
                }
                if (resumable) {
                    if (!have(len, ip, 2u)) {
                        tr_err(st, "f9-trunc");
                        return BLD_ERR_TRUNC;
                    }
                    st->ip = ip;
                    st->input_pending = 1;
                    st->yield_op = b;
                    st->yield_input_arg = (u16)rd8(img, ip + 1u);
                    st->yield_text_off = st->text_len;
                    st->yield_text_len = 0;
                    return BLD_YIELD_INPUT;
                }
            }
            if (!have(len, ip, 2u)) {
                tr_err(st, "f9-trunc");
                return BLD_ERR_TRUNC;
            }
            menu = rd8(img, ip + 1u);
            idx = st->menu_cb ? st->menu_cb(st->cb_ctx, menu) : 0;
            if (idx < 0)
                idx = 0;
            if (!tr_op(st, ip, b) || !tr_s(st, " menu=") ||
                !tr_u8h(st, menu) || !tr_s(st, " idx=") ||
                !tr_udec(st, (u32)idx))
                return BLD_ERR_OVERFLOW;
            /* avail = bytes from ip+2 to end; need idx*2 + 2 <= avail,
             * computed without overflowing idx*2. */
            avail = (size_t)end - ((size_t)ip + 2u);
            if (avail < 2u || (size_t)idx > (avail - 2u) / 2u) {
                tr_err(st, "f9-tab");
                return BLD_ERR_TRUNC;
            }
            off = (size_t)ip + 2u + (size_t)idx * 2u;
            tgt = rd16(img, (unsigned)off);
            if (!tr_s(st, " ->") || !tr_u16h(st, tgt) || !tr_c(st, '\n'))
                return BLD_ERR_OVERFLOW;
            if ((unsigned)tgt > end) {
                tr_err(st, "f9-oob");
                return BLD_ERR_OOB;
            }
            ip = (unsigned)tgt;
            break;
        }
        case 0xFAu: { /* WINDOW_FRAME: 1E56:0004(id) 9-patch frame (NOT a
                       * sprite; legacy harness trace keeps "sprite=" for
                       * pinned replay streams). */
            u8 id;
            if (!have(len, ip, 2u)) {
                tr_err(st, "fa-trunc");
                return BLD_ERR_TRUNC;
            }
            id = rd8(img, ip + 1u);
            emit_event(st, BLD_EV_FRAME, b, ip, ev_s8(id), 0, NULL, 0);
            if (!tr_op(st, ip, b) || !tr_s(st, " sprite=") ||
                !tr_u8h(st, id) || !tr_c(st, '\n') ||
                !tr_s(st, "HOOK FA sprite=") || !tr_u8h(st, id) ||
                !tr_c(st, '\n'))
                return BLD_ERR_OVERFLOW;
            ip += 2u;
            break;
        }
        case 0xFBu: { /* WAIT_KEY: original 1F3D:0259 scancode read (no text
                       * flush). Legacy harness flushes/yields and continues
                       * with no wait headless. */
            size_t old_text;
            emit_event(st, BLD_EV_WAIT, b, ip, 0, 0, NULL, 0);
            if (!tr_op(st, ip, b) || !tr_c(st, '\n'))
                return BLD_ERR_OVERFLOW;
            old_text = st->text_len;
            if (!flush_seg(st))
                return BLD_ERR_OVERFLOW;
            ip += 1u;
            if (st->link)
                (void)bld_link_key(st);
            if (resumable) {
                st->ip = ip;
                st->yield_op = b;
                st->yield_text_off = old_text;
                st->yield_text_len = st->text_len - old_text;
                return BLD_YIELD_TEXT;
            }
            break;
        }
        case 0xFCu: { /* INLINE_TEXT_RENDER (verified original): only FC
                       * renders text, from NUL-terminated bytes at base+ip+1
                       * via 1E56:03F5 then advances ip by strlen+1. The
                       * legacy harness flush/yield below is NOT the original
                       * model; it is preserved for pinned replay streams. */
            size_t old_text;
            const u8 *str = img + (size_t)BLD_BASE + (size_t)ip + 1u;
            size_t p = (size_t)ip + 1u;
            size_t slen;
            while ((unsigned)p < end && img[(size_t)BLD_BASE + p] != 0)
                p++;
            slen = p - ((size_t)ip + 1u);
            emit_event(st, BLD_EV_TEXT, b, ip, 0, 0, str, slen);
            if (!tr_op(st, ip, b) || !tr_c(st, '\n'))
                return BLD_ERR_OVERFLOW;
            old_text = st->text_len;
            if (!flush_seg(st))
                return BLD_ERR_OVERFLOW;
            ip += 1u;
            if (resumable) {
                st->ip = ip;
                st->yield_op = b;
                st->yield_text_off = old_text;
                st->yield_text_len = st->text_len - old_text;
                return BLD_YIELD_TEXT;
            }
            break;
        }
        case 0xFDu: { /* CLEAR_WINDOW: 1E56:0388 fill current window with bg
                       * + reset cursor (legacy harness only traces no-op). */
            emit_event(st, BLD_EV_CLEAR, b, ip, 0, 0, NULL, 0);
            if (!tr_op(st, ip, b) || !tr_c(st, '\n'))
                return BLD_ERR_OVERFLOW;
            ip += 1u;
            break;
        }
        case 0xFEu: { /* SELECT_WINDOW: 1E56:0281(id) with [4FA2] save-back
                       * of the outgoing descriptor (legacy harness trace
                       * keeps "font=" for pinned replay streams). */
            u8 id;
            if (!have(len, ip, 2u)) {
                tr_err(st, "fe-trunc");
                return BLD_ERR_TRUNC;
            }
            id = rd8(img, ip + 1u);
            emit_event(st, BLD_EV_WINDOW, b, ip, ev_s8(id), 0, NULL, 0);
            if (!tr_op(st, ip, b) || !tr_s(st, " font=") ||
                !tr_u8h(st, id) || !tr_c(st, '\n'))
                return BLD_ERR_OVERFLOW;
            ip += 2u;
            break;
        }
        case 0xFFu: { /* EXIT_FLAG: sets the interpreter exit flag; outer
                       * 0FDC:0008 calls 1CD3:0004(0x0E). Legacy harness
                       * flushes its segment and halts. */
            size_t old_text;
            emit_event(st, BLD_EV_HALT, b, ip, 0, 0, NULL, 0);
            if (!tr_op(st, ip, b) || !tr_c(st, '\n'))
                return BLD_ERR_OVERFLOW;
            old_text = st->text_len;
            if (!flush_seg(st))
                return BLD_ERR_OVERFLOW;
            if (!tr_s(st, "HALT FF\n"))
                return BLD_ERR_OVERFLOW;
            ip += 1u;
            st->ip = ip;
            if (resumable) {
                st->halt_pending = 1;
                st->yield_op = b;
                st->yield_text_off = old_text;
                st->yield_text_len = st->text_len - old_text;
                return BLD_YIELD_TEXT;
            }
            return BLD_HALT_FF;
        }
        default:
            tr_err(st, "badop");
            return BLD_ERR_TRUNC;
        }
    }
}

static BldStatus res_finish(BldState *st, BldStatus s)
{
    if (s != BLD_YIELD_TEXT && s != BLD_YIELD_INPUT &&
        s != BLD_YIELD_DISPATCH)
        st->resumable_active = 0;
    return s;
}

BldStatus bld_run(const u8 *img, size_t len, BldState *st, int step_cap)
{
    if (!img || !st)
        return BLD_ERR_NULL;
    if (len <= (size_t)BLD_BASE) {
        tr_err(st, "empty");
        return BLD_ERR_TRUNC;
    }
    st->ip = 0;
    st->seg_len = 0;
    st->mode = (u8)BLD_MODE_THIRD;
    st->input_pending = 0;
    st->halt_pending = 0;
    st->resumable_active = 0;
    st->yield_op = 0;
    st->yield_input_arg = 0;
    st->yield_text_off = st->text_len;
    st->yield_text_len = 0;
    loop_reset();
    return bld_exec(img, len, st, step_cap, 0);
}

BldStatus bld_run_yield(const u8 *img, size_t len, BldState *st,
                        int step_cap)
{
    if (!img || !st)
        return BLD_ERR_NULL;
    if (len <= (size_t)BLD_BASE) {
        tr_err(st, "empty");
        return BLD_ERR_TRUNC;
    }
    st->ip = 0;
    st->seg_len = 0;
    st->mode = (u8)BLD_MODE_THIRD;
    st->input_pending = 0;
    st->halt_pending = 0;
    st->resumable_active = 1;
    st->yield_op = 0;
    st->yield_input_arg = 0;
    st->yield_text_off = st->text_len;
    st->yield_text_len = 0;
    loop_reset();
    return res_finish(st, bld_exec(img, len, st, step_cap, 1));
}

BldStatus bld_resume(const u8 *img, size_t len, BldState *st, int step_cap)
{
    if (!img || !st)
        return BLD_ERR_NULL;
    if (!st->resumable_active)
        return BLD_ERR_NULL;
    if (len <= (size_t)BLD_BASE) {
        tr_err(st, "empty");
        st->resumable_active = 0;
        return BLD_ERR_TRUNC;
    }
    return res_finish(st, bld_exec(img, len, st, step_cap, 1));
}
