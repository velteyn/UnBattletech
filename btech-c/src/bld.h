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
 * 0x16/0x19/0x1A/0x1C/0x1D/0x1F/0x25/0x2F); text/shop/room case bodies are
 * later slices. The opt-in BldLink supplies the verified runtime services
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

/* Unit-slot table (aC614 / aC618): 8 records stride 0x11 bytes. Record
 * byte 0 == 0xFF marks an empty slot; ED compares record byte +4+idx
 * (C618 + slot*0x11 + idx) against the threshold with a SIGNED byte
 * compare (original 0FDC:041A..0473 bytes: mov al,[bx+si+0C618h]; cbw;
 * cmp ax,[bp-4h]; jl). */
#define BLD_UNIT_SLOTS 8u
#define BLD_UNIT_STRIDE 0x11u
#define BLD_UNIT_EMPTY 0xFFu

/* Story/room arrays (aC724 / aD452, same 2A0F segment as D30C). Story slots
 * are 0x7D bytes each; byte 0 == 0xFF marks an empty slot. The original has
 * eight story slots; the F5 dispatch slice A cases only touch slots 0..3
 * (0x11 counts, 0x1C stores/clears, 0x1D counts the stored array), so the
 * staged room models four. */
#define BLD_STORY_SLOTS 4u
#define BLD_STORY_STRIDE 0x7D

/* D30C state-block offsets read/written by the F5 dispatcher cases
 * (bD31A..bD32B; D31A - D30C = 0x0E etc.). D450/D451 are OUTSIDE the 256-byte
 * D30C window and live in BldState.training_complete/milestone; D452 is
 * BldRoomState.stored. */
#define BLD_STATE_31A 0x0Eu
#define BLD_STATE_31B 0x0Fu
#define BLD_STATE_31C 0x10u
#define BLD_STATE_32B 0x1Fu

typedef struct {
    u8 story[BLD_STORY_SLOTS][BLD_STORY_STRIDE]; /* aC724 slots 0..3 */
    u8 stored[BLD_STORY_SLOTS]; /* aD452 stored party array (0x1C/0x1D) */
} BldRoomState;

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

struct BldState; /* tagged definition below (BldState) */

/* F5 dispatcher callback: the synchronous 1CD3:0004(case) call. `case_id`
 * is the operand byte (the original ignores 0 and > 0x2F). Return 0 to
 * continue immediately; nonzero asks a RESUMABLE walk to yield
 * BLD_YIELD_DISPATCH (the operand is already consumed, so bld_resume simply
 * continues after the F5). One-shot bld_run has no host to wait on and
 * treats a nonzero return as 0. NULL callback = legacy HARNESS flush/yield
 * at F5, keeping the 26 pinned replays byte-identical. */
typedef int (*BldDispatchCb)(void *ctx, u8 case_id, struct BldState *st);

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
 * OPEN: the [56F2]:458C demo key-recorder branch of the FB interactive
 * path (only ever written 0 at 0800:51E0) and the 0x48 marker's F10 mapping
 * are not linked. */
typedef struct BldLink {
    u8 (*rng_next)(void *ctx);            /* 207F:0BC0 raw byte */
    void *rng_ctx;
    void (*wait_frames)(void *ctx, unsigned frames); /* 1F3D:0006 */
    void *wait_ctx;
    int (*key_ready)(void *ctx);          /* 1F3D:002F */
    int (*key_read)(void *ctx);           /* 1F3D:0259, 0..255 or <0 */
    int (*key_buffer_read)(void *ctx);    /* scripted [39F8] buffer, 0..255
                                          * or <0 when exhausted */
    void (*key_pending)(void *ctx);       /* [0152] = 1 */
    void *key_ctx;
    int scripted;                        /* [3938] key-buffer mode */
    /* Outputs (interpreter-accumulated): */
    unsigned long rng_draws;    /* E8 draws taken through rng_next */
    unsigned long frames_waited;/* display retraces requested */
    unsigned long keys_read;    /* real key_read calls that returned a byte */
    unsigned long buffer_keys_read; /* scripted buffer bytes consumed */
    unsigned long keys_drained; /* keys consumed by F2's 0800:2A2B loop */
    unsigned long key_timeouts; /* key source had nothing (no-hang exits) */
    unsigned long drain_overflows; /* F2 drain guard trips */
    int last_key;               /* last FB result: 0..255, -1 none/timeout */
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
    BLD_EV_KIND_COUNT
} BldEventKind;

typedef struct {
    BldEventKind kind;
    u8 op;
    unsigned ip;
    u16 arg0;
    u16 arg1;
    const u8 *str;
    size_t str_len;
} BldEvent;

typedef void (*BldEventSink)(void *ctx, const BldEvent *event);

/* Caller-provided replay state. Fresh boots zero it (bld_state_reset);
 * non-callback fields may be pre-staged (credits, state bytes, flags). */
