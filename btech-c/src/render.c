/* BattleTech CHI C recreation — framebuffer. */
#include "render.h"

#include <stdio.h>
#include <string.h>

u8 g_fb[SCREEN_N];

void render_clear(u8 color)
{
    memset(g_fb, color & 0x0F, sizeof g_fb);
}

int render_save_ppm(const char *path)
{
    FILE *f = fopen(path, "wb");
    if (!f) return -1;
    fprintf(f, "P6\n%d %d\n255\n", SCREEN_W, SCREEN_H);
    for (int i = 0; i < SCREEN_N; i++) {
        u8 c = g_fb[i] & 0x0F;
        u8 px[3] = { EGA_PALETTE[c][0], EGA_PALETTE[c][1], EGA_PALETTE[c][2] };
        if (fwrite(px, 1, 3, f) != 3) { fclose(f); return -1; }
    }
    fclose(f);
    return 0;
}
