/* BattleTech CHI C recreation — static-scene composition mechanics.
 * See scene.h for geometry, provenance, and the DAC recovery note. */
#include "scene.h"

#include <stdio.h>
#include <string.h>

/* Recovered DAC byte -> EGA index (see scene.h provenance).
 * Rows: byte>>4, cols: byte&15. */
const u8 scene_dac_idx[256] = {
    0, 1, 2, 3, 4, 5, 6, 7, 0, 1, 2, 3, 4, 5, 6, 7,
    8, 9,10,11,12,13,14,15, 8, 9,10,11,12,13,14,15,
    0, 1, 2, 3, 4, 5, 6, 7, 0, 1, 2, 3, 4, 5, 6, 7,
    8, 9,10,11,12,13,14,15, 8, 9,10,11,12,13,14,15,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
};

/* Canonical EGA palette (must equal EGA_PALETTE in types.h; selftest
 * cross-checks entry-wise). */
const u8 scene_dac_ega[16][3] = {
    {0x00,0x00,0x00}, {0x00,0x00,0xAA}, {0x00,0xAA,0x00}, {0x00,0xAA,0xAA},
    {0xAA,0x00,0x00}, {0xAA,0x00,0xAA}, {0xAA,0x55,0x00}, {0xAA,0xAA,0xAA},
    {0x55,0x55,0x55}, {0x55,0x55,0xFF}, {0x55,0xFF,0x55}, {0x55,0xFF,0xFF},
    {0xFF,0x55,0x55}, {0xFF,0x55,0xFF}, {0xFF,0xFF,0x55}, {0xFF,0xFF,0xFF},
};

void scene_unpack(const u8 *nibbles, u8 *px)
{
    size_t i;
    for (i = 0; i < SCENE_NIBBLE_BYTES; i++) {
        /* Hi nibble = even x (write2mode order, cf. assets.c tile_pixels). */
        px[2u * i] = (u8)((nibbles[i] >> 4) & 0x0Fu);
        px[2u * i + 1u] = (u8)(nibbles[i] & 0x0Fu);
    }
}

void scene_pack(const u8 *px, u8 *nibbles)
{
    size_t i;
    for (i = 0; i < SCENE_NIBBLE_BYTES; i++) {
        nibbles[i] = (u8)(((px[2u * i] & 0x0Fu) << 4) |
                          (px[2u * i + 1u] & 0x0Fu));
    }
}

void scene_expand_bits(const u8 *plane, u8 *px, size_t rows, u8 fg, u8 bg)
{
    size_t y;
    for (y = 0; y < rows; y++) {
        int x;
        for (x = 0; x < 320; x++) {
            u8 bit = (u8)((plane[y * 40u + (size_t)(x / 8)] >>
                           (unsigned)(7 - (x % 8))) & 1u);
            px[y * 320u + (size_t)x] = bit ? fg : bg;
        }
    }
}

void scene_dac_apply(const u8 *idx, u8 *rgb, size_t n)
{
    size_t i;
    for (i = 0; i < n; i++) {
        u8 e = scene_dac_idx[idx[i]];
        rgb[3u * i] = scene_dac_ega[e][0];
        rgb[3u * i + 1u] = scene_dac_ega[e][1];
        rgb[3u * i + 2u] = scene_dac_ega[e][2];
    }
}

/* HARNESS file helpers (not ported behavior). */
static int read_file(const char *path, u8 *dst, size_t want)
{
    FILE *f = fopen(path, "rb");
    size_t n;
    if (!f)
        return -1;
    n = fread(dst, 1, want, f);
    fclose(f);
    return (n == want) ? 0 : -1;
}

static int write_file(const char *path, const u8 *src, size_t n)
{
    FILE *f = fopen(path, "wb");
    size_t w;
    if (!f)
        return -1;
    w = fwrite(src, 1, n, f);
    fclose(f);
    return (w == n) ? 0 : -1;
}

/* HARNESS buffers (not ported behavior). */
static u8 sc_staging[SCENE_STAGING_LEN];
static u8 sc_ac00[SCENE_AC00_LEN];
static u8 sc_a000[SCENE_A000_LEN];
static u8 sc_px[SCENE_FRAME_N];
static u8 sc_rt[SCENE_STAGING_LEN];
static u8 sc_rgb[SCENE_FRAME_N * 3u];

int scene_render_capture(const char *dir, const char *outdir)
{
    char in[1024], out[1024];
    FILE *f;
    size_t i;

    snprintf(in, sizeof in, "%s/staging.bin", dir);
    if (read_file(in, sc_staging, sizeof sc_staging) != 0) {
        fprintf(stderr, "render-scene: cannot read %s\n", in);
        return 1;
    }
    snprintf(in, sizeof in, "%s/ac00.bin", dir);
    if (read_file(in, sc_ac00, sizeof sc_ac00) != 0) {
        fprintf(stderr, "render-scene: cannot read %s\n", in);
        return 1;
    }
    snprintf(in, sizeof in, "%s/a000.bin", dir);
    if (read_file(in, sc_a000, sizeof sc_a000) != 0) {
        fprintf(stderr, "render-scene: cannot read %s\n", in);
        return 1;
    }

    /* staging round-trip: unpack -> pack must reproduce the input. */
    scene_unpack(sc_staging, sc_px);
    scene_pack(sc_px, sc_rt);
    snprintf(out, sizeof out, "%s/staging_rt.bin", outdir);
    if (write_file(out, sc_rt, sizeof sc_rt) != 0) {
        fprintf(stderr, "render-scene: cannot write %s\n", out);
        return 1;
    }

    /* DAC-mapped top frame: a000 bytes through the recovered DAC.
     * Only the first SCENE_A000_LEN pixels are capture-backed; the rest
     * of the 320x200 frame is unwritten by the capture, emitted black. */
    for (i = 0; i < SCENE_A000_LEN; i++) {
        u8 e = scene_dac_idx[sc_a000[i]];
        sc_rgb[3u * i] = scene_dac_ega[e][0];
        sc_rgb[3u * i + 1u] = scene_dac_ega[e][1];
        sc_rgb[3u * i + 2u] = scene_dac_ega[e][2];
    }
    memset(sc_rgb + SCENE_A000_LEN * 3u, 0,
           (SCENE_FRAME_N - SCENE_A000_LEN) * 3u);
    snprintf(out, sizeof out, "%s/dac_top.ppm", outdir);
    f = fopen(out, "wb");
    if (!f) {
        fprintf(stderr, "render-scene: cannot write %s\n", out);
        return 1;
    }
    fprintf(f, "P6\n320 200\n255\n");
    if (fwrite(sc_rgb, 1, sizeof sc_rgb, f) != sizeof sc_rgb) {
        fclose(f);
        return 1;
    }
    fclose(f);

    /* AC00 first 8000 bytes expanded fg=15/bg=0 (visual aid only). */
    scene_expand_bits(sc_ac00, sc_px, 200, 15, 0);
    snprintf(out, sizeof out, "%s/ac00_chunky.bin", outdir);
    if (write_file(out, sc_px, 8000u) != 0) {
        fprintf(stderr, "render-scene: cannot write %s\n", out);
        return 1;
    }
    return 0;
}
