/* BattleTech CHI C recreation — shared types.
 * Uses explicit stdint widths everywhere: the original is Microsoft C 5.0 where
 * `int` is 16 BITS. Every ported arithmetic must pick u8/u16/u32 deliberately to
 * preserve wraparound behavior (verified via T3 differential). */
#ifndef BTECH_TYPES_H
#define BTECH_TYPES_H

#include <stdint.h>
#include <stdbool.h>

typedef uint8_t  u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef int8_t   s8;
typedef int16_t  s16;
typedef int32_t  s32;

/* Original screen: 320x200, EGA 16 colors (VGA DAC values 0-63; scaled here). */
#define SCREEN_W 320
#define SCREEN_H 200
#define SCREEN_N (SCREEN_W * SCREEN_H)

/* Canonical EGA palette (RGB 0-255). Matches live VGA DAC capture. */
static const u8 EGA_PALETTE[16][3] = {
    {0x00,0x00,0x00}, {0x00,0x00,0xAA}, {0x00,0xAA,0x00}, {0x00,0xAA,0xAA},
    {0xAA,0x00,0x00}, {0xAA,0x00,0xAA}, {0xAA,0x55,0x00}, {0xAA,0xAA,0xAA},
    {0x55,0x55,0x55}, {0x55,0x55,0xFF}, {0x55,0xFF,0x55}, {0x55,0xFF,0xFF},
    {0xFF,0x55,0x55}, {0xFF,0x55,0xFF}, {0xFF,0xFF,0x55}, {0xFF,0xFF,0xFF},
};

/* Game key codes: the original's internal values (raw scancode-derived codes,
 * cf. docs/engine/input-navigation.md). The platform layer maps host keys here. */
typedef enum {
    KEY_NONE  = 0x00,
    KEY_UP    = 0xB8,
    KEY_DOWN  = 0xB0,
    KEY_LEFT  = 0xB5,
    KEY_RIGHT = 0xB3,
    KEY_ENTER = 0x0D,
    KEY_SPACE = 0x20,
    KEY_PGDN  = 0xAF,   /* End/PgDn-class normalized: SouthEast move */
    KEY_END   = 0xB1,   /* End: SouthWest move */
    KEY_PGUP  = 0xB7,   /* PgUp: NorthEast move */
    KEY_HOME  = 0xB9,   /* Home: NorthWest move */
    KEY_DELAY = 0x48,   /* delay marker, not a real key */
    KEY_YES   = 'Y',
    KEY_NO    = 'N',
} GameKey;

#endif /* BTECH_TYPES_H */
