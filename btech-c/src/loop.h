/* BattleTech CHI C recreation — the main loop.
 * Runs the six phases in original order until w0152 is set.
 * Original: fn0800_0000 (0800:0000). */
#ifndef BTECH_LOOP_H
#define BTECH_LOOP_H

#include "types.h"
#include "state.h"
#include "battle.h"
#include "bld.h"
#include "font.h"
#include "world.h"
#include "training.h"
#include "world_panel.h"
#include "mission.h"

/* Read timer/keyboard: timer tick, else scancode into the key latch.
 * Original: fn1F3D_002F (timer check), fn1F3D_0259 (scancode read). */
void phase_input(void);

/* Route the latched key: unit/map cursor moves, SPACE menu, BLD triggers.
 * Original: fn0800_2A2B, fn1E56_0D1D/0281, fn0800_218F (arrows), fn0800_051B,
 * fn0800_231D, fn0800_2C50 (SPACE -> action menu).
 * F4 HARNESS routing: while a BLD session is active every key is queued into
 * the interactive bridge (loop_bld_input_push) and never moves the world;
 * otherwise a staged world session consumes the arrows / Yes-No prompt keys
 * (see the world-session block below). */
void phase_dispatch(void);

/* Decrement game timers (3-day economy cycle counters).
 * Original: decrements bD335, bD343/44/45, bD329, bD320/21/22, bD323. */
void phase_timer(void);

/* On timer wrap: credit tick and stock-ticker formatting.
 * Original: bD323 wrap -> 0xFF, bD310==0 -> fn0800_29F5 + fn1631_1FDF (+15cr). */
void phase_economy(void);

/* Animate + repaint: tile animation page, NPC frames, tile grid + border.
 * Original: fn0800_240B (w5800 page), fn0800_24C2 (8 NPC slots),
 * fn207F_1314 + fn207F_18EF [live 0x1B8AF] + fn1F3D_06C3 [live 0x19263]
 * (gated on w014A != 0). */
void phase_render(void);

/* Building/story layer: dispatcher text + room continuation.
 * Original: fn1CD3_17C6, fn1E56_03F5, fn1E56_0388, fn0800_1A13/4DC7
 * (runs when w014A == 0 || w01A8 != 0).
 * PHASE GATE (verified, intentional): that w014A/w01A8 gate belongs to the
 * 0800 main loop, NOT here. phase_bld models the synchronous 0FDC:01C0
 * interpreter the Phase 6 block enters; inside it the gate is not
 * re-tested, w014A may still be 1, and dispatch case 0x25 clears w014A
 * from inside the script. w01A8 is the deferred outer UI phase.
 * HARNESS-staged resumable slice with verified render-event bridge: when a
 * BLD session is staged (loop_stage_bld), each call advances the resumable
 * interpreter to its next yield (text or input) or terminal status (one
 * yield per frame). The interpreter's synchronous BldEventSink drives a
 * bridge state: FE selects the static EXE descriptor table window (with
 * 1E56:0281 save-back), FD clears it, F0 sets its live cursor, FC renders the
 * exact inline string via length-bounded text_03f5_len, F5 dispatch slice B
 * PRINT strings render through the same length-bounded 03F5 path while
 * WINDOW_FG sets the window fg and DRAW_TEXT
 * runs the direct 1F3D:00D5 draw, FA records the frame id and draws the
 * 1E56:0004 9-patch frame via text_frame_draw (static shape table + embedded
 * BTBORDER cell page; ids > 4 ignored), and F2/FB are counted as audit
 * no-ops (wait key/delay) while E4 feeds its sound id to the cue sequencer
 * (audio.c, silent-safe). F5 dispatches
 * through BldState.dispatch_cb when loop_bld_set_dispatcher installed one
 * (else the legacy flush/yield path runs unchanged), and once the session
 * reaches the FF exit flag the outer 0FDC:0008 call 1CD3:0004(0x0E) runs
 * exactly once (custom dispatcher when installed, else the slice-A
 * bld_dispatch_state), counted by loop_bld_post_ff_dispatches. The staged
 * BldState.w014a mirrors GameState.w014A around each phase so dispatcher
 * case 0x25 can clear the render gate. Legacy BLD_YIELD_TEXT slices are NOT
 * fed to the window.
 * Interactive F9 highlight menu / F6 Yes-No prompt input is implemented via
 * the staged key queue + loop_bld_set_interactive APIs (default OFF keeps
 * legacy auto-resume callbacks); callers audit text/trace via
 * loop_bld_state(). With nothing staged this is a no-op, so normal startup
 * behavior is unchanged. */
void phase_bld(void);

/* HARNESS staging for phase_bld (not ported behavior): copy a DECRYPTED BLD
 * image (caller decrypts once via bld_decrypt), reset a fresh BldState,
 * initialize the render bridge to the embedded descriptor defaults (seeding
 * BldState.menu17_rows from the static menu 0x17 record, since the original
 * row count is live memory shared with 1E56:0B5E), and arm
 * a resumable replay with the bridge event sink attached. step_cap is passed
 * to bld_run_yield/bld_resume. Returns 1 when staged; NULL or len==0 clears
 * the session (returns 0). len > 32768 is rejected (returns 0, prior session
 * cleared). Unstage resets bridge state/counters cleanly.
 * Interactive lifetime: staging starts a FRESH session with interactive mode
 * OFF (the same state unstage leaves); any pre-stage
 * loop_bld_set_interactive(1) is discarded. Callers re-enable it AFTER
 * staging. (A persistent mode that survives unstage was rejected: it would
 * leak input semantics between unrelated sessions.) */
int loop_stage_bld(const u8 *decrypted_img, size_t len, int step_cap);
void loop_unstage_bld(void);
/* Audit after phase_bld calls: active while staged and not terminal;
 * status is only meaningful after the first phase_bld call (BLD_ERR_NULL
 * before that); state/window are NULL when unstaged. window is the live
 * bridge window (selected descriptor + text_03f5 cursor); last_frame_id is
 * the latest FA arg0 (signed) or -1 before any FA event; last_ui_id/arg are
 * the latest BLD_EV_UI arg0/arg1 (BldUiId + routine argument) or -1 before
 * any UI event; event_count returns the number of delivered bridge events
 * of that kind (0 when unstaged or out of range). */
int loop_bld_active(void);
BldStatus loop_bld_status(void);
const BldState *loop_bld_state(void);
/* Mutable view of the staged session's BldState (HARNESS staging, not ported
 * behavior): returns &s_bld_state while a session is staged (same lifetime as
 * loop_bld_state), NULL otherwise. The caller may stage state/units/story/
 * menu fields (credits, D30C bytes, unit records, room slots, menu_sel,
 * cursor words, ...) for harness/testing before driving phase_bld. The loop
 * keeps ownership of the runtime wiring: do NOT overwrite event_sink/
 * event_ctx/link/dispatch_cb/dispatch_ctx/menu_cb/yesno_cb/cb_ctx or the
 * resumable fields (ip/input_pending/halt_pending/resumable_active/
 * yield_op/yield_input_arg/yield_text_*); use loop_bld_set_dispatcher /
 * loop_bld_set_link / loop_bld_set_number_cb / loop_bld_set_interactive
 * instead. Staged values persist across phase_bld calls until the next
 * loop_stage_bld/loop_unstage_bld (both reset the state). */
BldState *loop_bld_state_mut(void);
const TextWindow *loop_bld_window(void);
int loop_bld_last_frame_id(void);
int loop_bld_last_ui_id(void);
int loop_bld_last_ui_arg(void);
unsigned loop_bld_event_count(BldEventKind kind);

/* HARNESS: deliver one synthetic BldEvent to the staged session's render
 * bridge (event-level test hook, not ported behavior). Lets tests exercise
 * bridge semantics that bytecode cannot reach, e.g. a PRINT string whose
 * exact length includes a 0x00 operand byte of a 0x02/0x06/0x09/0x13 control
 * (length-bounded 03F5 consumes the operand; a NUL-terminated call would
 * stop). Only the bridge window and event counters change; the interpreter
 * state (ip/state/trace) is untouched. Returns 1 when delivered, 0 when no
 * session is staged or ev is NULL. */
int loop_bld_feed_event(const BldEvent *ev);

/* --- Host event hook (HARNESS observation API, not ported behavior) ---
 * LoopBldEventHook is called synchronously at the END of bld_event_bridge
 * for every delivered BLD event (after the bridge has handled it: the bridge
 * stays the sink and the render path is untouched; the hook is an observer,
 * never a second sink). It runs on the interpreter's stack:
 *  - ev (and ev->str) is borrowed ONLY for the duration of the call; copy
 *    anything you need to keep.
 *  - Do NOT reenter phase_bld / loop_stage_bld / loop_unstage_bld, and do
 *    not mutate the session through loop_bld_state_mut() from the hook (the
 *    interpreter is mid-walk). Read-only audit calls (loop_bld_state,
 *    loop_bld_window, counters, ...) are safe.
 * loop_bld_set_event_hook installs hook/ctx (ctx is passed through
 * unchanged; NULL hook clears and also clears ctx). Returns 1 when a session
 * is staged, 0 otherwise. The hook is session-scoped: loop_stage_bld and
 * loop_unstage_bld both reset it (install it after staging). */
typedef void (*LoopBldEventHook)(void *ctx, const BldEvent *ev);
int loop_bld_set_event_hook(LoopBldEventHook hook, void *ctx);

/* Install the F5 1CD3:0004(case) dispatcher on the staged session (staging
 * API, not ported behavior). cb NULL removes it (back to the legacy
 * flush/yield path). Returns 1 when staged, 0 when no session is active.
 * The same callback serves F5 during the walk and the single outer 0x0E
 * call after the FF exit flag.
 *
 * DISPATCH AUTO-RESUME (faithful default): the original F5 is a plain
 * synchronous far call and IGNORES the dispatcher's AX (0FDC:01C0,
 * 0x355-0x363). A nonzero BldDispatchCb return only makes a RESUMABLE walk
 * yield BLD_YIELD_DISPATCH as a HARNESS extension; phase_bld then resumes
 * on the next call without waiting for any host completion.
 *
 * STRICT DISPATCH PAUSE (opt-in HARNESS extension, default OFF): after
 * loop_bld_set_dispatch_wait(1) a BLD_YIELD_DISPATCH waits for an explicit
 * loop_bld_complete_dispatch(value) instead of auto-resuming, and the
 * post-FF outer 1CD3:0004(0x0E) call is deferred the same way (the outer
 * epilogue waits for it). loop_bld_dispatch_case() reports the pending
 * case (0x0E for the outer call) or -1; loop_bld_dispatch_is_outer()
 * distinguishes the post-FF call; loop_bld_dispatch_result() is the last
 * supplied value. The supplied value is recorded (for the outer call it
 * becomes loop_bld_post_ff_result) but the interpreter ignores it, exactly
 * like the original AX. Disabling while pending cancels the pause (the
 * deferred outer call then runs once). Everything resets on stage/unstage.
 * The M4.1 mission path keeps its own host-driven wait (not double-paused).
 *
 * loop_bld_post_ff_dispatches reports how many post-FF outer dispatches ran
 * for the staged session (0 when unstaged or before the terminal).
 * loop_bld_post_ff_result reports the AX the outer 0FDC:0008
 * 1CD3:0004(0x0E) call returned (0 before that call / when unstaged). The
 * original DISCARDS that AX; the value is recorded for audit only and a
 * nonzero result does not pause or re-run anything. */
int loop_bld_set_dispatcher(BldDispatchCb cb, void *ctx);
unsigned loop_bld_post_ff_dispatches(void);
int loop_bld_post_ff_result(void);

/* Strict dispatch pause controls (see the DISPATCH AUTO-RESUME note above).
 * All return 0 when no session is staged (set_dispatch_wait/complete) or
 * report the documented neutral value (-1 case, 0 outer/pending/wait). */
int loop_bld_set_dispatch_wait(int enable);
int loop_bld_dispatch_wait(void);
int loop_bld_dispatch_pending(void);
int loop_bld_dispatch_case(void);
int loop_bld_dispatch_is_outer(void);
int loop_bld_dispatch_result(void);
int loop_bld_complete_dispatch(int result);

/* --- Outer 0FDC:0008 post-FF cleanup (0FDC:015D..01BB) ---
 * The original runs this synchronously after fn0FDC_01C0 returns on the FF
 * exit flag and after the 1CD3:0004(0x0E) call (0FDC:00B4..00C9):
 *   0FDC:015D..0179  1E56:0281(4); 1E56:0388; 1E56:0281(3)
 *                     (select 4 / clear / select 3; calls at 0161/0169/0172)
 *   0FDC:017A..0185  0800:4CAC(1)  roster summary panel (call at 017E;
 *                     body OPEN)
 *   0FDC:0186        only when the BLD index [bp+6] == 0x14 and D342
 *                     (state[0x36]) != 0 (cmp at 0190): D118[i*0x10] = 0
 *                     for i < 8 (loop 019D) and 135D:0004 (call at 01B7;
 *                     state subset in bld_outer_cleanup; the rest of
 *                     135D:0004 is OPEN).
 * HARNESS timing: the F4 harness observes the terminal status at the end of
 * the phase call that reaches it and completes the outer epilogue on the
 * NEXT phase_bld call (the same deferred boundary as the world restore), so
 * the terminal window/state stay auditable for one call. The window steps
 * are applied directly to the staged TextWindowTable/window (the original
 * calls 1E56 outside the interpreter; no synthetic BLD_EV_WINDOW/CLEAR are
 * injected into the interpreter event counters). The 0800:4CAC(1) request is
 * recorded in BldState.outer_ui_id/outer_ui_arg (BLD_UI_0800_4CAC, 1).
 * loop_bld_outer_ledger returns the ordered steps of the last epilogue
 * (pointer valid until the next stage/unstage) and loop_bld_outer_runs the
 * number of epilogues run for the current session (0 or 1). */
