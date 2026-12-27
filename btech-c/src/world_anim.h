/* BattleTech CHI C recreation - M2.3c world animation.
 *
 * Original routines (link addresses; the 0800 module's file bias is
 * file = link_phys - 0x4C00, measured by byte signature: fn0800_1732
 * prologue at file 0x4B32, fn0800_240B at 0x580B, fn0800_24C2 at 0x58C5):
 *
 *   0800:1732   facing/walk stream reader.  Per stream slot: one byte read
 *               (auto-advancing pointer at DS:0x1F6[slot*4]/[slot*4+2]):
 *                 0x00..0x7F  sprite id, returned
 *                 0x80..0xFC  ignored (sign-extends negative, no case)
 *                 0xFD n      [53BE]:396C[slot] = n (direction marker; the
 *                             pointer advances past n, then the next byte
 *                             is read and returned)
 *                 0xFE n      pointer -= n (n read at the current pointer,
 *                             which is *after* the 0xFE; pointer is not
 *                             advanced past n first)
 *                 0xFF        pointer -= 1, then re-read
 *               The 0xFF branch re-reads the same 0xFF and is a latent
 *               infinite loop in the original; no shipped facing stream
 *               contains 0xFF (all 16 verified streams are FD/ids/FE).
 *
 *   0800:231D   key -> direction dispatch.  DS:0x160[dir] holds the eight
 *               direction key codes (0xFFB8,0xFFB7,0xFFB3,0xFFAF,0xFFB0,
 *               0xFFB1,0xFFB5,0xFFB9 = Up,PgUp,Right,PgDn,Down,End,Left,
 *               Home).  On the first matching direction:
 *                 slots 0..3   (story gate [538A]:C724[i*0x7D] != 0xFF):
 *                     if 396C[i] != dir: pointer = DS:0x25A[dir]
 *                     id = 1732(i); [539A]:409A[i] = id
 *                 slots 4..0xB:
 *                     if 396C[i] != dir: pointer = DS:0x27A[dir]
 *                     id = 1732(i); [539A]:409A[i] = id
 *               DS:0x25A[0..7] and DS:0x27A[0..7] are far pointers into the
 *               16 stream table at EXE file 0x2B4F0 (runtime 0x2965:0x0270;
 *               the DS image stores link segment 0x27E8, offsets
 *               0x270..0x2E8).  The reko text prints segment immediates
 *               +0x800 high (0x3092/0x2FE8); the raw bytes are 0x2892/
 *               0x27E8 and are authoritative.
 *
 *   0800:240B   tile animation.  Guard [53D2]:3988 != 0 -> return.
 *               w5800 = (w5800 + 1) % 3; source = 0x2892:D582 +
 *               w5800*0x80; for the ten tile ids DS:0x4B0
 *               {0x57,0x58,0x59,0x5A,0x5B,0x69,0x6A,0x6B,0x6F,0x71}:
 *               EGA path (adapter w4FBA == 2) calls 207F:0A9F(tile<<5,
 *               source segment, source), source += 0x180.
 *               The source is built at boot by 0800:320B:
 *                 1F3D:063B ANIMATE.ICN -> 246C:244B
 *                 1F3D:049D -> 0x2892:4614 (32000-byte nibble image)
 *                 207F:0572(0x2892:4694, len 0x780) in place
 *                 207F:0A76(0x2892:4694 -> 0x2892:D582, 0x780 words)
 *               207F:0572 is a 4-byte-group bit permutation producing the
 *               [p0,p1,p2,p3] interleaved layout 0A9F consumes; its length
 *               argument counts words, so 0x780 processes 0xF00 bytes
 *               (= 10 tiles x 3 frames x 0x80).  Applying phase 0 to a
 *               BTTLTECH A400 page reproduces the coherent live 11:55 A400
 *               page exactly (0 differing bytes in all four planes), which
 *               closes the source identity.
 *
 *   0800:24C2   NPC wander, 8 slots, record stride 0x1A at [538A]:D394:
 *                 D394/D396 destination words, D398 hi nibble npc id / low
 *                 nibble facing, D399 timer; 4024/4056 waypoint staging;
 *                 4004/4036 unit positions (units 0x10..0x17);
 *                 42F6[slot] visible flag; tables 4564/4596/3768.
 *               Cursor A44B/A44D is saved at entry, manipulated through
 *               0800:191B (battle_coord_step) for visibility checks, and
 *               restored at exit.  On arrival: RNG&0x1F -> timer, clear
 *               position, remap facing through 3768, reload waypoints.
 *               The 1631:0006 unit pathfinder is a host callback here
 *               (OPEN in this port).
 *
 * Context bases (0800:4DC7 verified): D55E[0..3] = 0 or 0x92 by story
 * byte; D55E[4..0xF] = 0x92 by RNG&1 over 8 draws; D55E[0x10..0x17] =
 * 0xFE; D55E[4] = 0x96 after the fill.  Fresh MAP1: D55E[0]=0,
 * D55E[0xD]=D55E[0xF]=0x92; 051B party layer uses 409E[i]=409A[4+i] +
 * D562[i]=D55E[4+i] (=0x10+0x96=0xA6 fresh), NOT D55E[0].
 */
