/*
 * race/view.h - the race's picture each frame.
 */

#ifndef IGN_RACE_VIEW_H
#define IGN_RACE_VIEW_H

#include "types.h"

extern s32 r_54f934;    /* the debug camera behind the car */

void race_view(double dt);

/* Frame interpolation (a port addition, race.c): race_view_defer before
 * a step's race_view keeps its 3D from being drawn, race_view_snapshot
 * after it keeps the step's cameras and objects, and race_view_interp
 * draws and shows the 3D at t between the last two steps (0 the one
 * before, 1 the last). */
extern int g_race_interp;
void race_view_defer(void);
void race_view_snapshot(void);
void race_view_interp(double t);

#endif /* IGN_RACE_VIEW_H */