typedef enum {
    LOOP_BLD_OUTER_WINDOW = 0,   /* arg = window descriptor id */
    LOOP_BLD_OUTER_CLEAR,        /* 1E56:0388 */
    LOOP_BLD_OUTER_UI           /* arg = BldUiId, arg2 = routine argument */
} LoopBldOuterKind;

typedef struct {
    u8 kind;
    u16 arg;
    u16 arg2;
} LoopBldOuterStep;

unsigned loop_bld_outer_ledger(const LoopBldOuterStep **steps);
unsigned loop_bld_outer_runs(void);

/* Stage the BLD file index [bp+6] used by the outer cleanup conditional
 * (HARNESS staging, not ported behavior; valid 0..25, negative = unset).
 * loop_enter_bld_slot/loop_enter_bld_name set it automatically from the
 * resolved BLD name index; loop_stage_bld leaves it unset. Returns 1 when a
 * session is staged, 0 otherwise. loop_bld_entry_index returns the staged
 * index or -1 when unset/unstaged. */
int loop_bld_set_entry_index(int index);
int loop_bld_entry_index(void);

/* Attach an opt-in BldLink (bld.h) to the staged BLD session: shared E8 RNG
 * source and/or F2/FB wait+key services. The link is caller-owned and must
 * stay valid while staged; NULL detaches. Staging/unstaging resets it (a
 * fresh session starts with no link, keeping the 26 replay pins). Returns 1
 * when a session is staged, 0 otherwise. loop_bld_link_game_rng(on)
 * installs a loop-owned RNG-only link drawing from the shared game state
 * (g.rng_s0..2, the same 207F:0BC0 roller as map/economy/combat).
 * loop_bld_wait_ticks reports the attached link's accumulated display
 * retraces (F2 requests 50, FB's 0x48 marker 30, the FB buffer path 1).
 * WAIT MODEL (B11, verified): 1F3D:0006(n) loops n times over 207F:0B40, one
 * full display retrace per iteration; [32AC] only selects the retrace entry
 * phase (set 0 at 0DAB:0B95, 1 at 0DAB:0C7E; F2's 1F3D:086A does not set
 * it). BldLink.wait_phase mirrors it (0 = wait through the current retrace,
 * 1 = wait for the next start) and frames are counted per phase
 * (frames_phase0/1). phase_bld's RNG link installs no blocking wait_frames,
 * so waits are count-only (loop_bld_wait_ticks) plus the WAIT_DELAY/WAIT_KEY
 * audit events; the actual 207F:0B40 hardware retrace is host-only (OPEN,
 * no real retrace host here). loop_bld_set_wait_phase stages [32AC] on the
 * loop-owned link and loop_bld_wait_phases reads the per-phase counts. */
int loop_bld_set_link(BldLink *link);
int loop_bld_link_game_rng(int on);
unsigned long loop_bld_wait_ticks(void);
/* [32AC] retrace entry phase staged on the attached link (0/1; returns 0
 * when no link is installed). loop_bld_wait_phases returns the link's
 * per-phase frame counts (0 without a link). */
int loop_bld_set_wait_phase(int phase);
void loop_bld_wait_phases(unsigned long *phase0, unsigned long *phase1);

/* Install the 1543:0CDE numeric-editor callback on the staged session
 * (HARNESS staging, not ported behavior). F5 dispatch cases 0x07/0x08 (stock
 * trading) read it through BldState.number_cb/number_ctx; with no callback
 * staged the editor returns 0 (headless default: no keys consumed, prompt
 * rendering stays OPEN). Returns 1 when a session is staged, 0 otherwise.
 * A fresh loop_stage_bld starts with no callback (NULL), exactly like the
 * dispatcher and link, and loop_unstage_bld clears it. Toggling interactive
 * mode or processing F9/F6 pauses never changes it; loop_bld_state() reads
 * the installed callback back. */
int loop_bld_set_number_cb(BldNumberCb cb, void *ctx);

/* --- BLD interactive input bridge (HARNESS staging of verified 1E56/0800
 * menu, Yes/No and wait-key behavior) ---
 * Default interactive mode is OFF: phase_bld keeps the legacy auto-resume
 * stream (F9 menu callback default index 0, F6 default Yes, F2/FB legacy
 * yields) so all existing selftests and 26 FNV pins are unchanged.
 * When interactive mode is ON:
 *  - F9 (BLD_YIELD_INPUT, yield_op 0xF9) draws the 207F:2B87 XOR highlight
 *    bar via the static TextWindowTable menu record and pauses (no callback
 *    consumed, BLD ip not advanced) until queued keys confirm via Enter/
 *    Space; Up/Down wraparound toggles the bar per 1E56:0B5E, then BLD
 *    resumes with the chosen index supplied through BldState.menu_cb.
 *  - F6 (BLD_YIELD_INPUT) renders the verified 0800:1A13 Yes/No prompt in
 *    the current window and pauses until Y/y, N/n, Left/Right + Enter/Space
 *    confirms; BLD resumes with the answer through BldState.yesno_cb.
 *  - F2/FB BLD_EV_WAIT events are audited. At an FB wait-key yield, one
 *    queued key is consumed immediately if present; otherwise the bridge
 *    pauses in LOOP_BLD_PAUSE_WAIT_KEY for one phase call. On the next
 *    phase_bld call a supplied key is consumed and BLD resumes; with an
 *    empty queue the wait is auto-acknowledged (documented headless
 *    simplification: legacy bld.c FB yield has already advanced ip, and
 *    this never hangs default/non-interactive or bounded callers). When the
 *    attached BldLink supplies key_read, or is scripted with key_buffer_read,
 *    FB input is owned by the link (verified 1F3D:0259 path in bld.c) and
 *    this pause is skipped.
 *  - Nested F5 dispatch callbacks (menu_cb/yesno_cb called synchronously
 *    inside bld_exec by cases such as 0x0D/0x07/0x20/0x29) are a HARNESS
 *    synchronous model of the original blocking 1E56:0B5E / 0800:1A13: when
 *    no pause answer is already staged, the same verified begin/step engines
 *    run inside the callback, consuming keys from the staged queue and
 *    updating the same audit fields/counters. The model never blocks: with
 *    an empty (or exhausted) key queue it returns the current/default
 *    selection (menu) or the default answer (Yes/No, matching the 0800:1A13(1)
 *    call shape), leaving the rest of the script to proceed. A top-level
 *    F9/F6 yield still uses the pause path above; only its callback answer is
 *    consumed from the pause state.
 * Keys pushed with loop_bld_input_push() are staged scancodes/GameKey
 * values: ASCII unchanged, C GameKey codes 0x80..0xFF sign-extended to the
 * original 16-bit words (e.g. KEY_DOWN=0xB0 -> 0xFFB0), negative original
 * codes accepted. Queue clear does not reset audit counters; stage/unstage
 * reset both queue and audit state. */
void loop_bld_set_interactive(int on);
int loop_bld_interactive(void);
/* Headless default (0): an FB wait-key pause with no queued key auto-
 * acknowledges after one phase so bounded callers never hang. The SDL app
 * sets 1 so the wait really blocks until the user presses a key (the
 * original 1F3D:0259 behavior). Tests keep the default. */
void loop_bld_set_wait_hold(int on);
int loop_bld_wait_hold(void);
int loop_bld_input_push(int key);
size_t loop_bld_input_keys(const int *keys, size_t n);
void loop_bld_input_clear(void);
size_t loop_bld_input_pending(void);

typedef enum {
    LOOP_BLD_INPUT_EVENT_MENU_OPEN = 0,        /* F9 highlight menu shown */
    LOOP_BLD_INPUT_EVENT_MENU_KEY,             /* any key consumed by menu */
    LOOP_BLD_INPUT_EVENT_MENU_MOVE,            /* Up/Down selection change */
    LOOP_BLD_INPUT_EVENT_MENU_CONFIRM,         /* Enter/Space confirmed */
    LOOP_BLD_INPUT_EVENT_YESNO_OPEN,           /* F6 prompt shown */
    LOOP_BLD_INPUT_EVENT_YESNO_KEY,            /* any key consumed by prompt */
    LOOP_BLD_INPUT_EVENT_YESNO_CONFIRM,        /* prompt confirmed */
    LOOP_BLD_INPUT_EVENT_WAIT_DELAY,           /* F2 event seen */
    LOOP_BLD_INPUT_EVENT_WAIT_KEY,             /* FB event seen */
    LOOP_BLD_INPUT_EVENT_WAIT_KEY_CONSUMED,    /* FB consumed staged key */
    LOOP_BLD_INPUT_EVENT_WAIT_KEY_AUTO,        /* FB auto-acked (no key) */
    LOOP_BLD_INPUT_EVENT_COUNT
} LoopBldInputEvent;

typedef enum {
    LOOP_BLD_PAUSE_NONE = 0,
    LOOP_BLD_PAUSE_MENU,      /* awaiting F9 menu keys */
    LOOP_BLD_PAUSE_YESNO,     /* awaiting F6 Yes/No keys */
    LOOP_BLD_PAUSE_WAIT_KEY,  /* FB wait-key paused (one phase; key/auto) */
    LOOP_BLD_PAUSE_STOCK_MENU,   /* F5 07/08 stock picker (menu 7) */
    LOOP_BLD_PAUSE_STOCK_NUMBER, /* F5 07/08 1543:0CDE numeric entry */
    LOOP_BLD_PAUSE_AMMO_MENU,    /* F5 2C party menu 0x17 */
    LOOP_BLD_PAUSE_AMMO_NUMBER,  /* F5 2C 1543:0CDE ammo quantity */
    LOOP_BLD_PAUSE_AMMO_KEY      /* F5 2C 1F3D:0259 ammo message wait */
} LoopBldPauseKind;

/* Audit getters (values reset on stage/unstage; most recent values persist
 * after terminal until unstage, -1 when never observed). */
LoopBldPauseKind loop_bld_pause_kind(void);
int loop_bld_awaiting_input(void);
int loop_bld_last_menu_id(void);
int loop_bld_current_selection(void);
int loop_bld_menu_selection(void);          /* alias current_selection */
int loop_bld_last_menu_returned(void);
int loop_bld_last_returned(void);           /* alias last_menu_returned */
int loop_bld_last_yesno_default(void);
int loop_bld_last_yesno_answer(void);
unsigned loop_bld_input_event_count(LoopBldInputEvent ev);
int loop_bld_last_input_event(void);
const TextMenuState *loop_bld_menu_state(void);
const TextYesNoState *loop_bld_yesno_state(void);

/* --- World -> BLD entry (F3b) ---
 * Resolves a world-map building slot through the verified chain
 * (0FDC:0008 slot map -> DS:0x4EC2 26-name table), loads/decrypts the
 * shipped .BLD from original/bld/<NAME>.BLD (HARNESS file access; see
 * world_read_file), unstages any prior session, stages the new one and
 * enables interactive mode. The dispatcher/link/event hook are NOT
 * installed: the caller drives phase_bld and supplies keys/events
 * (loop_bld_input_push), exactly like the other staged-session tests.
 * Returns a LoopBldEnterStatus (0 = OK). loop_enter_bld_name takes the
 * base name directly ("TRAINING" or "TRAINING.BLD", case-insensitive). */
typedef enum {
    LOOP_BLD_ENTER_OK = 0,
    LOOP_BLD_ENTER_BAD_MAP = 1,     /* NULL map / unparseable */
    LOOP_BLD_ENTER_BAD_SLOT = 2,    /* slot maps outside 0..25 */
    LOOP_BLD_ENTER_NO_FILE = 3,     /* original/bld/<NAME>.BLD absent */
    LOOP_BLD_ENTER_BAD_IMAGE = 4,   /* bld_load_raw rejected the file */
    LOOP_BLD_ENTER_STAGE_FAILED = 5, /* loop_stage_bld rejected the image */
    LOOP_BLD_ENTER_BAD_NAME = 6     /* name not in the 26-entry table */
} LoopBldEnterStatus;
int loop_enter_bld_slot(const WorldMap *map, int slot);
int loop_enter_bld_name(const char *name);
const char *loop_bld_enter_str(int status);

