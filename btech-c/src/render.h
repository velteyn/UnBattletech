/* BattleTech CHI C recreation — 320x200 chunky-index framebuffer.
 * Index = EGA color 0-15. Later rings compose tiles here the way 18EF/1AA8
 * compose into AC00 + 24D7 commits cols 13-39 (cf. docs/engine/viewport.md). */
#ifndef BTECH_RENDER_H
#define BTECH_RENDER_H

#include "types.h"

extern u8 g_fb[SCREEN_N];

void render_clear(u8 color);

/* HARNESS: write the framebuffer as PPM (headless verification). */
int  render_save_ppm(const char *path);

#endif /* BTECH_RENDER_H */
