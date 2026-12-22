/* BattleTech CHI C recreation - title/boot presentation and startup prompts.
 *
 * Original chain (byte-verified 2026-12-22 audit, docs/engine/main-loop.md):
 *   0D27 boot (adapter/drive prompts skipped by C platform policy)
 *     INFOCOM.CMP static screen, 700 retraces or key (0D27:0144..0207)
 *     BTTITLE.CMP full screen (0800:46A7); BTBORDER/TINYLAND/MECHSHAP
 *       setup (0D27:0211..07FD); ANIMATE.ICN/BTTLTECH.ICN (0800:320B/4621)
 *     0800:50C8 dither fill (256 raw draws) + music start
 *     0800:476D WWOODBT.SIF music, wait key or music end
 *     0800:5126 key poll: no key -> attract 51F9; key -> 2A2B drain,
 *       0800:4DC7 reset (+2DA8 MAP1 staging), 458C gate,
 *       window 6 first-time/load prompts, 0800:32B3 load menu
 *     0800:51E0 -> 0800:0000(0) -> 0800:48B7(0x0F) O15.ANM -> main loop
 *
 * The state machine is presentation-free: it draws into the shared chunky
 * g_fb through the existing text/ANM libraries and takes keys/retraces from
 * the caller, so the SDL driver and the selftests drive the same code.
 * Audio is a rudimentary SDL2 square-wave player (decided policy): startup
 * parses the original SIF stream into tone/rest events and calls optional
 * callbacks; with no callback (headless/selftest/--mute) it is silent and
 * never blocks.
 */
#ifndef BTECH_STARTUP_H
#define BTECH_STARTUP_H

#include <stddef.h>

#include "types.h"
#include "anm.h"
#include "assets.h"
#include "font.h"
#include "loop.h"
#include "render.h"

/* 0D27:0207 countdown: 700 retraces (0x2BC), key cuts it short. */
#define STARTUP_INFOCOM_RETRACES 700

/* Window descriptors (static EXE table 0x2B9B0): 6 = first-time prompt,
 * 3 = load menu, 4 = O15. */
#define STARTUP_WINDOW_PROMPT 6
#define STARTUP_WINDOW_LOAD   3
#define STARTUP_LOAD_MENU_ID  0x28
#define STARTUP_LOAD_ROWS     7

/* WWOODBT.SIF is 4352 bytes and every byte is one PC-speaker event; the PC
 * tick path (204B:0298) advances one event per 4 IRQ ticks. */
#define STARTUP_SIF_MAX_EVENTS 4352
#define STARTUP_MAX_TONES     STARTUP_SIF_MAX_EVENTS
#define STARTUP_TICKS_PER_EVENT 4
/* IRQ0 period 54925 us (18.2065 Hz), retrace 14268 us (70.086 Hz): the event
 * clock is the original IRQ tick, approximated in integer microseconds. */
#define STARTUP_IRQ_US   54925u
#define STARTUP_RETRACE_US 14268u

typedef enum {
    STARTUP_PHASE_INFOCOM = 0,
    STARTUP_PHASE_TITLE_SETUP,
    STARTUP_PHASE_MUSIC_WAIT,
    STARTUP_PHASE_PROMPT_FIRST,
    STARTUP_PHASE_PROMPT_LOAD,
    STARTUP_PHASE_LOAD_MENU,
    STARTUP_PHASE_NEW_GAME,
    STARTUP_PHASE_ATTRACT,
    STARTUP_PHASE_DONE,
    STARTUP_PHASE_ERROR
} StartupPhase;

typedef struct {
    u16 hz;   /* 0 = rest */
    u16 ms;
} StartupTone;

/* Load menu slot callback (M1.4 will provide the live save loader). slot is
 * 0..5 for Game1..Game6 (row 6/Cancel never calls it). Return 1 when the save
 * was loaded and the caller's state is ready; 0 when not handled. No callback
 * or 0 keeps the load menu open (never fakes a load). */
typedef int (*StartupLoadCb)(void *user, int slot);

/* Music hooks: start receives the parsed tone list (valid until the next
 * start/stop), stop is called on key, music end or shutdown. */
typedef void (*StartupMusicCb)(void *user, const StartupTone *tones, int count);
typedef void (*StartupMusicStopCb)(void *user);

/* One 1F3D:070A sprite-descriptor range from the boot loops (metadata only;
 * the pixel extraction 070A/0931 is OPEN, see startup.h notes in main-loop.md
 * and viewport.md). id range is inclusive, x/y are staging cell coordinates,
 * cols/rows are the descriptor header values. */
typedef struct {
    u16 id_first, id_last;
    u16 cols, rows;
} StartupMechshapRange;
#define STARTUP_MECHSHAP_RANGES 17
#define STARTUP_MECHSHAP_IDS    0x178   /* 0x00..0x177 = 376 sprites */

/* NOTE: Startup embeds the decoded screens/atlas/ANM buffer (~300 KB).
 * Keep instances static or heap-allocated; never on the stack. */