/* --- Training Center written quiz (slice 1B) ---
 * In a running new game, answering Yes to the world building prompt for
 * BLD index 0 (TRAINING) runs fn1467_08A8 before TRAINING.BLD is staged:
 * the gate is index == 0 && D320 (D30C[0x14]) == 0 && (3938|458C) == 0
 * (0FDC:0041..0085).  A nonzero quiz result aborts the entry; a failed
 * quiz has already written D320 = 0xFF (the main-loop timer decrements it
 * back to 0, re-arming the quiz).  While the quiz runs, keys go to it
 * instead of the world.  The F4/--world HARNESS session (no new game)
 * keeps staging BLDs directly (documented OPEN for the full chain).
 *
 * loop_set_quiz_cracked(1) models the one-byte patch in the local working
 * UNBTECH.exe (unpacked 0x104DE = 0xEB; pristine 0x74), where a wrong
 * answer never marks the quiz failed.  Default 0 = pristine semantics.
 * loop_set_quiz_ui_flags stages the two UI words the gate tests
 * ([56E8]:3938 / [56EA]:458C, demo/replay flags); default 0.  Only the gate
 * is modelled - their downstream demo key-buffer behavior is OPEN. */
void loop_set_quiz_cracked(int on);
int loop_quiz_cracked(void);
void loop_set_quiz_ui_flags(int ui_3938, int ui_458c);
int loop_quiz_active(void);
const TrainingQuiz *loop_quiz_state(void);
/* One display retrace for the intro delay; loop_run calls this each frame,
 * tests/callers that do not run loop_run must call it themselves. */
void loop_quiz_tick(void);

/* --- World session -> main loop (F4 HARNESS staging) ---
 * Stages a parsed .MTP for the running 0800 loop and models the verified
 * world-entry chain (unit position -> fn0800_1C12 trigger -> [D55C] latch ->
 * 0800:1A13(1) Yes/No prompt -> fn0FDC_0008 slot map -> BLD). The original
 * keeps the map, 24 party-unit slots and the latch in the game-state segment
 * (unit0 X [0x53A4]:0x4004, Y [0x53A6]:0x4036, gate [0x5392]:0x406A, latch
 * [0x5386]:0xD55C); this session keeps ONE staged unit plus the latch.
 * HARNESS staging, not a port of the unit/formation/save machinery.
 *
 * loop_world_load resolves "MAP1"/"MAP1.MTP" to original/mtp/MAP1.MTP via the
 * world_read_file search rules (world_set_repo_root); a name containing '/'
 * is used as given. A failed load clears any previous session. MAP15 is the
 * 768-byte star map and is rejected by the MTP parser.
 * loop_world_unload frees the map and drops the session; a BLD entered from
 * the world is unstaged too, a directly staged BLD session is left alone.
 *
 * Unit step: two modes.
 *  - HARNESS staged-unit session (loop_world_set_unit): adds (dx,dy) to the
 *    single staged unit's packed word (plain 16-bit add), checks the MTP
 *    bounds only, then runs the trigger on the tentative position
 *    (unit + pending delta, Y exact, X exact/+-1). On a match the prompt
 *    starts with [D55C] latched and the unit does NOT move. No match: the
 *    unit commits and cursor = unit+(0,+2) (the one formation offset
 *    verified by walk-tracking).
 *  - Exact new-game session (loop_new_game sets cursor == unit0): the
 *    verified M2.4 traversal runs instead (see world_traverse_exact):
 *    deep-water block, party/story property gate, exact party trigger and
 *    +-1 story trigger, exact 207F scroll/wrap, 051B formation recompute
 *    and 1314/1DF8 refresh. Arrows then honour the [015A] repeat count.
 * loop_world_set_unit always returns to the HARNESS display-offset behavior.
 *
 * Prompt: 0800:1A13(1) default-Yes semantics via text_yesno_begin/step. The
 * question bytes reuse the verified EXE strings DS:0x430 "Will you enter the"
 * + CR, the MTP building name (246C:A561 + slot*0x10), and "?"; the exact
 * original call order is inferred from the string layout (OPEN). Y/N confirm
 * immediately, Left/Right toggle, Enter/Space confirm the current answer.
 * Yes resolves the slot through world_bld_for_slot and stages the BLD with
 * the live-loop configuration: interactive ON, shared game RNG link
 * (loop_bld_link_game_rng), bld_dispatch_state dispatcher and an explicit
 * headless numeric callback returning 0. The latch stays SET after entry
 * (verified). No: HARNESS re-arms by clearing the latch (the exact original
 * clear site is OPEN; the observed trigger-spot re-fire quirk is consistent
 * with a clear on prompt/exit).
 *
 * While a BLD session is active (from the world or staged directly),
 * phase_dispatch queues every key into loop_bld_input_push instead of moving
 * the world. When a world-entered BLD reaches its terminal status, the next
 * phase_bld call unstages it and restores the world session: unit/cursor are
 * preserved, [D55C] is cleared (HARNESS re-arm) and w014A is set to 1 (the
 * world map renders with it nonzero; interiors clear it, e.g. dispatch case
 * 0x25. The exact original restore path is OPEN). The terminal status and
 * text/trace FNV remain auditable until that next call.
 */
typedef enum {
    LOOP_WORLD_STEP_MOVED = 0,
    LOOP_WORLD_STEP_PROMPT,   /* trigger matched; Yes/No prompt pending */
    LOOP_WORLD_STEP_BLOCKED,  /* out of bounds / property >= [0150] */
    LOOP_WORLD_STEP_LATCHED,  /* [D55C] set / prompt / BLD active */
    LOOP_WORLD_STEP_NO_MAP,
    LOOP_WORLD_STEP_DEEP_WATER /* 0800:1C12 deep-water block; message shown
                               * and the transient [D55C] mirror set */
} LoopWorldStep;

typedef enum {
    LOOP_WORLD_ANSWER_NONE = 0,      /* no prompt pending */
    LOOP_WORLD_ANSWER_NO,           /* answered No; trigger re-armed */
    LOOP_WORLD_ANSWER_YES,          /* answered Yes; BLD staged */
    LOOP_WORLD_ANSWER_YES_FAILED,   /* Yes but slot/file did not enter */
    LOOP_WORLD_ANSWER_QUIZ         /* Yes into TRAINING: written quiz started
                                    * (fn1467_08A8); the BLD is staged only
                                    * after the quiz passes */
} LoopWorldAnswer;

int loop_world_load(const char *name_or_path);
void loop_world_unload(void);
const WorldMap *loop_world_map(void);
void loop_world_set_unit(const WorldUnit *unit);
WorldUnit loop_world_unit(void);
const WorldTrigger *loop_world_trigger(void);
void loop_world_reset_trigger(void);
int loop_world_prompt_pending(void);
int loop_world_prompt_slot(void);
int loop_world_prompt_answer(int yes);
LoopWorldStep loop_world_step(int dx, int dy);
int loop_world_enter_slot(int slot);
int loop_world_enter_name(const char *name);
int loop_world_bld_active(void);

/* 0FDC:008E..00AC verified entry-scene mapping (DS:0x141A, 26 bytes in
 * world_bld_name order): per-BLD O<index>.ANM played before the script, or
 * 0 for no clip.  loop_world_scene_plays/last audit the 0800:48B7 calls
 * made by world entries (starts at 0 for a fresh process; tests compare
 * deltas). */
int loop_world_bld_scene_index(int bld_index);
unsigned loop_world_scene_plays(void);
int loop_world_scene_last(void);

/* --- M4.1 0FDC:0629 mission host -------------------------------------
 * A world-entered BLD session installs a mission callback on its BldLink:
 * when TRAINING.BLD executes `F5 01`, the mission engine starts and the BLD
 * walks yield dispatch until loop_mission_step() reports MISSION_DONE, then
 * phase_bld resumes the script at the byte after F5 01 (the pass/fail/raid
 * routing at payload 0xA89).  Keys staged with loop_bld_input_push feed
 * the mission key path; arrow keys move the world cursor through the
 * verified 1C12 deep-water/1314/1DF8 scroll path (building triggers during
 * a mission are OPEN).  The host bytes the original reads from runtime
 * segments are staged explicitly:
 *   terrain_32AE [5478]:32AE signed tick penalty
 *   flag_3992    [547C]:3992 word (args 2..7 pass gate)
 *   once_4594    [547E]:4594 word (nonzero -> epilogue reload)
 *   arg_3ff8     [5480]:3FF8 reload argument
 * Defaults are 0.  loop_mission() returns the live engine state (NULL
 * until the first F5 01) for tests. */
void loop_mission_stage(s16 terrain_32ae, u16 flag_3992, u16 once_4594,
                        u16 arg_3ff8);
/* Install the mission host on world BLD sessions (default off: pinned
 * HARNESS replays keep their legacy BLD_UI_0FDC_0629 request).  loop_run
 * enables it for real play; tests enable it around a mission run. */
void loop_mission_set_enabled(int on);
int loop_mission_enabled(void);
int loop_mission_active(void);
const Mission *loop_mission(void);
Mission *loop_mission_mut(void);
/* One mission iteration (0FDC:0883..): returns 1 while running, 0 when the
 * mission graded and the BLD may resume. */
int loop_mission_step(void);
/* Start 0FDC:0629(arg) for the current BLD session from a BldLink.mission
 * callback (same body the F5 case 0x01 tail uses). Returns 1 when the walk
 * must yield until loop_mission_step() finishes (resumable args), 0 when the
 * mission completed synchronously (arg 8: 0FDC:0894 forces the inner loop to
 * exit, so the arena case keeps running in order) or could not start. */
int loop_mission_start(BldState *st, int arg);

/* --- M2.4 exact traversal (see the M2.4 note above selftest_world_traverse) ---
 * In an exact session (loop_new_game stages the cursor == unit0) the arrow
 * step runs the verified 0800:1C12 order: deep-water check on the cursor
 * block edge (DS:0x4A0 -> 1DE9:07A4), then per party slot the exact trigger
 * and the property gate (prop >= [0150]), then per story slot the property
 * gate and the +-1 trigger. A blocked step moves nothing; a successful step
 * applies the exact 207F:158C/163B/16E3/17C5 cursor wrap, recomputes the
 * 0800:051B formation and refreshes 207F:1314/1DF8. */
void loop_world_set_cursor(u16 cursor_x, u16 cursor_y);
u16 loop_world_gate(void);
void loop_world_set_gate(u16 gate);
u16 loop_world_repeat(void);
void loop_world_set_repeat(u16 count);
int loop_world_deep_latched(void);
const char *loop_world_message(void);
/* HARNESS access to the staged 1DE9 render segment (tests patch block
 * codes / read grids). NULL before the world render page is staged. */
u8 *loop_world_segment_mut(void);

/* --- M4.4b1 exact 0800:2DA8 map-cell model (HARNESS accessors) --------
 * The world-paint 1DE9 page (loop_world_segment_mut) now uses the exact
 * 0800:4DC7/32B3/3D40 staging order (104E -> 2DA8 ramp -> 1886 -> 1314;
 * corrected 2026-12-27; fresh pins DE4150AE/89554320/96CB3402).  The exact
 * 0800:2DA8/DATA/U-104E/1DA8/1314 model is kept in a parallel 1DE9 page
 * (static EXE base + 50C8 dither + raw MTP tiles + 104E cells + the
 * DS:0x170 cell ramps + 1886 shadow + 1314 prop window/codes).  Its
 * 0x7A4..0x7AC block codes are the ones loop_world_block_codes returns and
 * the 0800:4D57 Allocate gate reads.  loop_world_invoke_2da8 runs the full
 * 0800:2DA8 body against this page with the loop host (MAP<n>.MTP open,
 * grid ramp, DESTRUCT/BTTLTECH ICN A400 load, 28CC hooks). */
int loop_world_exact_prepare(void);
void loop_world_exact_reset(void);
u8 *loop_world_exact_segment_mut(void);
void loop_world_invoke_2da8(BldState *bs, u8 v, u8 cell);
/* 0800:32B3 load tail (0800:3399..34C7): 207F:104E(cursor high byte) then
 * for the 3x3 cell-table block [53D0]:0x30+si != 0 call 2DA8(cellByte,
 * 3*row+col), 1DA8 (1886 shadow), 1314(cursor) codes/prop window, and the
 * 32B3 tail 4621 restore when D346==0 && [3988]==2.  Returns 1. */
int loop_world_refresh_after_load(BldState *bs, GameState *gs);

/* --- M2.2 world paint (HARNESS wiring of the verified render chain) ---
 * loop_world_render_init stages one 64K 1DE9 MapWindow for the loaded map:
 * static EXE image when original/exe/UNBTECH.exe is readable, raw MTP tile
 * bytes at 0x101D, the 0800:50C8 dither from the new-game runtime, 104E(w),
 * the 2DA8 ramp at 0x664 (+header origin) and the 1886 shadow; it also loads
 * BTTLTECH.ICN into the A400 atlas.  Returns 1 when ready.
 * loop_world_paint runs 1314 -> 18EF -> 06C3/245C/24D7 -> chunky into g_fb
 * (re-running the exact 32B3/3D40 104E+2DA8+1886 block refresh when the
 * cursor block window changes) and returns 1 when it painted.  loop_world_paint_overlay inserts the 0800:051B/2A93 sprite
 * overlay (M2.3b) before the commit; the left EGA panel is M2.3a and the
 * palette loader remains OPEN. */
