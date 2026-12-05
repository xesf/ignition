/*
 * race/view.c - the race's picture each frame (0x436990): which camera
 * shows the race, the 3D through it, the HUD over it, and the fades and
 * screens around the race.
 *
 * The port draws the 3D on the GPU (race_draw_view) under the back
 * buffer, so what the original fills into the back buffer before the 3D
 * (the sky, track 2's band) is filled into the view instead.
 */

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "lisa/sprite.h"
#include "game.h"
#include "prof.h"
#include "race/race.h"
#include "race/cars.h"
#include "race/contact.h"
#include "race/data.h"
#include "race/debug.h"
#include "race/frame.h"
#include "race/hud.h"
#include "race/init.h"
#include "race/results.h"
#include "race/misc.h"
#include "race/view.h"
#include "scene.h"
#include "startup.h"
#include "stubs.h"
#include "video.h"

s32 r_54f92c;                           /* the lens wobbles */
s32 r_54f934;                           /* the debug camera behind the car */
s32 r_4949bc;                           /* the replay camera's numbers on screen */
s32 r_601664;                           /* the place the TV camera follows */
s32 r_563bec;                           /* the replay camera's roll */
s32 r_563c14;                           /* the replay camera: 1 looks at a car, 2 rides with it */
s32 r_563c5c;                           /* the car it watches */
double r_563c48, r_563c40, r_563c50;    /* where it rides, from the car */
s32 r_54f9d8, r_54f9dc, r_54f9e0;       /* its last place, for a car that is gone */
s32 r_553098, r_5530a0, r_55309c;       /* and its last target */

/* A camera pose: place, then pitch and yaw in tenths of a degree. */
struct pose {
    double x, y, z, pitch, yaw;
};

/* 900 - the heading in tenths of a degree, into 0..3599. */
static double yaw_of(double heading)
{
    double y = heading * -572.957795130822 + 900.0;

    while (y < 0.0) {
        y += 3600.0;
    }
    while (y > 3599.0) {
        y -= 3600.0;
    }
    return y;
}

/* The pose of car i's chase camera, or looking back. */
static void chase_pose(int i, struct pose *p)
{
    const struct race_cam *cam = &g_race_cams[i];

    if (g_cars[i].look_back == 0) {
        p->x = cam->x;
        p->z = cam->z;
        p->yaw = cam->yaw;
    } else {
        p->x = cam->back_x;
        p->z = cam->back_z;
        p->yaw = cam->back_yaw;
    }
    p->y = cam->f38 + cam->height;
    p->pitch = cam->f48 + cam->f40 + cam->f30;
}

/* The debug camera: 150 behind car i and 100 up, looking down at 15
 * degrees. */
static void debug_pose(int i, struct pose *p)
{
    const struct car *c = &g_cars[i];

    p->x = cos(c->heading) * -150.0 + c->x;
    p->y = c->y + 100.0;
    p->z = sin(c->heading) * -150.0 + c->z;
    p->pitch = 150.0;
    p->yaw = yaw_of(c->heading);
}

/* One of the track's cameras over the finish, bobbing a little. */
static void finish_pose(int cam, double bob, struct pose *p)
{
    const float *f = &g_finish_cams[(g_track * 3 + cam) * 5];

    p->x = f[0];
    p->y = bob + f[1];
    p->z = f[2];
    p->pitch = f[3] * 180.0f * 3.1830988618379;
    p->yaw = f[4] * 180.0f * 3.1830988618379;
}

/* 0x438050
 * The TV camera's car: the best placed car still racing (in an
 * elimination race the worst placed that is not last), changed to only
 * after it has been the one for 20 frames. Returns that car's place,
 * Count + 1 for none. */
static s32 tv_pick(void)
{
    s32 best;
    int i, pick = g_view_car;

    if (g_race_mode == 3) {
        best = 1;
        for (i = 0; i < g_driver_count; i++) {
            if (g_cars[i].f528 == 0 && g_cars[i].grid > best) {
                best = g_cars[i].grid;
                pick = i;
            }
        }
        if (best == 1) {
            best = g_driver_count + 1;
        }
    } else {
        best = g_driver_count + 1;
        for (i = 0; i < g_driver_count; i++) {
            if (g_cars[i].f528 == 0 && g_cars[i].grid < best) {
                best = g_cars[i].grid;
                pick = i;
            }
        }
    }
    if (pick == g_view_car) {
        r_4949a8 = 0;
    } else if (++r_4949a8 > 20) {
        g_view_car = pick;
    }
    return best;
}

