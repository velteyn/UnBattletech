/* BattleTech CHI C recreation - platform layer (SDL2). */
#include "platform.h"

#include <SDL2/SDL.h>

#include <stdlib.h>
#include <string.h>

static SDL_Window   *s_win;
static SDL_Renderer *s_ren;
static SDL_Texture  *s_tex;
static u32           s_t0;
static u8            s_pal_map[16] = {
    0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15
};

bool plat_init(int scale)
{
    if (scale <= 0) scale = 3;
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_TIMER) != 0) return false;
    s_win = SDL_CreateWindow("BattleTech CHI (C recreation)",
                             SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
                             SCREEN_W * scale, SCREEN_H * scale, 0);
    if (!s_win) return false;
    s_ren = SDL_CreateRenderer(s_win, -1, SDL_RENDERER_SOFTWARE);
    if (!s_ren) return false;
    s_tex = SDL_CreateTexture(s_ren, SDL_PIXELFORMAT_RGB24,
                              SDL_TEXTUREACCESS_STREAMING, SCREEN_W, SCREEN_H);
    if (!s_tex) return false;
    s_t0 = SDL_GetTicks();
    return true;
}

static GameKey map_key(SDL_Keycode k)
{
    switch (k) {
    case SDLK_UP:    return KEY_UP;
    case SDLK_DOWN:  return KEY_DOWN;
    case SDLK_LEFT:  return KEY_LEFT;
    case SDLK_RIGHT: return KEY_RIGHT;
    case SDLK_RETURN:
    case SDLK_KP_ENTER: return KEY_ENTER;
    case SDLK_SPACE: return KEY_SPACE;
    case SDLK_PAGEDOWN: return KEY_PGDN;
    case SDLK_PAGEUP: return KEY_PGUP;
    case SDLK_HOME: return KEY_HOME;
    case SDLK_END: return KEY_END;
    /* 1543:0CDE numeric editor raw keys (1F3D:0259, no 0D1D normalize):
     * ESC 0x1B resets the buffer, Backspace 0x08 truncates it. ESC no longer
     * closes the SDL window (use the window manager close button); the
     * original game has no global ESC-to-quit. */
    case SDLK_ESCAPE: return (GameKey)0x1B;
    case SDLK_BACKSPACE: return (GameKey)0x08;
    case SDLK_KP_0: return (GameKey)'0';
    case SDLK_KP_1: return (GameKey)'1';
    case SDLK_KP_2: return (GameKey)'2';
    case SDLK_KP_3: return (GameKey)'3';
    case SDLK_KP_4: return (GameKey)'4';
    case SDLK_KP_5: return (GameKey)'5';
    case SDLK_KP_6: return (GameKey)'6';
    case SDLK_KP_7: return (GameKey)'7';
    case SDLK_KP_8: return (GameKey)'8';
    case SDLK_KP_9: return (GameKey)'9';
    default: break;
    }
    /* The original key codes are ASCII for printable keys (e.g. Y 0x59,
     * N 0x4E); pass them through so "any key" screens and the 0D1D
     * navigation aliases see the real key. Function keys stay unmapped. */
    if (k >= 0x20 && k < 0x7F)
        return (GameKey)k;
    return KEY_NONE;
}

bool plat_pump(GameKey *out_key)
{
    SDL_Event ev;
    *out_key = KEY_NONE;
    while (SDL_PollEvent(&ev)) {
        if (ev.type == SDL_QUIT) return false;
        if (ev.type == SDL_KEYDOWN) {
            GameKey gk = map_key(ev.key.keysym.sym);
            if (gk != KEY_NONE && *out_key == KEY_NONE) *out_key = gk;
        }
    }
    return true;
}

void plat_set_palette(const u8 map[16])
{
    int i;
    for (i = 0; i < 16; i++)
        s_pal_map[i] = map ? (u8)(map[i] & 0x0Fu) : (u8)i;
}

void plat_present(const u8 *fb)
{
    static u8 rgb[SCREEN_N * 3];
    int i;
    for (i = 0; i < SCREEN_N; i++) {
        u8 c = s_pal_map[fb[i] & 0x0F];
        rgb[3*i+0] = EGA_PALETTE[c][0];
        rgb[3*i+1] = EGA_PALETTE[c][1];
        rgb[3*i+2] = EGA_PALETTE[c][2];
    }
    SDL_UpdateTexture(s_tex, NULL, rgb, SCREEN_W * 3);
    SDL_RenderClear(s_ren);
    SDL_RenderCopy(s_ren, s_tex, NULL, NULL);
    SDL_RenderPresent(s_ren);
}

u32 plat_ticks(void)
{
    return SDL_GetTicks() - s_t0;
}

/* One vertical retrace at 70.086 Hz (14.268 ms). SDL_Delay is in whole
 * milliseconds, so pace on a 14 ms deadline with drift absorption. */