int loop_world_render_init(void);
int loop_world_paint(void);
/* Same chain with the 0800:051B/2A93 sprite overlay painted into AC00
 * between 18EF and 06C3 (bs = session BldState; NULL = base map only).
 * MECHSHAP.CMP must be loaded (loop_world_render_init does when present). */
int loop_world_paint_overlay(BldState *bs);
u32 loop_world_paint_frames(void);

/* --- M2.3a left EGA panel + persistent window 4 -----------------------
 * loop_world_panel_draw runs 0800:4CAC (window 3 frame/clear, BDC, party
 * rows, C-Bills, window 4 frame) over g_fb columns 0..103 and repaints the
 * persistent window-4 interior from WorldPanel state.  clear = the
 * 4CAC [bp+6] argument.  loop_world_panel_set_o15 stages one decoded ANM
 * frame as window-4 content (mid-animation); loop_world_panel_clear_o15 is
 * the 1E56:0388 clear at 0800:4DC7 / the 0800:48B7 O15 tail.
 * loop_world_paint_full = overlay paint (map+sprites, cols 104..319)
 * followed by the panel, so the map repaint never wipes the left panel. */
int loop_world_panel_draw(GameState *gs, const BldState *bs, int clear);
int loop_world_panel_set_o15(const u8 frame[ANM_FRAME_BYTES]);
void loop_world_panel_clear_o15(void);
void loop_world_panel_reset(void);
const WorldPanel *loop_world_panel(void);
WorldPanel *loop_world_panel_mut(void);
int loop_world_paint_full(void);

/* --- M2.3c world animation (HARNESS accessors for tests) -------------
 * loop_world_anim_step is the per-spin 0800:240B/24C2 step phase_render
 * runs; these accessors expose the live A400 page, the 240B phase word
 * (w5800) and the 57FE spin counter without changing any pinned frame. */
const u8 *loop_world_a400_plane(int plane);
u16 loop_world_anim_phase(void);
u8 loop_world_anim_spin(void);

/* `--render-world MAP1 --out FILE.ppm`: load, stage the exact 0800:4DC7
 * fresh-new-game vector (seed 04 03 02 dither, party/credits, cursor
 * 0xC45/0xC019), paint the MAP1 frame (with the 051B/2A93 overlay) and the
 * left EGA panel, and write it.  The output is the same frame as
 * loop_world_paint_full after loop_new_game(): full-frame FNV 96CB3402
 * (map-only DE4150AE, overlay 89554320), left panel 7DF2D70B. */
int loop_render_world_cli(const char *map_name, const char *out_path);

/* Drive one key through phase_dispatch exactly like phase_input would
 * (HARNESS key injection for tests; no platform needed). */
void loop_dispatch_key(int key);

/* Combat plan selector (L-AI-1; HARNESS staging, not ported behavior).
 * phase_combat defaults to LOOP_COMBAT_PLAN_SCRIPTED: the legacy staged
 * BattleOrder plan through battle_run_round, so every existing caller and
 * pin is byte-identical. LOOP_COMBAT_PLAN_AI selects the verified
 * 183B:000A autonomous shape: formation/slot positions, then per round
 * battle_run_round_ai (1631:03AB plan -> 193B paths -> 1AE8:000C executor)
 * followed by the 183B:0CDB..0ED2 remainder-rout check, terminating on
 * combat_active [014A], a wiped side, rout, or the harness 64-round cap. */
typedef enum {
    LOOP_COMBAT_PLAN_SCRIPTED = 0, /* default: staged BattleOrder script */
    LOOP_COMBAT_PLAN_AI = 1        /* 03AB/193B/1AE8 autonomous plan */
} LoopCombatPlan;

void loop_set_combat_plan(LoopCombatPlan plan);
LoopCombatPlan loop_combat_plan(void);

/* Packed 0800 coordinate word pair (base-128 X/Y, e.g. 0x0215/0xC035
 * from a GAME5 save cursor). */
typedef struct {
    u16 x;
    u16 y;
} LoopCombatPos;

/* HARNESS staging (not ported behavior): explicit packed start positions
 * for the four party mechs (units 0-3) and four enemy mechs (units 12-15).
 * Read by AI plan mode only; entries for unoccupied slots are ignored.
 * NULL clears back to the formation defaults. */
void loop_stage_combat_positions(const LoopCombatPos party[4],
                                 const LoopCombatPos enemy[4]);

/* HARNESS staging (not ported behavior): host-provided [1DE9] map segment
 * image for phase_combat. The original 183B:000A(0) runs on the already
 * live world-renderer map segment (it loads none); C cannot rebuild that
 * segment from the decoded world state, so tests/replays stage the raw
 * image here. segment_len bytes of segment are copied into b.map.raw
 * (raw_len), the property window at segment+0x7AD into b.map.props with
 * length window_len (0 keeps the 0x800 open-map length), and gate into
 * b.map.gate. b.map.base stays 0: arg-0 183B:000A calls neither 207F:1314
 * nor 207F:1DF8; the spawner 0DAB:0D3D, 183B:28DB and 1631:1BFE do. NULL
 * clears back to the open-map default (raw_len 0, len 0x800, gate 1,
 * props 0). Lengths above BATTLE_MAP_RAW_MAX/BATTLE_MAP_MAX are clamped. */
typedef struct {
    u8 segment[BATTLE_MAP_RAW_MAX]; /* [1DE9] segment image */
    u16 segment_len;               /* valid bytes (<= 0x3000) */
    u16 window_len;                /* b.map.len; 0 -> 0x800 */
    u8 gate;                       /* b.map.gate (0150 threshold) */
} LoopCombatMap;

void loop_stage_combat_map(const LoopCombatMap *map);

/* HARNESS staging (not ported behavior): 16 Path A unit/pilot records in
 * the C614 layout (stride BATTLE_INFANTRY_STRIDE) copied into the battle
 * state after setup; the wrap-up Tech holder and Path A damage read them.
 * NULL clears. */
void loop_stage_combat_records(
    const u8 records[BATTLE_INFANTRY_RECORDS][BATTLE_INFANTRY_STRIDE]);

/* HARNESS staging (not ported behavior): traitor state for the 183B:08A0
 * gate (combat_active != 0 && D333 != 0 && 374A != 0 -> 0CA1 cleanup after a
 * round). d331 = C614 record index, d332 = armed latch, d333 = cleanup latch,
 * w374a = [55FE]:374A gate word. NULL clears back to all zero. */
typedef struct {
    u8 d331;
    u8 d332;
    u8 d333;
    u16 w374a;
} LoopCombatTraitor;

void loop_stage_combat_traitor(const LoopCombatTraitor *t);

/* HARNESS staging (not ported behavior): optional patch callback invoked once
 * on the BattleState after all setup staging (story/records/map/positions/
 * D330/D335/traitor) and before the first round. Tests use it to mirror
 * runtime arrays the C subset does not produce (393C/3954 markers, C1-spawner
 * enemy infantry units, 4072 owned-status words). NULL clears. */
typedef void (*LoopCombatSetupCb)(BattleState *b, void *user);
void loop_stage_combat_setup_cb(LoopCombatSetupCb cb, void *user);

/* HARNESS staging (not ported behavior): request sink for the victory-tail
 * heal. 183B:127B sums 10*C615-C623 over occupied C614 records 0..7 and, when
 * nonzero, calls 1431:000A(0) at 183B:12B4. The C subset never cross-calls the
 * BLD hospital; it invokes this callback (level 0) when staged, and always
 * records the request in loop_combat_result(). NULL clears. */
typedef void (*BattleHealCb)(u8 level, void *user);
void loop_stage_combat_heal_cb(BattleHealCb cb, void *user);

/* Combat phase (harness-gated: returns immediately unless
 * g.encounter_pending is set, the latch the timer-block encounter roll
 * 0800:0287..02B5 raises; loop_run runs it BEFORE phase_economy to match
 * that synchronous 183B:000A(0) call site). When set: builds a
 * BattleState via battle_setup_story from the staged story bytes, copies
 * g.credits into b.credits (D370 shared memory), stages D330 from
 * g.rng_mask and D335 from g.cooldown_a, and runs either the
 * staged scripted orders (default all HOLD; legacy) or the AI plan
 * (LoopCombatPlan). After each round the 183B:08A0 traitor gate
 * (combat_active && D333 && 374A) runs the verified 0CA1 cleanup subset.
 * Then the outcome:
 *   fled -> ELUDE (wrap-up no-op, no tail; live E4);
 *   combat_active == 0 -> PARTY_WIPE ([014A]==0 finish): no wrap-up, no
 *     victory tail, party_wipe latched; the natural/arena drivers clear
 *     [014A] and loop_run runs the 0800:0496 death prompt/restart
 *     (loop_combat_death_restart) after the synchronous call stack returns;
 *   else VICTORY -> battle_wrap_up (A7 pool/min-need repair + Tech
 *     salvage; live-verified), then the verified 183B:1251 tail subset:
 *     0DAB:094B pocket loot, D335=0, missing-HP sum and its 1431:000A(0)
 *     request (callback; sum nonzero only).
 * Writes RNG + credits back (D330 only when the traitor cleanup changed it;
 * D335 always mirrors the final BattleState byte). Clears the latch. The
 * last battle, its start state, rounds and shots are kept for HARNESS audit.
 * Original: fn183B_000A (combat init) + 1000:458C (combat loop shape);
 * trigger latch 0800:0287..02B5. */
void phase_combat(void);

/* HARNESS staging for phase_combat (not ported behavior): copy 8 story
 * slots (stride bytes each; only the first BATTLE_STORY_STRIDE bytes per
 * slot are kept) / the 24 scripted orders. Pass NULL to clear back to
 * unstaged (empty story / all HOLD). Story + orders persist across
 * phase_combat calls until restaged. */
void loop_stage_combat_story(const u8 *story, size_t stride);
void loop_stage_combat_orders(const BattleOrder orders[BATTLE_UNITS]);

/* HARNESS audit of the last phase_combat run (not ported behavior):
 * the final battle state, the battle state at loop start (after
 * setup/positions, before the first round), rounds executed and shots
 * fired (0 when no run happened yet). */
const BattleState *loop_combat_last(void);
const BattleState *loop_combat_start(void);
int loop_combat_rounds(void);
int loop_combat_shots(void);

/* HARNESS audit of the last phase_combat post-combat state subset (not ported
 * behavior). d330/d331/d332/d333/d335 and w374a are the BattleState mirrors
 * staged from g.rng_mask / the traitor staging (d330 is only written by the
 * traitor cleanup 0x7F; ordinary victory leaves it). w014a is the combat
 * [014A] guard mirror (= BattleState.combat_active; g.w014A, the world-render
 * gate, is cleared only by the natural/arena drivers on a party wipe, as the
 * original battle does when the party dies; the staged HARNESS path keeps it
 * for the prior pins). party_wipe latches the [014A]==0 finish;
 * credits is the final D370 word; heal_sum/heal_request record the
 * 183B:127B sum and its 1431:000A(0) request; loot is the 0DAB:094B audit. */
typedef struct {
    u8 d330;
    u8 d331;
    u8 d332;
    u8 d333;
    u8 d335;
    u16 w374a;
    u16 w014a;
    u8 party_wipe;
    u32 credits;
    s16 heal_sum;
    u8 heal_request;
    BattleLootResult loot;
    /* M3.3a victory-tail ordering: 04F9 salvage before the 1251 tail. */
    u8 salvage_gate;      /* 183B:117C 4-bit gate mask */
    u8 salvage_ran;       /* gate passed, 04F9 body entered */
    BattleSalvageResult salvage;
    u8 loot_swap_ran;     /* 094B swap tail after the cash pass */
    BattleLootSwapResult loot_swap;
} LoopCombatResult;

const LoopCombatResult *loop_combat_result(void);

/* --- M3.1 natural encounters + spawner integration -------------------
 * phase_combat has two sources. LOOP_COMBAT_SOURCE_STAGED (default) is the
 * HARNESS path above: caller-staged story/records/map/orders, byte-identical
 * to all prior groups. LOOP_COMBAT_SOURCE_NATURAL is the 183B:000A(0)
 * normal encounter subset: it reads the persistent new-game BldState
 * (s_game_bld: party story 0..3 at aC724, C614 records, C620, D55E, 409A,
 * D330/D331/D332/D333/D335/374A), stages the battle from the live cursor,
 * calls the 0DAB:0D3D spawner, runs the 183B:28DB setup scan/path trace, and
 * runs the 0x458C round loop with the AI plan. On return it mirrors the
 * combat arrays back into the persistent state, runs the 183B:141A epilogue
 * (4024/4056 restored from D390/D392, 397C/396C=FF, 40AA=0x10) and restores
 * the world cursor. loop_run selects NATURAL; selftests that need the
 * legacy pins keep STAGED (or set NATURAL explicitly).
 *
 * HARNESS/OPEN in the natural subset: the interactive menus, message text and
 * animation calls of 183B:000A are replaced by the AI plan.  The record views
 * 400C/403E/4072 are modelled as BLD_REC_X/Y/ACTIVE over the unified
 * 4004/4036/406A arrays (bld.h) and the 24-slot 409A/D55E/40A2 arrays are
 * mirrored both ways; 40A2 has no decoded consumer (OPEN). 27C9 prop-overlay
 * call sites stay with the combat presentation. */