/* 0x43ec70: the replay camera's numbers, a debug display. */
static void replay_numbers(void)
{
    if (r_4949bc != 0) {
        STUB(0x43ec70, "replay_numbers");
    }
}

/* Whether the players are done: the one player, or both of two. */
static int players_finished(void)
{
    if (g_two_players == 0) {
        return g_cars[0].f528 == 1;
    }
    return g_two_players == 1 && g_cars[0].f528 == 1 && g_cars[1].f528 == 1;
}

static void put_scene(const struct pose *p, int cam)
{
    struct scene *sc = g_scene;

    sc->stage_lookat = 0;
    sc->x = p->x;
    sc->y = p->y;
    sc->z = p->z;
    sc->pitch = p->pitch;
    sc->yaw = p->yaw;
    sc->roll = 0.0;
    sc->target_roll = 0;
    sc->focal_x = g_race_cams[cam].f58;
    sc->focal_y = g_race_cams[cam].f5c;
    sc->near_ofs = (s32)g_race_cams[cam].f60;
}

/* The group of placements car i's segment shows (0x63c5d8). */
static s32 group_at(int i)
{
    s32 seg = g_cars[i].f364;
    s32 plc = seg >= 0 ? g_track_links[seg].plc : g_track_links[-seg].alt_plc;

    return g_plc_extra[plc].f0;
}

/* The start lights blink between 60 and 130. */
static int lights_on(void)
{
    return r_552e48 >= 60.0 && r_552e48 < 130.0 && (s32)(r_552e48 * 0.125) % 2 == 0;
}

/* Frame interpolation (a port addition): while a step's view is
 * deferred, draw_3d keeps each view's camera instead of drawing it. */
struct view_rec {
    struct scene cam;
    int x0, x1, first;
    s32 group;
};

static int s_defer;
static struct view_rec s_rec[2], s_cur[2], s_prev[2];
static int s_rec_n, s_cur_n, s_prev_n;
static struct scene_obj *s_snap_cur, *s_snap_prev, *s_snap_save;
static int s_snap_n, s_snap_cap, s_snap_valid;

/* The 3D through g_scene: the visible cells' objects, at the GPU's
 * resolution. */
static void draw_3d(int x0, int x1, int first)
{
    if (s_defer) {
        if (s_rec_n < 2) {
            struct view_rec *r = &s_rec[s_rec_n++];

            r->cam = *g_scene;
            r->x0 = x0;
            r->x1 = x1;
            r->first = first;
            r->group = g_scene_group;
        }
        if (first) {
            memset(g_back_buffer, 0, (size_t)g_screen_width * g_screen_height);
        }
        race_view_fill_reset();
        return;
    }
    prof_begin(PROF_GATHER);
    {
        /* The view takes the drawable's shape (race_draw_view): wider
         * than 4:3, it sees past the original's cells at the sides. */
        int w, h;

        video_drawable_size(&w, &h);
        scene_set_reach(h > 0 ? (double)w / h / (4.0 / 3.0) * (x1 - x0) / g_screen_width : 1.0);
    }
    scene_gather_view();
    prof_end(PROF_GATHER);
    prof_begin(PROF_3D);
    race_draw_view(g_scene, g_scene_visible, g_scene->obj_count, x0, x1, first);
    prof_end(PROF_3D);
}

/* The view's place on the screen: the 3D is drawn over the whole
 * screen, so only the rows filled before it use the rectangle. */
static void fill_rows(const struct race_driver *d, int rows, int index)
{
    race_view_fill(d->view_y0, d->view_y0 + rows, index);
}

/* Track 2's band, and the sky behind the debug camera. */
static void fills(void)
{
    if (g_track == 2) {
        int band = g_screen_height / 200 * 25;

        fill_rows(&g_drivers[g_view_car], band, 0x72);
        if (g_two_players == 1 && r_552f58 == 0) {
            fill_rows(&g_drivers[1], band, 0x72);
        }
    }
    if (r_54f934 == 1) {
        const struct race_driver *d = &g_drivers[g_view_car];

        race_view_fill(d->view_y0, d->view_y1, (u8)g_sky_colour[g_track]);
        if (g_two_players == 1 && r_552f58 == 0) {
            race_view_fill(g_drivers[1].view_y0, g_drivers[1].view_y1, (u8)g_sky_colour[g_track]);
        }
    }
}

