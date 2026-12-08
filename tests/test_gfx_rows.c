/*
 * test_gfx_rows.c - gfx_draw_layers uploads only the changed rows of
 * the 2D surface; a fake renderer keeps the texture, which must equal
 * the surface after every frame.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "gfx.h"
#include "rnd.h"

enum { W = 96, H = 80, FRAMES = 2000, INDEX_TEX = 1 };

static u8 s_tex[W * H];
static int s_tex_w, s_tex_h, s_rows_ok = 1;
static long s_rows_uploaded, s_whole_uploads;
static unsigned s_next = 1;
static int s_fail;

unsigned rnd_texture(int format, int w, int h, const void *pixels, int pitch)
{
    (void)format;
    (void)w;
    (void)h;
    (void)pixels;
    (void)pitch;
    return s_next++;
}

void rnd_texture_set(unsigned tex, int w, int h, const void *pixels, int pitch)
{
    int y;

    if (tex != INDEX_TEX) {
        return;
    }
    s_tex_w = w;
    s_tex_h = h;
    for (y = 0; y < h; y++) {
        memcpy(s_tex + y * w, (const u8 *)pixels + (size_t)y * pitch, (size_t)w);
    }
    s_whole_uploads++;
}

int rnd_texture_rows(unsigned tex, int y, int h, const void *pixels, int pitch)
{
    int i;

    if (!s_rows_ok || tex != INDEX_TEX || y < 0 || h <= 0 || y + h > s_tex_h) {
        return 0;
    }
    for (i = 0; i < h; i++) {
        memcpy(s_tex + (y + i) * s_tex_w, (const u8 *)pixels + (size_t)i * pitch,
               (size_t)s_tex_w);
    }
    s_rows_uploaded += h;
    return 1;
}

int rnd_init(void) { return 1; }
void rnd_shutdown(void) {}
void rnd_texture_free(unsigned tex) { (void)tex; }
void rnd_bind_screen(int w, int h) { (void)w; (void)h; }
void rnd_clear(const float *rgba, int depth) { (void)rgba; (void)depth; }
void rnd_read(int x, int y, int w, int h, int format, void *out, int pitch)
{
    (void)x; (void)y; (void)w; (void)h; (void)format; (void)out; (void)pitch;
}
void rnd_depth(int func, int write) { (void)func; (void)write; }
void rnd_blend(int mode) { (void)mode; }
void rnd_use(int program) { (void)program; }
void rnd_uniform(int id, const float *v) { (void)id; (void)v; }
void rnd_texture_unit(int unit, unsigned tex) { (void)unit; (void)tex; }
void rnd_draw(int prim, int first, int count) { (void)prim; (void)first; (void)count; }
void rnd_scissor(int on, int x, int y, int w, int h)
{
    (void)on; (void)x; (void)y; (void)w; (void)h;
}

static void check_frame(const u8 *screen, int pitch, int frame)
{
    int y;

    for (y = 0; y < H; y++) {
        if (memcmp(s_tex + y * W, screen + (size_t)y * pitch, W) != 0) {
            printf("FAIL: frame %d, row %d differs\n", frame, y);
            s_fail = 1;
            return;
        }
    }
}

/* Frames of a HUD: a few rows change, at random, in runs and alone. */
static void run(int pitch, unsigned seed)
{
    static u8 screen[(W + 16) * H], snap[(W + 16) * H];
    static const u8 palette[768];
    int f, i;

    srand(seed);
    memset(screen, 0, sizeof(screen));
    for (f = 0; f < FRAMES; f++) {
        int changes = rand() % 6;

        for (i = 0; i < changes; i++) {
            int y = rand() % H, n = 1 + rand() % 12, x = rand() % W, k;

            for (k = 0; k < n && y + k < H; k++) {
                screen[(size_t)(y + k) * pitch + x] = (u8)rand();
            }
        }
        if (f % 500 == 499) {
            /* A menu frame between: the whole screen, set another way. */
            gfx_draw_screen(screen, W, H, pitch, palette, 1.0f);
        } else {
            gfx_draw_layers(9, screen, snap, W, H, pitch, palette, 1.0f);
        }
        check_frame(screen, pitch, f);
    }
}

int main(void)
{
    gfx_init();
    run(W, 1);
    run(W + 16, 2);
    if (s_whole_uploads > 20 || s_rows_uploaded >= (long)FRAMES * 2 * H / 2) {
        printf("FAIL: %ld whole uploads, %ld rows: not part updates\n", s_whole_uploads,
               s_rows_uploaded);
        s_fail = 1;
    }
    /* A backend without part updates: whole uploads, still right. */
    s_rows_ok = 0;
    run(W, 3);
    gfx_shutdown();
    printf("gfx rows: %s\n", s_fail ? "FAIL" : "ok");
    return s_fail;
}