typedef enum {
    LOOP_COMBAT_SOURCE_STAGED = 0,
    LOOP_COMBAT_SOURCE_NATURAL = 1
} LoopCombatSource;

void loop_set_combat_source(LoopCombatSource source);
LoopCombatSource loop_combat_source(void);

typedef struct {
    int ran;          /* staging executed */
    int spawn;        /* 0DAB:0D3D called (natural) vs arena scene */
    int scene_arg;    /* 183B:000A argument (arena 1/2) */
    int engaged;      /* battle entered (natural: 28DB nonzero) */
    int active_ext;   /* any active slot 12..23 with X/Y != FFFF */
    int scan_28db;    /* 183B:28DB return (natural only) */
    u32 spawn_draws;  /* 0DAB:0D3D raw draws */
    u32 spawn_rejections;
    u8 spawn_rng_end[3];
    u16 record_mask;
    u16 story_mask;
    u32 active_mask;
    u16 x[BATTLE_UNITS];
    u16 y[BATTLE_UNITS];
    u8 selector[4];
    int cap_hit;
    int saved_positions; /* 183B:0062 position save ran (arg 0 only) */
    int forced_engaged;  /* 183B:047C arg != 0 forces [bp-0Ah] = 1 */
    int render_map;      /* 183B:04E6 arg == 2: 1314/18EF/0E4B/06C3 ran */
    int invasion_prompt; /* 183B:04BE [5474]:3772 != 0 text/keywait */
    int rounds;
    int shots;
    int party_wipe;
    u32 credits;
    u8 d330, d331, d332, d333, d335;
    u16 w374a;
    u16 cursor_x, cursor_y; /* restored world cursor */
} LoopNaturalResult;

const LoopNaturalResult *loop_natural_result(void);

/* HARNESS staging of the persistent new-game BldState used by the natural
 * encounter path (not ported behavior): copies bs into s_game_bld and marks
 * it valid; NULL clears it. Returns 1 when staged, 0 when cleared. The
 * natural path reads party story/records/C620/D55E/409A/D330.. from it and
 * mirrors the combat results back. loop_natural_bld returns the staged state
 * or NULL. */
int loop_stage_natural_bld(const BldState *bs);
const BldState *loop_natural_bld(void);

/* Run one arena/mission scene (183B:000A arg 1/2): no spawner, story slots
 * 0..7 and C614 records come from the active BLD session (or the persistent
 * new-game state when none is staged), the battle runs with the AI plan and
 * the result is mirrored back. Returns 1 when a battle ran. rng advances. */
int loop_combat_arena(int arg, u8 rng[3]);
const LoopNaturalResult *loop_arena_result(void);

/* HARNESS out-of-band story writeback (not ported behavior; 183B:141A
 * epilogue is the state-restore shape): writes 8 final story slots of stride
 * bytes each from the staged s_combat_story snapshot, then applies the final
 * BattleState per verified mapping for story slots occupied at staging
 * (byte0 != 0 && != 0xFF): story 0..3 <- units 0..3, story 4..7 <- units
 * 12..15; byte0 = story_byte0 (0xFF when killed), +0x11..+0x1B armor,
 * +0x1C..+0x23 structure, +0x24..+0x27 actuators, +0x33..+0x55 crit slots,
 * +0x27..+0x32 ammo stages (written after actuators: the +0x27 overlap is
 * the code-verified ammo base C74B, actuator +0x27 is unverified). The staged
 * snapshot itself is never mutated. Caller owns 8*stride bytes; only the
 * first min(stride, BATTLE_STORY_STRIDE) bytes of each slot are written. */
void loop_combat_story_out(u8 *story, size_t stride);

/* --- Death prompt + new-game restart (L-AI-3b1; HARNESS text/key UI) ---
 * Original: the inline block in fn0800_0000 at 0800:0467..051B and
 * fn0800_4DC7 (0800:4DC7).
 *
 * Gate (0800:0496): [014A]==0 || [01A8]!=0. [014A] is GameState.w014A;
 * [01A8] is the UI descriptor word [56B6]:01A8 = BldState.menu_sel[0x11]
 * (also written by 1CD3 case 0x0B and 135D:0515), not a separate field.
 * When [014A]==0 the original first prints C614[0]==0xFF ? DS:0xF1
 * "Jason" : DS:0xF7 "Rex", then DS:0xFB " has died.  You cannot finish
 * the game without him.", then always prints DS:0x12F "Do you want to
 * play again?" and calls 0800:1A13(1) (Yes/No, entry default Yes).
 * Yes -> 0800:4DC7 restart; No -> [0152]=1. The outer loop continues iff
 * [0152]==0.
 *
 * The callback models the blocking text/key UI (HARNESS): it receives
 * party_wipe ([014A]==0, i.e. the death text was shown), name ("Jason" /
 * "Rex", NULL when party_wipe==0) and user, and returns nonzero for Yes.
 * NULL callback = default Yes (the 1A13(1) entry default). */
typedef int (*LoopDeathPromptCb)(int party_wipe, const char *name, void *user);

typedef enum {
    LOOP_DEATH_SKIP = 0,     /* gate closed: [014A]!=0 && [01A8]==0 */
    LOOP_DEATH_CONTINUE = 1, /* answered Yes (restart ran) or [0152]==0 */
    LOOP_DEATH_EXIT = 2      /* answered No or [0152] already set: loop exits */
} LoopDeathPromptResult;

LoopDeathPromptResult loop_death_prompt(GameState *gs, BldState *bs,
                                        LoopDeathPromptCb cb, void *user);

/* 0800:4DC7 new-game restart pre-2DA8 part (bs may be NULL: the
 * BldState-backed writes are skipped, while the GameState writes and the
 * 8 RNG draws always run). [0152] is NOT touched. The 8 draws use the
 * shared 207F:0BC0 roller from gs->rng_s0..2: for i=0..3, k in {0,0xC}:
 * draw; if (draw & 1) D55E[i+k] = 0x92 (exactly 8 draws). Presentation
 * UI calls (2FDC(6)/1FBE/4CAC(1)/0388/104E(0xCC)/1DA8/1314/18EF) are
 * HARNESS/presentation and not modeled; the 2DA8(4,1) tail and the
 * 051B projection (8 NPC stock draws + map staging + unit
 * projection) are modeled by loop_new_game_map and run in the full
 * 4DC7 restart (loop_restart_new_game_full). */
void loop_restart_new_game(GameState *gs, BldState *bs);

/* Full 0800:4DC7 restart (M3.3c): the pre-2DA8 part (loop_restart_new_game,
 * 8 inline draws) followed by the 2DA8(4,1) tail + 051B projection
 * (loop_new_game_map, 8 NPC stock draws + map staging + unit
 * projection) against the loaded world map/runtime when available.
 * Used by the death prompt Yes path; the startup composition keeps its
 * exact 273-draw pin via loop_new_game_state (loop_new_game_restart +
 * loop_new_game_map + entry draw). Missing map/runtime (or NULL bs)
 * skips the tail and the projection (guard); the pre-vector part
 * always runs. */
int loop_restart_new_game_full(GameState *gs, BldState *bs);

/* --- New-game startup (slice 1A): exact MAP1 cold-boot state ---
 * The original cold boot is 0D27 main -> 0800:50C8 (title/save prompt):
 *  - 0800:50C8 first fills the 256-byte dither table at 1DE9:9FB with 256
 *    raw 207F:0BC0 draws;
 *  - then 0800:4DC7 (new game/restart state) which calls 0800:2DA8(4,1):
 *    load MAP1 into the runtime segments, [0150]=0x55, D346=0, the
 *    1DE9:664 block-grid ramp 0x90.. and eight NPC stock rows (one raw
 *    draw each);
 *  - then 0800:0000 entry calls 0800:48B7(0x0F,0), which takes one more raw
 *    draw before its ANM presentation (the presentation itself is the
 *    render/HARNESS side, not modeled).
 * With the DS image seed 04 03 02 the whole startup therefore takes exactly
 * 273 draws (256 + 8 + 8 + 1) and ends in state AA 81 50. Verified against
 * reko/segments/UNBTECH_0800.asm (50C8, 4DC7, 2DA8, 48B7) and the live
 * audit; the per-phase end states are recorded in LoopWorldRuntime. */
#define LOOP_WORLD_DITHER_BYTES 256
#define LOOP_WORLD_BLOCK_GRID 64
#define LOOP_WORLD_UNITS 8

typedef struct {
    /* 0800:50C8: 1DE9:9FB..AFA, 256 raw draws. MAP1 cold boot FNV-1a-32
     * 0xC4701A84, first 16 bytes 04 8D 58 90 B0 28 F5 B8 D9 E7 65 9F 15 3E
     * F7 AB. */
    u8 dither[LOOP_WORLD_DITHER_BYTES];
    /* 0800:2DA8 block-grid ramp at 1DE9:664 (row*8+col, 0x90 incrementing;
     * MAP1 64x64 fills all 64 entries 0x90..0xCF). base = 0x664 plus the
     * header-derived offset ((header[2]<<3)+header[1], 0 on shipped maps). */
    u8 block_grid[LOOP_WORLD_BLOCK_GRID];
    u16 block_grid_base;
    int block_grid_len;
    /* 0800:051B icon screen offsets ([2AE]/[2BE], indexed by occupied unit
     * order). They are screen coordinates, not map formation deltas; unit0 =
     * 0xD0/0x60. */
    u16 disp_x[LOOP_WORLD_UNITS];
    u16 disp_y[LOOP_WORLD_UNITS];
    u16 unit_count;       /* [5390]:006A, occupied C614 records */
    u32 rng_draws;        /* modeled startup draws: 273 on MAP1 */
    /* Per-phase roller end states (audit; exact values pinned in the test):
     * after the dither fill, after 4DC7, after 2DA8, after 48B7. */
    u8 rng_after_dither[3];
    u8 rng_after_restart[3];
    u8 rng_after_map[3];
    u8 rng_end[3];
} LoopWorldRuntime;

/* --- Split cold-boot phases (M1.2 title/prompt driver) ---
 * loop_new_game_state composes these in exactly this order, so interleaving
 * the original title/prompt presentation between them cannot change state or
 * RNG: seed (zero + DS 04 03 02), dither (0800:50C8, 256 draws), restart
 * (0800:4DC7, 8 draws), map (0800:2DA8(4,1) tail + 051B, 8 draws on MAP1),
 * entry draw (0800:48B7(0x0F) one draw; the ANM presentation is the
 * startup/M1.2 player). rt->rng_draws accumulates the total and each phase
 * stores its end-state snapshot. The caller zeroes rt before the dither
 * phase (loop_new_game_state does; startup_init does). */
int loop_new_game_seed(GameState *gs, BldState *bs);
int loop_new_game_dither(GameState *gs, LoopWorldRuntime *rt);
int loop_new_game_restart(GameState *gs, BldState *bs, LoopWorldRuntime *rt);
int loop_new_game_map(GameState *gs, BldState *bs, const WorldMap *m,
                      LoopWorldRuntime *rt);
int loop_new_game_entry_draw(GameState *gs, LoopWorldRuntime *rt,
                             u16 *out_draw);

/* Explicit-state new-game init (not touching the global g or the world
 * session): zero gs, reset bs, seed gs->rng from the DS image 04 03 02, then
 * run the cold-boot sequence above against map m. Fills the stock rows in
 * bs (pos_rec = D390 rows, pos_save_x/y = 4024/4056, pos_397c = FF,
 * pos_40aa = 0x10), the 051B projection (party records at 400C/403E/4072 =
 * pos_4004/4036/406a indices 4..11; story slots at 0..3, none on a new
 * game), and rt. Returns 1 on success, 0 on NULL arguments. */
int loop_new_game_state(GameState *gs, BldState *bs, const WorldMap *m,
                        LoopWorldRuntime *rt);

/* App startup: load MAP1 through loop_world_load, run loop_new_game_state
 * on the global g + the persistent game BldState + the session runtime, and
 * stage the single world unit on the exact 0800:051B party position
 * (400C/403E/4072) with cursor A44B/A44D = 0xC45/0xC019 (MAP1 tile 34,12).
 * w014A ends 1. Returns 1 on success, 0 when MAP1 cannot be loaded. */
int loop_new_game(void);

/* Publish a staged new game to the main loop: copy rt into the session
 * runtime, mark the persistent new-game BldState valid and stage the single
 * world unit on the 0800:051B party position (400C/403E/4072) with cursor
 * A44B/A44D from the state. Called by loop_new_game and by the startup
 * driver after O15. Returns 0 on NULL rt. */
int loop_new_game_stage_unit(const LoopWorldRuntime *rt);

/* Global loop state accessors for the startup driver (M1.2). loop_game_state
 * is &g (what loop_run uses); loop_new_game_bld_mut is the persistent
 * new-game BldState storage (validity is published only by
 * loop_new_game_stage_unit). */