#ifndef BTECH_WORLD_ANIM_H
#define BTECH_WORLD_ANIM_H

#include <stddef.h>

#include "types.h"
#include "bld.h"
#include "state.h"
#include "render.h"

/* Direction streams: 16 streams of 8 bytes at EXE file 0x2B4F0. */
#define WORLD_ANIM_STREAMS     16
#define WORLD_ANIM_STREAM_LEN  8
/* Stream slots: 0..0xB (party/facing, 231D) and 0x10..0x17 (NPC, 24C2). */
#define WORLD_ANIM_SLOTS       24
/* 240B source: 10 tiles x 3 frames x 0x80 bytes. */
#define WORLD_ANIM_SRC_BYTES   0xF00
#define WORLD_ANIM_ANIMATE_OFF 0x80
#define WORLD_ANIM_TILE_COUNT  10
#define WORLD_ANIM_TILE_STRIDE 0x180
#define WORLD_ANIM_FRAME_BYTES 0x80
#define WORLD_ANIM_PHASES      3
/* A400 bytes per 16x16 tile per plane (0A9F writes 32 per plane). */
#define WORLD_ANIM_TILE_PLANE 32

/* DS:0x4B0 tile-id list (EXE file 0x3A660, verified). */
extern const u8 WORLD_ANIM_TILES[WORLD_ANIM_TILE_COUNT];
/* The 16 direction streams (EXE file 0x2B4F0, verified). */
extern const u8 WORLD_ANIM_STREAMS_BYTES[WORLD_ANIM_STREAMS]
                                        [WORLD_ANIM_STREAM_LEN];

/* One 1732 stream: caller-owned bytes, auto-advancing position. */
typedef struct {
    const u8 *data;
    size_t len;
    size_t pos;
} WorldAnimStream;

void world_anim_stream_init(WorldAnimStream *s, const u8 *data, size_t len);
/* One 1732 call.  On a sprite id (0x00..0x7F) returns 1 and stores it;
 * *marker_396c is updated by 0xFD.  Returns 0 at end-of-data, on a
 * 0xFE underflow, or when the ASM's 0xFF re-read loop cannot progress.
 * The exact byte order of the original is preserved. */
int world_anim_stream_next(WorldAnimStream *s, u8 *marker_396c, int *out_id);

/* Runtime-only animation state mirrored from the original segments. */
typedef struct {
    WorldAnimStream stream[WORLD_ANIM_SLOTS]; /* DS:1F6 far pointer + bytes */
    u8 marker_396c[WORLD_ANIM_SLOTS];  /* [53BE]:396C direction side-channel */
    u8 sprite_409a[WORLD_ANIM_SLOTS];  /* [539A]:409A last stream id */
    u8 facing_3920[WORLD_ANIM_SLOTS];  /* [53D8]:3920 unit facing table */
    u8 npc_visible[8];                 /* [53B2]:42F6 24C2 visibility flag */
    u16 w5800;                        /* 240B frame phase */
    u8 spin_57fe;                     /* 24C2 every-third-spin counter */
    /* Main-DS globals 0x315A/0x315C shared by 1631:0006 path stepping
     * (world NPC movement and combat). Initial image: 0x0064 / 0. */
    u16 step_anim_timer;
    u8 step_anim_parity;
} WorldAnimState;