struct BldState {
    u8 state[BLD_STATE_N];  /* D30C block (F1/F4/F7/F3 index here) */
    u8 units[BLD_UNIT_SLOTS * BLD_UNIT_STRIDE]; /* aC614 8x0x11 unit
                             * records (ED; byte 0 = type, 0xFF = empty) */
    u32 credits;            /* tD370 32-bit C-Bills (E5/EE/EF) */
    u8 rng[3];              /* 19FC roller bytes (E8 draws here unless a
                             * BldLink.rng_next is attached) */
    u16 cursor_x;           /* tA44B (E6 set, E7 compare) */
    u16 cursor_y;           /* tA44D (E6 set) */
    u8 margin_l;            /* legacy harness F0 operand store (raw byte);
                             * original F0 writes text cursor 2A0F:3748
                             * (use BLD_EV_CURSOR for verified values) */
    u8 margin_r;            /* legacy harness F0 operand store (raw byte);
                             * original F0 writes text cursor 2A0F:374E */
    u8 training_complete;   /* bD450 story flag (EC gate; dispatcher 0x19) */
    u8 milestone;           /* bD451 story flag (EB gate; dispatcher 0x1A) */
    BldRoomState room;      /* aC724 story slots + aD452 stored party */
    u16 w014a;              /* staged mirror of the world-render gate word
                             * [2A0F:014A] (original reaches it via [56BA]);
                             * dispatcher case 0x25 clears it and the loop
                             * bridge copies changes back to GameState.w014A */
    BldMenuCb menu_cb;      /* F9 index source (NULL = index 0) */
    BldYesNoCb yesno_cb;    /* F6 answer source (NULL = Yes) */
    BldDispatchCb dispatch_cb; /* F5 1CD3:0004(case) source (NULL = legacy
                                * HARNESS flush/yield, pinned replays) */
    void *cb_ctx;           /* opaque callback context */
    void *dispatch_ctx;     /* opaque F5 dispatcher context */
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
                             * open exit, not a failure) */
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
                             * consumed (ip is past F5), yield_text_len is 0,
                             * and bld_resume continues after the F5 without
                             * calling the callback again. */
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
 * index 0, Yes/No default Yes; all 8 unit slots empty sentinel 0xFF). */
void bld_state_reset(BldState *st);

/* New-game seed for the shared 207F:0BC0 RNG state (the 3 bytes at runtime
 * DS 0x3858:0x4FC0 used with a BldLink.rng_next, or any other shared
 * roller). Verified 0800:522C..5238 title path: mov [0x4FC0],0x1325 and
 * [0x4FC2],0x0090 -> bytes 25 13 90. The image default is 04 03 02 (file
 * 0x3F170); this helper only writes the seed, the roller is combat_rng_next
 * or the host's own. */
void bld_rng_seed_new_game(u8 state[3]);

/* Unit-record staging for ED UNIT_CHECK_LOOP (aC614 8 x 0x11 bytes).
 * bld_units_clear marks every slot empty (record byte 0 = 0xFF, rest zero).
 * bld_unit_set copies one full 0x11-byte record into slot 0..7 (returns 1;
 * 0 on NULL/out-of-range). bld_units_load copies `slots` records from
 * `records` into 0..slots-1 and clears the remaining slots (returns 1; 0
 * if slots > 8 or NULL). Staged bytes are copied verbatim; the caller sets
 * byte 0 != 0xFF for occupied slots and offsets +4+idx to skill bytes.
 * bld_unit_record returns the mutable record pointer (NULL if out of
 * range). Fresh bld_run/bld_run_yield preserve staged records. */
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

/* Headless replay from _ip=0 over a DECRYPTED image. Legacy HARNESS text
 * model: text bytes accumulate; F2/FC/FB/F5/FF flush. Verified events are
 * emitted synchronously through st->event_sink (if set) at FE/FD/FA/F0/FC/
 * F2/FB/F5/FF/E4. Branches follow staged/default inputs; F5 runs
 * dispatch_cb when installed (else the legacy flush/yield), while EA/E9/FA
 * bodies only RECORD (bodies are the NEXT work order). E8 draws exactly one RNG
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

/* Slice A of the F5 dispatcher body (1CD3:0004), usable directly as a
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
 * Case 0 and > 0x2F return (the original's case-1 table bounds); every other
 * case is a documented no-op here (text/shop/room bodies are later slices).
 * Unit field reads with bD31A >= 8 are guarded to 0 (the original reads
 * adjacent memory unchecked: OPEN). Returns 0 (immediate) always. */
int bld_dispatch_state(void *ctx, u8 case_id, BldState *st);

/* HARNESS: FNV-1a/32 fingerprint (same construction as r2_fnv/s_fnv). */
u32 bld_fnv(const u8 *d, size_t n);

/* HARNESS: opcode mnemonic for trace lines (NULL when not 0xE4-0xFF). */
const char *bld_op_name(u8 op);

#endif /* BTECH_BLD_H */