GameState *loop_game_state(void);
BldState *loop_new_game_bld_mut(void);

/* 1 after a successful loop_new_game, 0 before/after loop_world_unload. */
int loop_new_game_active(void);

/* The persistent new-game BldState (C614 records, story slots, D30C,
 * credits mirror, cursor, ...) or NULL when no new game is active. It is
 * deliberately separate from the staged BLD session state; carrying it into
 * a BLD session on building entry is OPEN (the later Training slice). */
const BldState *loop_new_game_bld(void);

/* The MAP1 runtime tables of the staged new game (zeroed before staging).
 * The same fields are produced as an explicit output by
 * loop_new_game_state. */
LoopWorldRuntime *loop_world_runtime(void);

/* The main loop proper: init state, run phases until w0152 or quit.
 * Original: fn0800_0000 (init via fn207F_2FDC(0x30) + fn0800_48B7(0x0F)). */
void loop_run(void);
/* 0800 main-loop idle gating helper (HARNESS-exposed for unit tests; also
 * used by loop_run). `counter` is the original [bp-0x1A] word: after each
 * active spin loop_run reloads it to LOOP_MAINLOOP_IDLE_RELOAD (0x0A).
 * With no key input, returns 1 only when the post-decrement counter is
 * negative -> 11 no-key retraces between active spins (one full retrace
 * each via fn1F3D:0006(1)); any input returns 1 immediately without
 * touching the counter. */
#define LOOP_MAINLOOP_IDLE_RELOAD 0x0A
int loop_idle_spin_step(int *counter, int had_input);

/* HARNESS: single RNG draw for --selftest (the timer/economy roller body).
 * rng_draw_from draws from an explicit GameState's 207F:0BC0 state (the
 * restart subset uses it); rng_draw is the &g convenience the game uses. */
u16 rng_draw_from(GameState *st);
u16 rng_draw(void);

/* --- M3.1 natural encounter roll (0800:0287..02B5) -------------------
 * loop_encounter_gate is the pure gate: ((draw & (s16)bD330) == 0) &&
 * bD310 != 0 && bD346 == 0. The mask byte is sign-extended exactly like
 * the ASM cbw, but the roller returns AH=0, so only the low 8 bits can
 * match. loop_encounter_roll consumes exactly one 19FC:0BC0 draw
 * (unconditionally, before the gates) and returns 1 when the encounter
 * fires; draw_out (optional) receives the raw draw. Neither function
 * touches the game state. */
int loop_encounter_gate(const GameState *gs, u16 draw);
int loop_encounter_roll(GameState *gs, u16 *draw_out);

/* --- M3.3a combat aftermath wiring + battle presentation bridge ----
 * The 183B finish epilogue order (docs/combat-system.md 20.3d/20.3f):
 *   victory 1081 presentation -> 117C..124C 04F9 salvage gate/body ->
 *   1251 tail (0DAB:094B pocket loot -> 094B swap tail -> D335=0 ->
 *   127B heal sum -> 1431:000A(0) request) -> 12E2 -> 141A restore;
 *   elude 12BF (no tail);
 *   party wipe ([014A]==0) -> 12BF no print -> 12E2 -> 141A.
 * phase_combat records the outcome and, on party wipe, latches the death
 * prompt (the 0800:0496 inline block runs in the main loop, not inside
 * 183B). loop_combat_death_restart below runs that block:
 *   gate [014A]==0 || [01A8]!=0; death text only when [014A]==0;
 *   Yes -> 0800:4DC7 restart; No -> [0152]=1 (loop exits).
 * loop_run calls it once the BLD session (if any) has returned. */

/* HARNESS staging for the 0DAB:04F9 Yes/No prompts and the 0FDC:15E6 swap
 * menu. NULL = No / cancel (deterministic defaults). */
void loop_stage_combat_salvage_cb(BattleSalvageCb cb, void *user);
void loop_stage_combat_swap_cb(BattleSwapCb cb, void *user);

typedef enum {
    LOOP_BATTLE_MSG_NONE = 0,
    LOOP_BATTLE_MSG_SETUP,
    LOOP_BATTLE_MSG_ROUND,
    LOOP_BATTLE_MSG_HIT,
    LOOP_BATTLE_MSG_MISS,
    LOOP_BATTLE_MSG_KILL,
    LOOP_BATTLE_MSG_VICTORY,
    LOOP_BATTLE_MSG_ELUDE,
    LOOP_BATTLE_MSG_WIPE
} LoopBattleMessage;

/* Presentation sink (HARNESS/SDL): called at setup, once per round and on
 * the outcome. NULL (default) keeps the battle engine headless with no
 * rendering and no RNG/state effect. text is a static string or NULL. */
typedef void (*LoopBattlePresentFn)(const BattleState *b, int message,
                                    const char *text, void *user);
void loop_set_battle_present_cb(LoopBattlePresentFn cb, void *user);

/* HARNESS capture: when set, the live presentation sink writes the battle
 * frame to this PPM path on every presented frame (last frame wins). NULL
 * disables. Used by --battle-shot for real-play screenshots. */
void loop_set_battle_shot_path(const char *path);

/* Draw one battle frame into g_fb: map region from the battle 1DE9 segment
 * (world segment tail + battle raw when available), unit sprites at
 * (rel & 0x7F) * 8 from the staged 409A ids through the MECHSHAP 0377
 * blitter, and the left panel (unit/target status bars + message text).
 * Deterministic, no RNG. Returns 1 when drawn. */
int loop_battle_view_draw(const BattleState *b, int message, const char *text);

typedef struct {
    unsigned frames;
    unsigned units_drawn;
    u32 last_fnv;       /* whole 320x200 framebuffer */
    u32 panel_fnv;      /* left panel only (x < 104): data-independent pin */
    u32 hud_fnv;        /* exact HUD text bytes emitted (data-independent) */
    int last_message;
    int panel_unit;
    u8 panel_armor;     /* 0..14 bar value */
    u8 panel_structure;
    u8 panel_heat;
    /* Exact combat window geometry from the pinned 1E56 descriptor table
     * (window id 4 = unit display, id 3 = menu/messages), in pixels. */
    u16 win_unit_x, win_unit_y, win_unit_w, win_unit_h;
    u16 win_menu_x, win_menu_y, win_menu_w, win_menu_h;
    int hud_windows;    /* exact descriptors selected this frame */
    int hud_menu_items; /* 10 for party mech slots 0..3, else 8 */
    int hud_menu_sel;   /* highlighted row (HARNESS default) */
    int fx_sprite;      /* fire-FX descriptor id for the last shot or -1 */
} LoopBattleViewAudit;

const LoopBattleViewAudit *loop_battle_view_audit(void);
void loop_battle_view_reset(void);

typedef struct {
    int prompted;      /* the 0800:0496 gate opened */
    int yes;           /* player answer (default Yes) */
    int restarted;     /* Yes -> 0800:4DC7 ran */
    int exited;        /* No -> [0152]=1 */
    int world_reset;   /* live world render/UI state re-derived */
    u8 rng_end[3];
} LoopCombatDeathAudit;

/* 1 while the last phase_combat run ended in a party wipe and the death
 * prompt has not run yet. */
int loop_combat_death_pending(void);
void loop_combat_aftermath_reset(void);

/* Run the death prompt for a pending party wipe (no-op with prompted=0 when
 * nothing is pending). cb is the HARNESS text/key UI (NULL = Yes). On Yes the
 * 0800:4DC7 restart runs and the live world render state is invalidated so
 * the next paint rebuilds around the new cursor; on No [0152] is set. */
LoopCombatDeathAudit loop_combat_death_restart(GameState *gs, BldState *bs,
                                               LoopDeathPromptCb cb,
                                               void *user);

/* HARNESS: scripted answer for the death prompt inside loop_run (real play
 * uses the Yes/No key UI). NULL restores the key UI. */
void loop_set_death_prompt_cb(LoopDeathPromptCb cb, void *user);

/* --- M5.3a in-game SPACE action menu + Load/Save menus (0800:2C50/32B3/35D3)
 * Incremental live/HARNESS state machine (the original routines block in
 * 1E56:0B5E and 1F3D:0259; C drives the same windows/strings/menu records
 * from loop_dispatch_key so loop_run never deadlocks).
 *
 * 0800:2C50 action menu: SPACE opens window 1 with frame id 1 and menu 1.
 *   fresh/no party: window1 top=0x0D height=7, menu1 rows=7 (7 rows):
 *     0 Return to game, 1 Change game settings, 2 Inspect Character,
 *     3 Heal Characters, 4 Load Game, 5 Save Game, 6 Show Overhead Map.
 *   any story slot 0..3 byte0 != 0xFF: top=0x0C height=8, rows=8 (8 rows):
 *     Return, Change, 2 Allocate men in 'Mechs, 3 Inspect, 4 Heal,
 *     5 Load, 6 Save, 7 Show.
 *   Strings are the exact DS chunks 0x51F/0x543/0x55B/0x592. Return closes;
 *   Load/Save transition to the 32B3/35D3 menus. M5.3b wires Change game
 *   settings (3BD0: main menu 0x21 + movement 0x27/speed 0x22/outtake 0x26
 *   submenus + quit 1A13(0)) and Heal Characters (0800:2D72 ->
 *   1431:000A(0) via bld_hospital_free). M5.3c wires Allocate (4D57) and
 *   Inspect Character (378D -> 0DAB:1AFE); Show Overhead Map (3D40) remains
 *   the close-clean HARNESS/OPEN row with action_unsupported=1.
 *
 * 0800:32B3 Load / 0800:35D3 Save: window 3 (1,0x0D,11x11), 0388 clear,
 * exact DS:0x5C7/0x673 string, menu 0x28 (y_off=1,width=11,rows=7,colour
 * 0x0E) at 0x2BCC0, NO 0004 frame, cursor (6,7). Up/Down wrap, Enter/Space
 * confirm+record+8 write back, other keys incl ESC ignored; row 6 Cancel
 * returns without key wait. Slot rows 0..5 patch Game1..Game6. Load success
 * runs saveload_load_slot_status + saveload_apply and refreshes the live
 * world render/cursor/panel state (MAP1 assumed per saveload.h). Load
 * failure UI: missing GameN -> DS:640 + GameN + DS:658, invalid save ->
 * DS:601, both key-wait then close (state unchanged; original 34D3 fix-ups
 * on invalid load stay HARNESS/U-SAVE-4); missing INFOCOM.CMP keeps the
 * menu open (M1.4 HARNESS boundary).
 * Save gates on D34E (state[0x42]) != 0 -> window 7 clear + frame 0 +
 * DS:0x6D2 map-room refusal, key wait (original 1F3D:086A
 * 50-retrace delay collapsed HARNESS). Normal save captures via
 * saveload_capture (retained raw body preserves unknown bytes), writes the
 * slot through saveload_save_slot; success has NO message/key wait (tail
 * repaint); failure clears window 3, sets fg 4 (2 on adapter 0), prints
 * DS:0x6AD and waits a key. No overwrite confirmation exists in 35D3. */
typedef enum {
    LOOP_MENU_NONE = 0,
    LOOP_MENU_ACTION,
    LOOP_MENU_LOAD,
    LOOP_MENU_SAVE,
    LOOP_MENU_MESSAGE,
    /* M5.3b (append-only): 0800:3BD0 main settings (menu 0x21), its three
     * submenus (0x27 movement / 0x22 combat speed / 0x26 outtakes), the
     * 0800:1A13(0) quit confirm, and the 0800:2D72 -> 1431:000A(0) heal
     * result screen (any key dismisses, then world repaint). */
    LOOP_MENU_SETTINGS,
    LOOP_MENU_SETTINGS_MOVE,
    LOOP_MENU_SETTINGS_SPEED,
    LOOP_MENU_SETTINGS_OUTTAKE,
    LOOP_MENU_QUIT,
    LOOP_MENU_HEAL,
    /* M5.3c (append-only): 0800:378D Inspect Character flow. */
    LOOP_MENU_INSPECT_PROMPT,     /* party 1A13(1) "inspect a 'Mech?" */
    LOOP_MENU_INSPECT_MECH,       /* 1467:0B98 menu 0x17 'Mech picker */
    LOOP_MENU_INSPECT_CHAR,       /* 1CD3:0D unit picker menu 0x17 */
    LOOP_MENU_INSPECT_CHAR_DETAIL,/* 378D character status screen, any key */
    LOOP_MENU_INSPECT_MECH_DETAIL,/* 0DAB:1AFE detail screen, any key */
    /* M5.3d (append-only): 0800:3D40 -> 0800:3FAE Show Overhead Map. */
    LOOP_MENU_OVERHEAD
} LoopMenuKind;

typedef enum {
    LOOP_MENU_MSG_NONE = 0,
    LOOP_MENU_MSG_LOAD_NOT_FOUND, /* DS:640 + GameN + DS:658 */
    LOOP_MENU_MSG_LOAD_INVALID,   /* DS:601 */
    LOOP_MENU_MSG_SAVE_FAILED,    /* DS:6AD (window3, fg 4/2) */
    LOOP_MENU_MSG_SAVE_MAP_ROOM,  /* DS:6D2 (window7, frame0) */
    LOOP_MENU_MSG_ALLOCATE_DANGER /* DS:0ACE window7/frame0 4D57 fail */
} LoopMenuMessage;