/* Initial pointer state from the EXE DS image: slots 0..3 and 0xC..0xF at
 * stream 0 (0x270), slots 4..0xB at stream 12 (0x2D0); markers/ids zero. */
void world_anim_reset(WorldAnimState *st);

/* Direction stream for a slot: streams 0..7 for slots 0..3 (and 0xC..0xF),
 * streams 8..15 for slots 4..0xB.  dir is masked to 0..7. */
const u8 *world_anim_direction_stream(int slot, int dir);

/* 0800:231D for one direction (0=N,1=NE,...,7=NW).  bs supplies the story
 * gate and may be NULL (the slots 0..3 loop is skipped; 4..0xB always run).
 * Returns the number of slots advanced. */
int world_anim_facing_key(WorldAnimState *st, const BldState *bs, int dir);

/* Copy the 231D results into the BldState-backed arrays the 051B overlay
 * reads (pos_396c/pos_409a, 12 restart slots). */
void world_anim_sync_party(const WorldAnimState *st, BldState *bs);

/* GameKey -> direction, using the verified DS:0x160 key words.  Returns
 * 0..7, or -1 when the key is not one of the eight direction keys. */
int world_anim_direction_for_key(int key);

/* 207F:0572 bit permutation over `bytes` bytes (in place, complete 4-byte
 * groups only; the original length argument counts words).  Returns the
 * number of bytes processed. */
size_t world_anim_expand_0572(u8 *buf, size_t bytes);

/* 0x2892:D582 animation source from the decoded ANIMATE.ICN nibble image:
 * copy nibble[0x80 .. 0x80+0xF00) then world_anim_expand_0572.
 * Returns 1 on success (len >= 0x80 + 0xF00). */
int world_anim_source_from_animate(const u8 *nibble, size_t len,
                                   u8 out[WORLD_ANIM_SRC_BYTES]);

/* 207F:0A9F EGA path: copy one 0x80-byte interleaved tile frame into the
 * A400 page at tile<<5 (32 bytes per plane).  tile is masked to 8 bits. */
void world_anim_tile_0a9f(u8 a400[4][RENDER_PLANE_BYTES], unsigned tile,
                          const u8 *src);

/* Apply one explicit phase (0..2) of the ten tiles from src.  Returns 1 on
 * success, 0 on NULL/phase/bounds error. */
int world_anim_tile_apply(const u8 *src, size_t src_len, int phase,
                          u8 a400[4][RENDER_PLANE_BYTES]);

/* One 0800:240B call: guard_3988 != 0 returns 0; w5800 advances and wraps;
 * the EGA adapter path (adapter == 2) applies the tiles.  Non-EGA adapters
 * are not ported (the original 207F:28A8 CGA/Tandy path). */
int world_anim_tile_240b(WorldAnimState *st, const u8 *src, size_t src_len,
                         u8 a400[4][RENDER_PLANE_BYTES], int guard_3988,
                         int adapter_w4fba);

/* 1631:0006 unit pathfinder callback: fills the two output words with the
 * final position for `unit` moving toward (dest_x,dest_y).  flag is the
 * last pushed word (always 1 from 24C2).  NULL = keep the current
 * position. */
typedef int (*WorldAnimMoveFn)(void *ctx, int unit, u16 dest_x, u16 dest_y,
                               s16 dx, s16 dy, u16 flag, u16 *out_x,
                               u16 *out_y);
/* 207F:0BC0 roller callback (one byte draw).  NULL = 0. */
typedef u16 (*WorldAnimRngFn)(void *ctx);

/* One 0800:24C2 pass over the eight slots.  bs holds the D394/D396/D398/
 * D399 records (pos_rec), 4024/4056, 4004/4036, 4564/4596 and 3768; gs
 * holds the cursor A44B/A44D (saved/restored around the pass).  st holds
 * 3920/396C/409A/1F6.  move models 1631:0006; NULL keeps the position.
 * rng models 207F:0BC0; NULL returns 0. */
void world_anim_npc_24c2(BldState *bs, GameState *gs, WorldAnimState *st,
                         WorldAnimMoveFn move, void *move_ctx,
                         WorldAnimRngFn rng, void *rng_ctx);

#endif /* BTECH_WORLD_ANIM_H */