static u32 s_next_retrace_ms;
void plat_wait_retrace(void)
{
    u32 now = plat_ticks();
    if (s_next_retrace_ms == 0u) {
        s_next_retrace_ms = now + 14u;
        return;
    }
    if (now < s_next_retrace_ms)
        SDL_Delay(s_next_retrace_ms - now);
    now = plat_ticks();
    s_next_retrace_ms = now + 14u;
}

/* --- Rudimentary square-wave audio ---------------------------------- */

#define PLAT_AUDIO_MAX_TONES 8192

static SDL_AudioDeviceID s_adev;
static int s_audio_rate;
static PlatTone s_audio_tones[PLAT_AUDIO_MAX_TONES];
static int s_audio_count;
static int s_audio_tone;
static u32 s_audio_left;      /* samples left in the current tone */
static u32 s_audio_period;    /* samples per cycle */
static u32 s_audio_phase;     /* position in the cycle */

static void audio_set_tone(int index)
{
    s_audio_tone = index;
    if (index >= s_audio_count) {
        s_audio_left = 0;
        return;
    }
    {
        u16 hz = s_audio_tones[index].hz;
        u32 us = s_audio_tones[index].us;
        u32 ms = s_audio_tones[index].ms;
        if (us == 0u)
            us = ms * 1000u;
        s_audio_left = (u32)(((unsigned long long)s_audio_rate * us) / 1000000ull);
        s_audio_period = hz ? (u32)(s_audio_rate / hz) : 0u;
        if (hz && s_audio_period < 2u)
            s_audio_period = 2u;
        s_audio_phase = 0;
    }
}

static void audio_callback(void *userdata, Uint8 *stream, int len)
{
    Sint16 *out = (Sint16 *)stream;
    int samples = len / (int)sizeof(Sint16);
    int i;
    (void)userdata;
    for (i = 0; i < samples; i++) {
        Sint16 v = 0;
        while (s_audio_left == 0u && s_audio_tone < s_audio_count)
            audio_set_tone(s_audio_tone + 1);
        if (s_audio_tone < s_audio_count && s_audio_period != 0u) {
            v = (s_audio_phase < s_audio_period / 2u) ? (Sint16)7000
                                                      : (Sint16)-7000;
            if (++s_audio_phase >= s_audio_period)
                s_audio_phase = 0;
        }
        if (s_audio_left > 0u)
            s_audio_left--;
        out[i] = v;
    }
}

bool plat_audio_init(void)
{
    SDL_AudioSpec want, have;
    if (s_adev)
        return true;
    if (SDL_InitSubSystem(SDL_INIT_AUDIO) != 0)
        return false;
    memset(&want, 0, sizeof want);
    memset(&have, 0, sizeof have);
    want.freq = 44100;
    want.format = AUDIO_S16SYS;
    want.channels = 1;
    want.samples = 1024;
    want.callback = audio_callback;
    s_adev = SDL_OpenAudioDevice(NULL, 0, &want, &have, 0);
    if (!s_adev) {
        SDL_QuitSubSystem(SDL_INIT_AUDIO);
        return false;
    }
    s_audio_rate = have.freq > 0 ? have.freq : 44100;
    s_audio_count = 0;
    s_audio_tone = 0;
    s_audio_left = 0;
    SDL_PauseAudioDevice(s_adev, 0);
    return true;
}

void plat_audio_shutdown(void)
{
    if (!s_adev)
        return;
    plat_audio_stop();
    SDL_CloseAudioDevice(s_adev);
    s_adev = 0;
    SDL_QuitSubSystem(SDL_INIT_AUDIO);
}

void plat_audio_play(const PlatTone *tones, int count)
{
    if (!s_adev || !tones || count <= 0)
        return;
    if (count > PLAT_AUDIO_MAX_TONES)
        count = PLAT_AUDIO_MAX_TONES;
    SDL_LockAudioDevice(s_adev);
    memcpy(s_audio_tones, tones, (size_t)count * sizeof s_audio_tones[0]);
    s_audio_count = count;
    s_audio_tone = 0;
    s_audio_left = 0;
    audio_set_tone(0);
    SDL_UnlockAudioDevice(s_adev);
}

void plat_audio_stop(void)
{
    if (!s_adev)
        return;
    SDL_LockAudioDevice(s_adev);
    s_audio_count = 0;
    s_audio_tone = 0;
    s_audio_left = 0;
    SDL_UnlockAudioDevice(s_adev);
}

void plat_quit(void)
{
    plat_audio_shutdown();
    if (s_tex) SDL_DestroyTexture(s_tex);
    if (s_ren) SDL_DestroyRenderer(s_ren);
    if (s_win) SDL_DestroyWindow(s_win);
    SDL_Quit();
}