/* Current/last 0800:378D Inspect Character stage. */
typedef enum {
    LOOP_INSPECT_NONE = 0,
    LOOP_INSPECT_PROMPT,
    LOOP_INSPECT_MECH_LIST,
    LOOP_INSPECT_CHAR_ROSTER,
    LOOP_INSPECT_CHAR_DETAIL,
    LOOP_INSPECT_MECH_DETAIL
} LoopInspectStage;

#define LOOP_INSPECT_ARMS_MAX 35
#define LOOP_INSPECT_SKILLS 7
#define LOOP_INSPECT_ARMOR_LOCS 11

/* One armament row on the 0DAB:1AFE detail view (story props 0x33..0x55
 * whose raw&0x7F lands in 0x10..0x20; weapon name index = v-1). */
typedef struct {
    int prop_index;      /* 0x33..0x55 */
    u8 raw;              /* full story byte (bit7 = damaged/dim) */
    int weapon_id;       /* raw & 0x7F */
    const char *weapon;  /* DS:0x2ED8+0x11*(v-1) name (NULL if out-of-table) */
    const char *loc;     /* DS:0x12BF.. band label */
    u8 fg;               /* 0x0E / 0x01 CGA, or dim 0x08/0x02 if bit7 */
    int row;             /* screen row (starts at 6) */
} LoopInspectArm;

/* Data snapshot of the 0DAB:1AFE detail view (fields verified from asm;
 * screen geometry/background pixels are rendered into g_fb by loop.c). */
typedef struct {
    int valid;
    int slot;            /* story slot passed to 1AFE (arg<12; 0..7) */
    char name[32];       /* story +0x00 NUL-terminated mech name */
    int tons;            /* story +0x10 */
    int pilot_id;        /* units[story+0x79].byte0 or -1 */
    char pilot[24];      /* DS:0x1CA name or "" */
    int rider_id;        /* units[story+0x7A].byte0, -1 when None/unknown */
    char rider[24];      /* "None"/name or "" */
    int skill_bar_fill[3];   /* 3-C799, 2-C79A, 2-C79B */
    int skill_bar_count[3];  /* 3, 2, 2 */
    u8 story_skill[3];       /* story +0x75/+0x76/+0x77 raw */
    int arm_fill;            /* story+0x26 + count(prop==0x22) */
    int arm_count;
    LoopInspectArm arms[LOOP_INSPECT_ARMS_MAX];
    u8 actuator_nibble[4];   /* tested nibble 0..15 */
    u8 actuator_max[4];      /* max nibble 0..15 (legs 0xF) */
    int actuator_state[4];   /* 0 OK, 1 Hit, 2 Gone */
    u8 armor[LOOP_INSPECT_ARMOR_LOCS]; /* story +0x11..+0x1B */
    u8 aux[LOOP_INSPECT_ARMOR_LOCS];   /* story +0x1C..+0x23 via DS:1306 */
    int heat;                /* clamped 0..30 from BldState.heat[slot] */
    int bg_ok;               /* BTSTATS.CMP decode succeeded (data files) */
} LoopInspectDetail;

/* Data snapshot of the 0800:378D character status screen. */
typedef struct {
    int valid;
    int slot;                /* unit record slot 0..7 */
    int pilot_id;            /* units[slot].byte0 */
    char name[24];           /* pilot name (DS:0x1CA) */
    int weapon_id;           /* signed units[slot].+0x0B */
    char weapon[24];         /* DS:0x2ED8 + 0x11*id */
    int armor_type;          /* signed units[slot].+0x0D */
    char armor_name[24];     /* DS:0x4E8A[type] */
    int armor_cur;           /* signed units[slot].+0x0E */
    int armor_max;           /* DS:0x4DDB[type] */
    int armor_diff;          /* max - cur */
    int armor_status;        /* 0 type0/skipped, 1 uninjured, 2 lost all,
                              * 3 lost numeric */
    int health;              /* signed units[slot].+0x0F */
    int health_max;          /* signed units[slot].+0x01 */
    int health_tier;         /* health / health_max (0..10 text index) */
    char health_text[64];    /* DS:0x2E0C table string (leading space) */
    u8 skills[LOOP_INSPECT_SKILLS];         /* raw +4..+0A */
    int skill_level[LOOP_INSPECT_SKILLS];   /* 0..4, -1 OPEN/negative */
    const char *skill_name[LOOP_INSPECT_SKILLS]; /* DS:0x194 names */
    int medkit;              /* D450 != 0 ("MedKit" Yes/No) */
    int mapper;              /* D33D = state[0x31] != 0 */
    int field_surgery;       /* D451 != 0 */
    int traitor_tell;        /* D333 && D331 == slot */
    int delay_count;         /* 1F3D:086A calls */
} LoopInspectCharacter;

/* Last/active 0800:3BD0 submenu (main menu 0x21 + three submenus + quit). */
typedef enum {
    LOOP_SETTINGS_NONE = 0,
    LOOP_SETTINGS_MAIN,
    LOOP_SETTINGS_MOVE,
    LOOP_SETTINGS_SPEED,
    LOOP_SETTINGS_OUTTAKE,
    LOOP_SETTINGS_QUIT
} LoopSettingsKind;

/* 1431:000A(0) outcome classification for the SPACE heal audit. */
typedef enum {
    LOOP_HEAL_NONE = 0,
    LOOP_HEAL_COOLDOWN_WOUNDED,  /* D335 != 0 + DS:25A4 */
    LOOP_HEAL_COOLDOWN_NOBODY,   /* D335 != 0 + DS:25CF */
    LOOP_HEAL_NOBODY,            /* D335 == 0 + D325 == 0 + DS:2591 */
    LOOP_HEAL_TREATED            /* treatment window + dice + C623 clamp */
} LoopHealResult;

typedef struct {
    int active;                  /* kind != NONE */
    LoopMenuKind kind;
    LoopMenuMessage message;
    /* action menu (0800:2C50) */
    int action_party;            /* party gate (story slot 0..3 != FF) */
    int action_rows;             /* 7 fresh / 8 party */
    int action_result;           /* last confirmed raw row 0..7, -1 none */
    const char *action_name;     /* semantic name of action_result or NULL */
    int action_unsupported;      /* last action row was HARNESS/OPEN */
    /* load menu (0800:32B3) */
    int load_choice;             /* last confirmed row 0..6, -1 none */
    int load_attempts;
    int load_cancels;
    int load_ok;                 /* last slot load succeeded */
    int load_error;              /* SaveLoadStatus of last attempt (0=OK) */
    int load_slot;               /* last attempted slot 0..5, -1 none */
    char load_path[128];         /* retained session path after success */
    /* save menu (0800:35D3) */
    int save_choice;             /* last confirmed row 0..6, -1 none */
    int save_attempts;
    int save_cancels;
    int save_ok;                 /* last slot write succeeded */
    int save_failed;             /* last attempt failed/wrote nothing */
    int save_refused;            /* map-room gate refused (D34E != 0) */
    int save_slot;               /* last attempted slot 0..5, -1 none */
    char save_path[128];         /* resolved target path of last attempt */
    /* current/last menu window + record snapshot (live TextWindow/menu) */
    int window_id;               /* 1 action, 3 load/save, 7 map-room */
    int frame_id;                /* frame drawn: 1 action, 0 refusal, -1 none */
    int menu_id;                 /* 1 action, 0x28 load/save, -1 none */
    int selection;               /* live menu selection/confirmed row */
    u16 win_x, win_y, win_w, win_h;
    u16 win_cur_x, win_cur_y;
    u8 win_fg, win_bg;
    u16 menu_yoff, menu_width, menu_rows, menu_sel;
    u8 menu_colour;
    /* counters / last key (HARNESS audit) */
    int last_key;                /* normalized last consumed key */
    unsigned open_count;         /* menu sessions opened (all kinds) */
    unsigned action_menu_opens;
    unsigned load_menu_opens;
    unsigned save_menu_opens;
    unsigned message_opens;
    unsigned message_dismissed;
    unsigned key_count;          /* keys consumed by menus */
    unsigned move_count;         /* Up/Down moves */
    unsigned confirm_count;      /* Enter/Space confirms */
    unsigned ignored_count;      /* ignored keys (incl. ESC) */
    /* last message printable text (DS:6D2/601/6AD/640+GameN+658) */
    char message_text[96];
    /* --- M5.3b settings (0800:3BD0) + heal (0800:2D72/1431:000A(0)) ----- */
    LoopSettingsKind settings_kind; /* active/last settings screen */
    int settings_main_opens;
    int settings_move_opens;
    int settings_speed_opens;
    int settings_outtake_opens;
    int settings_quit_opens;
    int settings_choice;          /* last main menu row 0..4, 5 Cancel, -1 */
    int settings_move_choice;     /* last 0x27 row 0..2, -1 none */
    int settings_speed_choice;    /* last 0x22 row 0..5, -1 none */
    int settings_outtake_choice;  /* last 0x26 row 0..2, -1 none */
    int settings_moved;           /* movement submenu confirmed count */
    int settings_sound_toggles;   /* main row2 XOR [015C] count */
    int settings_cancelled;       /* main row5 Cancel count */
    int settings_quit_answer;     /* last 1A13(0) answer: -1 none,0 No,1 Yes */
    int settings_quit_confirmed;  /* Yes count ([0152]=1) */
    int settings_quit_cancelled;  /* No count ([0152]=0) */
    int settings_panel_draws;     /* 0800:4CAC(1) calls from speed/outtake */
    int settings_4cac_arg;        /* last 4CAC arg (1), -1 none */
    int settings_movement;        /* current [015A] = loop_world_repeat() */
    int settings_speed;           /* current [015E] 0..5 (init 2) */
    int settings_sound;           /* current audio_enabled() [015C] */
    int settings_outtake;         /* current D35B 0..2 */
    u16 settings_w0152_after;     /* g.w0152 after last quit confirm */
    int heal_calls;               /* 0800:2D72 -> 1431:000A(0) calls */
    LoopHealResult heal_result;   /* classification of last call */
    int heal_was_cooldown;        /* D335 was nonzero at entry */
    int heal_wounded_before;      /* D325/wounded state seen by helper */
    int heal_targets;             /* occupied non-full slots processed */
    int heal_hp_delta;            /* sum(C623 after - before) */
    int heal_rng_draws;           /* raw 207F:0BC0 draws in the helper */
    int heal_frames_waited;       /* BldLink frames_waited (50 delay) */
    int heal_key_timeouts;        /* BldLink key_timeouts */
    int heal_d335_after;          /* state[0x29] after helper */
    int heal_panel_draws;         /* 0800:4CAC(0) panels drawn by heal tail */
    int heal_4cac_arg;            /* last heal 4CAC arg (0), -1 none */
    int heal_dismissed;           /* any-key dismiss count for HEAL screen */
    char heal_text[192];          /* printable print stream (CR -> newline) */
    /* --- M5.3c allocate (0800:4D57) + inspect (0800:378D) ------------- */
    LoopInspectStage inspect_stage; /* current/last 378D stage */
    int allocate_calls;           /* Allocate row confirmed */
    int allocate_gate_checks;     /* 9-byte block-code scans */
    int allocate_gate_pass;       /* last scan: all bit7 clear */
    u8 allocate_gate_codes[9];    /* last [53C8]:0x7A4..0x7AC snapshot */
    int allocate_1467_0002_calls; /* bld_assign_1467_0002(0) calls */
    int allocate_1467_0002_arg;   /* last arg, -1 none */
    int allocate_4cac_calls;      /* 0800:4CAC(1) calls */
    int allocate_4cac_arg;        /* last 4CAC arg, -1 none */
    int allocate_clear_calls;     /* 1E56:0388 after 4CAC */
    int allocate_refusals;        /* gate-fail DS:0ACE branch count */
    int allocate_delays;          /* 1CD3:17EA 1F3D:086A delay count */
    int allocate_key_waits;       /* refusal message dismissed keys */
    int inspect_calls;            /* Inspect row confirmed (378D entry) */
    int inspect_prompt_opens;     /* party 1A13(1) prompt opens */
    int inspect_prompt_answer;    /* last answer -1 none/0 No/1 Yes */
    int inspect_prompt_yes;       /* Yes count */
    int inspect_prompt_no;        /* No count */
    int inspect_mech_opens;       /* 1467:0B98 'Mech roster opens */
    int inspect_mech_selected;    /* selected story slot 0..3, -1 none */
    int inspect_char_prompts;     /* "Examine which character?" opens */
    int inspect_char_roster_opens;/* 1CD3:0D unit picker opens */
    int inspect_char_selected;    /* selected unit slot 0..7, -1 none */
    int inspect_detail_opens;     /* 0DAB:1AFE detail opens */
    int inspect_char_detail_opens;/* 378D character screen opens */
    int inspect_key_waits;        /* detail-screen any-key dismiss count */
    int inspect_detail_dismissed; /* mech detail dismissed count */
    int inspect_char_dismissed;   /* char screen dismissed count */
    int inspect_delays;           /* 1F3D:086A counts in 378D */
    int inspect_4cac_calls;       /* 0800:4CAC(1) after mech detail */
    int inspect_4cac_arg;         /* last inspect 4CAC arg, -1 none */
    int inspect_clear_calls;      /* 1E56:0388 calls inside 378D */
    int inspect_traitor_tells;    /* DS:0x7FF unease line printed */
    int inspect_heat_zeroed;      /* nonzero heat cleared before detail */
    /* --- M5.3d Show Overhead Map (0800:3D40 -> 0800:3FAE) ---------------
     * HARNESS: timed blink redraws (1F3D:002F/0006/3938) collapse to one
     * 3FAE render per open/key; each render performs exactly one raw
     * 207F:0BC0 draw iff the 2x2 blink cursor is on-screen, colour = raw &
     * 0x0F (3FAE:4553). A non-SPACE key leaves 3FAE only when bp-8 != 0,
     * i.e. D346!=0 || D310==0 (3D40:3D98/3E8F); D310==0 fresh therefore
     * applies the arrow delta then immediately exits. D178 &= 0x7F target,
     * 135D:0327 table swap and DOS drive-select 28CC/207F:014C are counted
     * no-ops (OPEN). Missing MAPn.MTP breaks the original 2913 retry loop.
     * --- */
    int overhead_opens;           /* 3D40 entries (row confirmed) */
    int overhead_draws;           /* 3FAE render invocations */
    int overhead_keys;            /* keys consumed by 3D40 */
    int overhead_last_key;        /* normalized 16-bit key from 1E56:0D1D */
    int overhead_orig_key;        /* raw key before normalize */
    int overhead_ignored_keys;    /* non-arrow / non-space keys */
    int overhead_space_exits;     /* SPACE 0x20 exit path */
    int overhead_force_mode;      /* bp-8 flag: D346!=0 || D310==0 */
    int overhead_force_exits;     /* any-key forced exits taken */
    int overhead_arrow_moves;     /* accepted arrow deltas (per condition) */
    int overhead_arrow_skips;     /* clamped arrow conditions skipped */
    u16 overhead_work_x;          /* working cursor bp-4 (last) */
    u16 overhead_work_y;          /* working cursor bp-6 (last) */
    u16 overhead_orig_x;          /* restored/original cursor bp-A */
    u16 overhead_orig_y;          /* restored/original cursor bp-E */
    u16 overhead_col_base;        /* 3FAE clamped colBase 0..0xB */
    u16 overhead_row_base;        /* 3FAE clamped rowBase 0..0xD0 */
    u16 overhead_fog_base;        /* rowBase*8+colBase */
    int overhead_d346;            /* [D346] seen */
    int overhead_d310;            /* [D310] seen */
    int overhead_d33b;            /* [D33B] seen */
    int overhead_d34e;            /* [D34E] seen */
    int overhead_w014c_before;    /* [014C] before entry */
    int overhead_w014c_after;     /* [014C] after exit */
    int overhead_w014c_during_2da8; /* [014C] while 2DA8 calls ran */
    int overhead_hint_id;         /* 0 = DS:09F7, 1 = DS:0A16 */
    int overhead_hint_col;        /* 0 */
    int overhead_hint_row;        /* 0x18 */
    int overhead_hint_fg;         /* 0x0F */
    int overhead_hint_bg;         /* 0 */
    char overhead_hint[40];       /* printed hint text */
    int overhead_dir_valid;       /* 0971 direction glyph printed */
    int overhead_dir_index;       /* 0..7 or -1 none */
    int overhead_dir_char;        /* glyph id r+1 */
    int overhead_dir_x, overhead_dir_y; /* DS:0A8A/0A92 cell col/row */
    int overhead_center_cells;    /* nonzero 3x3 cell entries processed */
    int overhead_center_map_loads;/* MAPn.MTP tile data reads */
    int overhead_center_map_attempts;
    int overhead_map_read_failures;
    long overhead_map_bytes_loaded;
    char overhead_last_map_file[32]; /* last built MAPn.MTP name */
    int overhead_1f04_calls;      /* 207F:1F04 cell -> 244B calls */
    int overhead_1f51_calls;      /* 207F:1F51 MAP tile expand calls */
    int overhead_0572_calls;      /* 207F:0572 nibble->plane calls */
    int overhead_275c_calls;      /* 207F:275C tile stamp calls */
    int overhead_tile_lt90;       /* TINYLAND cell branch (<0x90) */
    int overhead_tile_ge90;       /* MAP tile chunk branch (>=0x90) */
    int overhead_tile_oob;        /* out-of-range TINYLAND cell (OPEN) */
    int overhead_fog_bits_tested; /* 24x40 mask tests */
    int overhead_fog_bits_blocked;/* tested but visibility bit clear */
    int overhead_tiles_drawn;     /* 275C calls actually issued */
    int overhead_104e_calls;      /* 207F:104E calls (3FAE + exit) */
    int overhead_1da8_calls;      /* 207F:1DA8 calls in 3FAE */
    int overhead_17c5_calls;      /* 207F:17C5 strip advance calls */
    int overhead_28cc_1_calls;    /* 0800:28CC(1) center cell calls */
    int overhead_28cc_2_calls;    /* 0800:28CC(2) center cell calls */
    int overhead_135d_0327_calls; /* entry 135D:0327 calls */
    int overhead_135d_0327_exit_calls;
    int overhead_d178_clears;     /* D346!=0 D178 &=7F (state not stored) */
    int overhead_rng_draws;       /* raw 207F:0BC0 draws by 3FAE */
    int overhead_cursor_visible;  /* blink cursor in range */
    int overhead_cursor_color;    /* RNG&0x0F */
    int overhead_cursor_x, overhead_cursor_y;
    int overhead_cursor_w, overhead_cursor_h;
    int overhead_cursor_seed;     /* RNG state byte0 before draw */
    int overhead_cursor_raw;      /* raw draw value */
    u32 overhead_fnv;             /* FNV-1a of final g_fb */
    int overhead_exit_keys;       /* last exit kind: 1 space, 2 force */
    int overhead_2da8_calls;      /* exit 3x3 2DA8 calls */
    u8  overhead_2da8_values[9];  /* cell bytes passed */
    u8  overhead_2da8_cells[9];   /* cell indices 3*row+col */
    int overhead_1da8_exit_calls; /* 207F:1DA8 at exit */
    int overhead_queue_clears;    /* [53CE]+9F3 x3 FF writes (sets) */
    int overhead_1314_calls;      /* exit 207F:1314 */
    int overhead_18ef_calls;      /* exit 207F:18EF */
    int overhead_051b_calls;      /* exit 0800:051B */
    int overhead_06c3_calls;      /* exit 1F3D:06C3 */
    int overhead_4cac_calls;      /* exit 0800:4CAC(1) */
    int overhead_4cac_arg;
    int overhead_0388_calls;      /* exit 1E56:0388 */
    u8  overhead_exit_cells[9];   /* cell table bytes at exit 3x3 */
    u8  overhead_block_codes[9];  /* render seg 7A4..7AC after exit 1314 */
} LoopMenuAudit;