/* How far the scene gathers on some stretches of each track. */
static void gather_radius(void)
{
    s32 seg = g_cars[g_view_car].f364;
    s32 r = 0;

    switch (g_track) {
    case 5:
        r = seg > 27 && seg < 70 ? 30 : 0;
        break;
    case 3:
        r = seg > 0 && seg < 30 ? 25 : seg > 187 && seg < 197 ? 30 : 0;
        break;
    case 2:
        return;
    case 1:
        r = seg > -124 && seg < -113 ? 30 : 0;
        break;
    case 0:
        r = seg > 36 && seg < 46 ? 30 : seg > 124 && seg < 140 ? 35 : 0;
        break;
    case 4:
        r = seg > 6 && seg < 14 ? 35 : 0;
        break;
    default:
        return;
    }
    g_scene->gather_radius = r;
}

/* The replay camera (r_5532b0): at a place, or looking at a car, or
 * riding with it. */
static void replay_camera(void)
{
    struct scene *sc = g_scene;
    const struct car *c = &g_cars[r_563c5c];

    sc->target_roll = r_563bec;
    if (r_563c14 == 1) {
        sc->stage_lookat = 1;
        sc->target_x = (s32)c->x;
        sc->target_y = (s32)c->y;
        sc->target_z = (s32)c->z;
    }
    if (r_563c14 != 2) {
        return;
    }
    sc->stage_lookat = 1;
    if (c->f354 == 0 && c->f358 == 0 && c->f35c == 0) {
        sc->x = c->x + r_563c48;
        r_5532c0 = sc->x;
        sc->y = c->y + r_563c40;
        r_5532b8 = sc->y;
        sc->z = c->z + r_563c50;
        r_553288 = sc->z;
        sc->target_x = (s32)c->x;
        sc->target_y = (s32)c->y;
        sc->target_z = (s32)c->z;
        r_54f9d8 = (s32)sc->x;
        r_54f9dc = (s32)sc->y;
        r_54f9e0 = (s32)sc->z;
        /* The original saves target_x three times. */
        r_553098 = sc->target_x;
        r_5530a0 = sc->target_x;
        r_55309c = sc->target_x;
    } else {
        /* And puts x in all three. */
        sc->x = r_54f9d8;
        sc->y = r_54f9d8;
        sc->z = r_54f9d8;
        sc->target_x = r_553098;
        sc->target_y = r_5530a0;
        sc->target_z = r_55309c;
    }
}

/* The four corner pieces over a full screen view. */
static void corners(void)
{
    const s32 *r = g_position_icon_rect;
    s32 x1 = g_drivers[0].view_x1, y1 = g_drivers[0].view_y1;
    struct sprite_pos pos;

    pos.x = 0;
    pos.y = 0;
    sprite_draw(g_position_icons[0], &pos, NULL);
    pos.x = (x1 - r[2]) << 8;
    pos.y = 0;
    sprite_draw(g_position_icons[1], &pos, NULL);
    pos.x = 0;
    pos.y = (y1 - r[3]) << 8;
    sprite_draw(g_position_icons[2], &pos, NULL);
    pos.x = (x1 - r[2]) << 8;
    pos.y = (y1 - r[3]) << 8;
    sprite_draw(g_position_icons[3], &pos, NULL);
}

