/* BattleTech CHI C recreation — platform layer (the ONLY non-portable code).
 * This is the DOS/BIOS replacement: SDL2 video (320x200 framebuffer,
 * integer-scaled), keyboard (mapped to the game's internal key codes), timer.
 * Everything else stays portable C99. */
#ifndef BTECH_PLATFORM_H
#define BTECH_PLATFORM_H

#include "types.h"

/* init video+input; scale = window magnification (0 = 3x default). */
bool plat_init(int scale);
/* pump events; returns false when the app should quit (ESC/close). */
bool plat_pump(GameKey *out_key);
/* blit the chunky framebuffer to the window using the EGA palette. */
void plat_present(const u8 *fb);

/* Set the 16-entry chunky-index -> EGA colour map used by plat_present
 * (startup's 2FE8 palette attributes). NULL restores the identity map.
 * The DAC RGB values themselves stay the canonical EGA_PALETTE (U-START-4
 * exact RGB is OPEN; only the index mapping is modelled). */
void plat_set_palette(const u8 map[16]);

/* --- Rudimentary SDL2 square-wave audio (decided audio policy) ---
 * Tones are {Hz, milliseconds}; Hz 0 is a rest. Every call is silent-safe:
 * with no audio device (headless/CI/dummy driver, --mute) init returns false
 * and play/stop do nothing. Playback is asynchronous; the tone array is
 * copied, so it may be freed after the call. */
typedef struct {
    u16 hz;
    u16 ms;
    u32 us;   /* exact duration in microseconds; 0 falls back to ms*1000 */
} PlatTone;

bool plat_audio_init(void);
void plat_audio_shutdown(void);
void plat_audio_play(const PlatTone *tones, int count);
void plat_audio_stop(void);
/* milliseconds since init (timer source). */
u32  plat_ticks(void);
/* Wait one vertical retrace (~70.09 Hz): original fn1F3D_0006(1) polled
 * VGA port 0x3DA bit 3 (207F:0B40), pacing the 0800 main loop so per-
 * iteration timers (D320/D329/etc.) and one RNG encounter roll advance
 * once per retrace. */
void plat_wait_retrace(void);
void plat_quit(void);

#endif /* BTECH_PLATFORM_H */