/* Reset all menu state/audit and the loop-owned TextWindowTable to the
 * static descriptor defaults (HARNESS test helper; also called by
 * loop_world_unload). Returns nothing; next open initializes cleanly. */
void loop_menu_reset(void);
int loop_menu_active(void);
LoopMenuKind loop_menu_kind(void);
const LoopMenuAudit *loop_menu_audit(void);
/* Live menu window/state while a menu/message is active, NULL otherwise. */
const TextWindow *loop_menu_window(void);
const TextMenuState *loop_menu_state(void);
/* M5.3b: live 0800:1A13(0) quit-confirm state while LOOP_MENU_QUIT is
 * active, NULL otherwise. */
const TextYesNoState *loop_menu_yesno_state(void);
/* M5.3b settings state/accessors (live values; see LoopMenuAudit too).
 *   loop_settings_kind        active/last 3BD0 screen
 *   loop_settings_speed_value [015E] combat speed 0..5 (boot default 2)
 *   loop_settings_outtake_value D35B 0..2 (BldState.state[0x4F])
 *   loop_settings_sound_value [015C] = audio_enabled()
 *   loop_settings_outtake_mask DS:0xAC4 word for level 0..2
 *                             (0x0003/0x000F/0x003F; 0xFFFF invalid).
 * 0800:48B7 triggers the outtake path when (raw_draw & mask) == 0. */
LoopSettingsKind loop_settings_kind(void);
int loop_settings_speed_value(void);
int loop_settings_outtake_value(void);
int loop_settings_sound_value(void);
u16 loop_settings_outtake_mask(int level);
/* Open the 0800:2C50 action menu directly (SPACE calls this). Returns 1
 * when opened, 0 when another menu is already active. */
int loop_menu_open_action(void);

/* --- M5.3c Allocate (0800:4D57) + Inspect Character (0800:378D) ---------
 * Action row mappings: party row2 = Allocate, row3 = Inspect; fresh row2 =
 * Inspect (Show Overhead Map 3D40 stays the close-clean action_unsupported
 * stub).
 *
 * Allocate: scans the 9 bytes at [53C8]:0x7A4..0x7AC (1DE9 block codes) for
 * any bit7 (0x80). Pass: 1467:0002(0) state + BLD_UI_1467_0002 request via
 * bld_assign_1467_0002, then 0800:4CAC(1) panel draw, then 1E56:0388 clear,
 * then close/repaint (the interactive 1467:0002 assignment loop remains
 * delegated/OPEN). Fail: 1CD3:17C6 (window 7 select/clear/frame 0),
 * 1CD3:17EA DS:0xACE text (delay counted HARNESS), 1F3D:0259 any-key
 * wait -> message state; any key dismisses and repaints. No RNG.
 *
 * Inspect: window6/clear/frame0; 1CD3:0004(0x11) sets D31C; party prompt
 * DS:0x6FF 1A13(1) when nonzero. Yes -> clear + DS:0x742 + 1467:0B98 party
 * menu (menu 0x17 over the candidate story names) -> selected story slot,
 * clear heat[slot] -> 0DAB:1AFE detail view (BTSTATS.CMP background load
 * once, header/name/tons/pilot/rider, 3 skill bars + armament bar, armament
 * rows, actuators, 11 armor/aux bars, heat bar 0..30) -> any key -> 4CAC(1)
 * + 0388 -> close/repaint. No -> character phase. No party prompt when
 * D31C==0 also goes straight to character phase.
 * Character phase: 1CD3:0004(0x0E) counts occupied slots 1..7 into D31A; if
 * nonzero clear + DS:0x758 + 1CD3:000D roster (occupied slots 0..7, menu
 * 0x17, rows=D31A+1, top=text_y, sel=0; extra row selects list[sel]=0);
 * otherwise slot0. Clear, fg 0A (1 CGA), DS:0x772/0x7A3 labels, then the
 * 2867-positioned fields: pilot name (8,0), weapon (8,1), armour type
 * (8,2), pilot (0,4) + 1631:02E4 health phrase, armour condition paragraph
 * at row 8 (or DS:0x7FF traitor tell if D333 && D331==slot -> 374A=1,
 * armor paragraph skipped), 7 skill names at (12, 13..19), Yes/No flags
 * MedKit (8,21)=D450, Mapper (20,21)=D33D, Field Surgery Kit (19,22)=D451;
 * 1F3D:086A delay counted + 1F3D:0259 any-key -> close/repaint. No RNG.
 *
 * HARNESS/OPEN (not faked): the interactive 1467:0002 assignment loop is
 * still delegated as BLD_UI_1467_0002 (state/UI request verified); the
 * 0DAB:1AFE multi-pass presentation loop is drawn once with steady colours
 * (the 16-pass palette-cycling 1F3D:0525/134C/1360 updates and the heat-bar
 * y==0xB7 blink timer 1218/121A/121C are OPEN); 1F3D:086A delays are
 * counted not timed; out-of-range story/unit indices (signed C614/C621/
 * work C799.. values, arg>=12) are guarded OPEN.
 *
 * Accessors below expose the current/last decoded detail and character
 * field snapshots for tests (valid reset by loop_menu_reset). */
const LoopInspectDetail *loop_menu_inspect_detail(void);
const LoopInspectCharacter *loop_menu_inspect_character(void);
/* [53C8]:0x7A4..0x7AC 9-byte block-code window used by the Allocate gate.
 * loop_world_block_codes returns a pointer to the 9 live bytes (zeroed on
 * world unload; stable lifetime); _set copies 9 bytes and returns 1 (0 on
 * NULL). Test/staging helper; also the real 1DE9 segment used by the game. */
const u8 *loop_world_block_codes(void);
int loop_world_block_codes_set(const u8 codes[9]);


/* 0800:0000 reveal block (0117..020A): global-state visibility updates
 * (D33D mapper full-sweep or 1-3 bit OR around cursor; D346 guard). Call
 * outside menus/BLD per main-loop iteration. */
void loop_visibility_reveal(void);

#endif /* BTECH_LOOP_H */