/* 0x436990 */
void race_view(double dt)
{
    struct pose one, two = { 0 };
    struct scene_desc *lights = &g_arrow_objs[g_driver_count];
    int split = g_two_players == 1 && r_552f58 == 0;

    if (r_54f92c == 1) {
        r_525e2c = (float)(r_525e2c + 0.1);
        g_scene->zoom = sin(r_525e2c);
    }
    if (r_494990 == 1) {
        memset(g_back_buffer, 0, (size_t)g_screen_width * g_screen_height);
    }
    gather_radius();
    fills();

    chase_pose(g_view_car, &one);
    if (r_54f934 == 1) {
        debug_pose(g_view_car, &one);
    }
    if (split) {
        chase_pose(1, &two);
        if (r_54f934 == 1) {
            debug_pose(1, &two);
        }
    }
    /* Two counters after the start, to 120. */
    if (r_527f40[0] >= 0 && r_527f40[0] < 120) {
        r_527f40[0] = (s32)(r_527f40[0] + dt);
    }
    if (r_527f40[1] >= 0 && r_527f40[1] < 120) {
        r_527f40[1] = (s32)(r_527f40[1] + dt);
    }
    if ((0.0 <= r_54f980 && r_54f980 < 120.0) || r_5530a8 == 7) {
        /* The players have just finished: time it, and each player's
         * own count to 25. */
        r_54f980 += dt;
        if (g_cars[0].f528 == 1 && g_cars[0].f5d4 < 25) {
            g_cars[0].f5d4 = (s32)(g_cars[0].f5d4 + dt);
        }
        if (g_cars[1].f528 == 1 && g_cars[1].f5d4 < 25) {
            g_cars[1].f5d4 = (s32)(g_cars[1].f5d4 + dt);
        }
    } else if (!(r_54f980 < 120.0) && players_finished()) {
        double bob = sin(g_race_clock * 0.05) * 8.0;

        if (r_563d20 != 3) {
            finish_pose(r_563d20, bob, &one);
            if (split) {
                finish_pose(0, bob, &two);
            }
        } else {
            r_601664 = tv_pick();
            if (g_driver_count - r_601664 == -1) {
                /* No one left racing: back to the first camera. */
                r_563d20 = 0;
                g_view_car = 0;
                finish_pose(0, bob, &one);
                if (split) {
                    finish_pose(0, bob, &two);
                }
            } else {
                const struct race_cam *cam = &g_race_cams[g_view_car];

                one.x = cam->back_x;
                one.z = cam->back_z;
                one.y = cam->f38 + cam->height;
                one.yaw = cam->back_yaw;
                one.pitch = cam->f48 + cam->f40 + cam->f30;
            }
        }
    }
    if (r_5532b0 == 1) {
        one.x = r_5532c0;
        one.y = r_5532b8;
        one.z = r_553288;
        one.pitch = r_6192f8 * 572.957795130822;
        one.yaw = r_619318 * 572.957795130822;
    }

    put_scene(&one, g_view_car);
    if (g_two_players == 0) {
        g_scene->center_x = g_screen_width / 2;
    } else if (g_two_players == 1) {
        g_scene->center_x = g_screen_width / 4 * 3;
    }
    if (r_552f58 == 1) {
        g_scene->center_x = g_screen_width / 2;
    }
    if (r_5532b0 == 1) {
        replay_camera();
    }
    if (lights_on() && lights->in_grid == 0) {
        scene_obj_link(lights);
    }
    g_scene_group = r_54f980 < 120.0 ? group_at(g_view_car) : 0;
    /* Split, the first player has the right half. */
    draw_3d(split ? g_screen_width / 2 : 0, g_screen_width, 1);
    if (lights->in_grid == 1) {
        scene_obj_unlink(lights);
    }
    if ((g_cars[0].f528 == 0 || r_54f980 <= 120.0) && r_5532b0 == 0) {
        prof_begin(PROF_HUD);
        race_hud(g_view_car, 0);
        prof_end(PROF_HUD);
    }
    if (r_4949b4) {
        race_debug_lines();
    }

    if (split) {
        /* The second player's view, in the left half. */
        put_scene(&two, 1);
        g_scene->center_x = g_screen_width / 4;
        if (lights_on() && lights[1].in_grid == 0) {
            scene_obj_link(&lights[1]);
        }
        g_scene_group = group_at(1);
        draw_3d(0, g_screen_width / 2, 0);
        if (lights[1].in_grid == 1) {
            scene_obj_unlink(&lights[1]);
        }
        if (g_cars[1].f528 == 0 || r_54f980 <= 120.0) {
            race_hud(1, 1);
        }
    }
    replay_numbers();
    if (0.0 <= r_552e48 && r_552e48 < 100.0) {
        race_iris((s32)r_552e48);
    }
    if (players_finished() && !(r_54f980 < 120.0) && r_563c60 == 0 && r_5532b0 == 0) {
        prof_begin(PROF_RESULTS);
        race_results();
        prof_end(PROF_RESULTS);
    }
    if (r_527f28 == 0 && (g_two_players == 0 || r_552f58 == 1)) {
        corners();
    }
    if (r_563c60 == 1) {
        r_552f4c = (s32)(r_552f4c - dt);
        if (r_552f4c <= 0) {
            race_save_results();
            r_563d88 = 2;
        }
        race_iris(r_552f4c);
    }
    if (split) {
        int x;

        for (x = g_screen_width / 2 - 1; x < g_screen_width / 2 + 1; x++) {
            for (int y = 0; y < g_screen_height; y++) {
                g_back_buffer[y * g_screen_width + x] = 0;
            }
        }
    }
}