typedef struct {
    /* --- configuration --- */
    u16 gate_458c;          /* [5402]:458C stand-in (writer OPEN) */
    StartupLoadCb load_cb;
    void *load_user;
    StartupMusicCb music_cb;
    StartupMusicStopCb music_stop_cb;
    void *music_user;
    /* --- bound state (caller-owned) --- */
    GameState *gs;
    BldState *bs;
    const WorldMap *map;    /* NULL = load MAP1 when the key path stages it */
    /* --- flow --- */
    StartupPhase phase;
    int info_com_left;
    int key_pending;        /* a key survived the music wait for 5126 */
    int keys_drained;       /* 2A2B drains */
    int attract_count;      /* 51F9 re-entries (DEMOFILE replay HARNESS) */
    int load_choice;        /* last load-menu return 0..6, -1 none */
    int load_attempts;      /* slot selections */
    int load_handled;       /* last callback result */
    int cancel_tail;        /* 35AD entries (Cancel) */
    int loaded_from_save;
    int missing_assets;
    /* --- title assets --- */
    u8 info_com_px[SCREEN_N];
    u8 title_px[SCREEN_N];
    u8 border_cells[BORDER_CELL_PAGE_BYTES];
    u8 tinyland_cells[0x42 * 32];
    u8 animate[ASSET_FULL];
    u8 a400[4][RENDER_PLANE_BYTES];
    u32 a400_nib_fnv;
    u32 animate_fnv;
    StartupMechshapRange mechshap[STARTUP_MECHSHAP_RANGES];
    int mechshap_ranges;
    u32 mechshap_ids;
    /* --- runtime --- */
    LoopWorldRuntime rt;
    TextWindowTable table;
    TextWindow win;
    TextYesNoState yn;
    TextMenuState menu;
    /* Cursor after each prompt string and before 0800:1A13 (audit anchors
     * from the 2026-12-22 prompt layout audit: first 19,17; load 17,22). */
    u16 first_text_cur_x, first_text_cur_y;
    u16 load_text_cur_x, load_text_cur_y;
    /* --- music --- */
    u8 sif[STARTUP_SIF_MAX_EVENTS];
    int sif_len;
    int sif_events;
    StartupTone tones[STARTUP_MAX_TONES];
    int tone_count;
    int music_event;
    unsigned long long music_acc_us;
    int music_active;
    int music_starts;
    int music_stops;
    /* --- O15 --- */
    u8 anm_buf[65536];
    AnmFile o15;
    int o15_loaded;
    AnmPlayer anm;
    int anm_started;
    int anm_frames;
    int anm_retraces;
    /* --- palette (2FE8: offset selected by the boot path) --- */
    u16 palette_offset;     /* 0 title, 0x130 after 50C8, 0x230 INFOCOM */
    u8 palette_attrs[16];
} Startup;

/* Bind explicit state (zeroed/seeded by loop_new_game_seed) and enter the
 * INFOCOM phase. rt is reset. Returns 1 on success, 0 on NULL state. */
int startup_init(Startup *s, GameState *gs, BldState *bs);

/* Optional explicit MAP1 (selftests); when unset the key path loads MAP1
 * through loop_world_load before the 4DC7 staging. */
void startup_set_map(Startup *s, const WorldMap *m);
void startup_set_gate_458c(Startup *s, u16 value);
void startup_set_load_cb(Startup *s, StartupLoadCb cb, void *user);
void startup_set_music_cb(Startup *s, StartupMusicCb start,
                          StartupMusicStopCb stop, void *user);

StartupPhase startup_phase(const Startup *s);
const char *startup_phase_name(StartupPhase p);
/* 1 after the O15 hand-off (or a terminal error). */
int startup_done(const Startup *s);

/* Feed one key (GameKey / raw original code). Returns 1 when consumed,
 * 0 when ignored (e.g. a key during O15, which polls none). */
int startup_key(Startup *s, int key);

/* Advance waits by `retraces` vertical retraces (70 Hz). INFOCOM counts
 * down, the music clock consumes SIF events at the original IRQ rate, and
 * O15 advances the ANM player. */
void startup_tick(Startup *s, int retraces);

/* Make g_fb reflect the current phase (static screens, current ANM frame).
 * Text phases draw on their key events, exactly like the original. */
void startup_present(Startup *s);

const GameState *startup_game(const Startup *s);
const BldState *startup_bld(const Startup *s);
const LoopWorldRuntime *startup_runtime(const Startup *s);

/* 16 attribute-controller bytes currently selected (2FE8:palette_offset).
 * Returns a pointer to an internal 16-byte copy or NULL. */
const u8 *startup_palette_attrs(const Startup *s);
/* Map 16 attribute bytes to chunky->EGA palette indices (HARNESS DAC:
 * the BIOS/default EGA DAC is not captured; attr & 0x0F keeps the base
 * colour and folds the intensity bit, see main-loop.md U-START-4). */
void startup_palette_map(const u8 attrs[16], u8 map[16]);

/* Embedded 2FE8 source bytes for a verified boot offset (0, 0x130, 0x230).
 * HARNESS accessor for the data test; returns 1 and fills out[16]. */
int startup_palette_source(u16 offset, u8 out[16]);

/* --- Pure helpers (shared by the state machine and the no-data tests) --- */

/* 0D27:0207 countdown. remaining starts at 700; each call costs `retraces`
 * waits unless `key` is nonzero, which zeroes it (key-skip). Returns 1 when
 * the wait is over. */
int startup_info_com_wait(int *remaining, int retraces, int key);

/* PC-speaker SIF walk (204B:0298): one event per byte; a zero byte reads the
 * next byte (zero = end of stream). events receives the note/rest bytes.
 * Returns the number of events (<= cap). */
int startup_sif_parse(const u8 *data, size_t len, u8 *events, int cap);

/* Note byte -> Hz, exact 204B:0134..015A arithmetic with the 12-word table
 * at 204B:0121 = {4186,4435,4699,4978,5274,5588,5920,6272,6645,7040,7459,
 * 7902} Hz (octave 8 base) shifted right by (8 - note/12). 0 for rests
 * (bit 7) or octave > 8 (the original shifts modulo 32). */
int startup_note_hz(u8 note);

/* Expand SIF events to tones: each event is 4 IRQ ticks = 219700 us, the
 * tone's ms is rounded to the nearest millisecond (approximate by policy).
 * Returns the tone count. */
int startup_sif_tones(const u8 *events, int count, StartupTone *tones, int cap);

#endif /* BTECH_STARTUP_H */
