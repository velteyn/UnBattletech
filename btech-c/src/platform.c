/* BattleTech CHI C recreation — platform layer (SDL2). */
#include "platform.h"

#include <SDL2/SDL.h>

static SDL_Window   *s_win;
static SDL_Renderer *s_ren;
static SDL_Texture  *s_tex;
static u32           s_t0;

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
    case 'y': case 'Y': return KEY_YES;
    case 'n': case 'N': return KEY_NO;
    default: return KEY_NONE;
    }
}

bool plat_pump(GameKey *out_key)
{
    SDL_Event ev;
    *out_key = KEY_NONE;
    while (SDL_PollEvent(&ev)) {
        if (ev.type == SDL_QUIT) return false;
        if (ev.type == SDL_KEYDOWN) {
            if (ev.key.keysym.sym == SDLK_ESCAPE) return false;
            GameKey gk = map_key(ev.key.keysym.sym);
            if (gk != KEY_NONE && *out_key == KEY_NONE) *out_key = gk;
        }
    }
    return true;
}

void plat_present(const u8 *fb)
{
    static u8 rgb[SCREEN_N * 3];
    for (int i = 0; i < SCREEN_N; i++) {
        u8 c = fb[i] & 0x0F;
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

void plat_quit(void)
{
    if (s_tex) SDL_DestroyTexture(s_tex);
    if (s_ren) SDL_DestroyRenderer(s_ren);
    if (s_win) SDL_DestroyWindow(s_win);
    SDL_Quit();
}