/* ---------------------------------------------- frame interpolation */

void race_view_defer(void)
{
    s_defer = 1;
    s_rec_n = 0;
}

/* After the step's view: its cameras, and where every object is. */
void race_view_snapshot(void)
{
    struct scene_obj *pool, *t;
    int n;

    s_defer = 0;
    memcpy(s_prev, s_cur, sizeof(s_cur));
    s_prev_n = s_cur_n;
    memcpy(s_cur, s_rec, sizeof(s_rec));
    s_cur_n = s_rec_n;

    pool = scene_obj_pool(&n);
    if (pool == NULL || n <= 0) {
        s_snap_valid = 0;
        return;
    }
    if (n > s_snap_cap) {
        free(s_snap_cur);
        free(s_snap_prev);
        free(s_snap_save);
        s_snap_cur = calloc((size_t)n, sizeof(*s_snap_cur));
        s_snap_prev = calloc((size_t)n, sizeof(*s_snap_prev));
        s_snap_save = calloc((size_t)n, sizeof(*s_snap_save));
        if (s_snap_cur == NULL || s_snap_prev == NULL || s_snap_save == NULL) {
            s_snap_cap = 0;
            s_snap_valid = 0;
            return;
        }
        s_snap_cap = n;
        s_snap_valid = 0;
    }
    t = s_snap_prev;
    s_snap_prev = s_snap_cur;
    s_snap_cur = t;
    memcpy(s_snap_cur, pool, (size_t)n * sizeof(*pool));
    /* The previous one counts once there is one of the same pool. */
    s_snap_valid = s_snap_valid == 0 || s_snap_n != n ? (s_snap_n = n, -1) : 1;
}

/* Further than this between two steps (world units, tenths of a
 * degree) is a jump, not movement: no in-betweens. */
#define JUMP_DIST 1200
#define JUMP_ANGLE 600.0

static double wrap_angle(double d)
{
    d = fmod(d, 3600.0);
    if (d > 1800.0) {
        d -= 3600.0;
    } else if (d < -1800.0) {
        d += 3600.0;
    }
    return d;
}

/* From a to b, by t, the shorter way round; kept in 0..3599 when b is. */
static double lerp_angle(double a, double b, double t)
{
    double r = a + wrap_angle(b - a) * t;

    if (b >= 0.0 && b < 3600.0) {
        if (r < 0.0) {
            r += 3600.0;
        } else if (r >= 3600.0) {
            r -= 3600.0;
        }
    }
    return r;
}

static s32 lerp_i(s32 a, s32 b, double t)
{
    return (s32)floor(a + (b - a) * t + 0.5);
}

static int far_apart(double dx, double dy, double dz)
{
    return dx * dx + dy * dy + dz * dz > (double)JUMP_DIST * JUMP_DIST;
}

static void lerp_cam(struct scene *out, const struct scene *a, const struct scene *b, double t)
{
    *out = *b;
    if (far_apart(b->x - a->x, b->y - a->y, b->z - a->z)
        || fabs(wrap_angle(b->yaw - a->yaw)) > JUMP_ANGLE
        || fabs(wrap_angle(b->pitch - a->pitch)) > JUMP_ANGLE
        || a->stage_lookat != b->stage_lookat) {
        return;
    }
    out->x = a->x + (b->x - a->x) * t;
    out->y = a->y + (b->y - a->y) * t;
    out->z = a->z + (b->z - a->z) * t;
    out->pitch = lerp_angle(a->pitch, b->pitch, t);
    out->yaw = lerp_angle(a->yaw, b->yaw, t);
    out->roll = lerp_angle(a->roll, b->roll, t);
    out->target_x = lerp_i(a->target_x, b->target_x, t);
    out->target_y = lerp_i(a->target_y, b->target_y, t);
    out->target_z = lerp_i(a->target_z, b->target_z, t);
}

static s16 lerp_obj_angle(s16 a, s16 b, double t)
{
    return (s16)floor(lerp_angle(a, b, t) + 0.5);
}

/* Puts the objects that moved between the steps at t, keeping where
 * they are in s_snap_save; returns how many. */
static int place_objects(double t, int **moved_out)
{
    static int *moved;
    static int moved_cap;
    struct scene_obj *pool;
    int i, n, m = 0;

    *moved_out = NULL;
    if (s_snap_valid != 1) {
        return 0;
    }
    pool = scene_obj_pool(&n);
    if (pool == NULL || n != s_snap_n) {
        return 0;
    }
    if (n > moved_cap) {
        free(moved);
        moved = malloc((size_t)n * sizeof(*moved));
        moved_cap = moved != NULL ? n : 0;
        if (moved == NULL) {
            return 0;
        }
    }
    for (i = 0; i < n; i++) {
        struct scene_obj *o = &pool[i];
        const struct scene_obj *a = &s_snap_prev[i], *b = &s_snap_cur[i];

        if (o->mesh == NULL || o->mesh != b->mesh || a->mesh != b->mesh) {
            continue;
        }
        if (a->x == b->x && a->y == b->y && a->z == b->z && a->ax == b->ax && a->ay == b->ay
            && a->az == b->az) {
            continue;
        }
        if (far_apart((double)b->x - a->x, (double)b->y - a->y, (double)b->z - a->z)
            || fabs(wrap_angle((double)b->ax - a->ax)) > JUMP_ANGLE
            || fabs(wrap_angle((double)b->ay - a->ay)) > JUMP_ANGLE
            || fabs(wrap_angle((double)b->az - a->az)) > JUMP_ANGLE) {
            continue;
        }
        s_snap_save[i] = *o;
        o->x = lerp_i(a->x, b->x, t);
        o->y = lerp_i(a->y, b->y, t);
        o->z = lerp_i(a->z, b->z, t);
        o->ax = lerp_obj_angle(a->ax, b->ax, t);
        o->ay = lerp_obj_angle(a->ay, b->ay, t);
        o->az = lerp_obj_angle(a->az, b->az, t);
        moved[m++] = i;
    }
    *moved_out = moved;
    return m;
}

static void restore_objects(const int *moved, int m)
{
    struct scene_obj *pool;
    int i, n;

    pool = scene_obj_pool(&n);
    for (i = 0; i < m; i++) {
        struct scene_obj *o = &pool[moved[i]];
        const struct scene_obj *s = &s_snap_save[moved[i]];

        o->x = s->x;
        o->y = s->y;
        o->z = s->z;
        o->ax = s->ax;
        o->ay = s->ay;
        o->az = s->az;
    }
}

void race_view_interp(double t)
{
    struct scene keep = *g_scene;
    s32 keep_group = g_scene_group;
    struct scene_desc *lights = &g_arrow_objs[g_driver_count];
    int *moved, m, v;

    if (s_cur_n == 0) {
        present_back_buffer();
        return;
    }
    m = place_objects(t, &moved);
    race_view_fill_reset();
    fills();
    g_race_view_keep_back = 1;
    for (v = 0; v < s_cur_n; v++) {
        const struct view_rec *b = &s_cur[v];
        const struct view_rec *a = s_prev_n == s_cur_n ? &s_prev[v] : b;
        int linked = 0;

        lerp_cam(g_scene, &a->cam, &b->cam, t);
        g_scene_group = b->group;
        if (lights_on() && lights[v].in_grid == 0) {
            scene_obj_link(&lights[v]);
            linked = 1;
        }
        draw_3d(b->x0, b->x1, b->first);
        if (linked && lights[v].in_grid == 1) {
            scene_obj_unlink(&lights[v]);
        }
    }
    g_race_view_keep_back = 0;
    restore_objects(moved, m);
    *g_scene = keep;
    g_scene_group = keep_group;
    present_back_buffer();
}
