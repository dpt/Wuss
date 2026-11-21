/* wuss/zoombox.c -- wuss - outlines that zoom from a launcher to a new task */

#include <assert.h>

#include "impl.h"

/* Steps from the start box to the end box. */
#define ZOOMBOX_STEPS 12

/* Frames each step is held for. */
#define ZOOMBOX_HOLD 1

/* Outlines drawn at once: the leading step and the ones just behind it. */
#define ZOOMBOX_TRAIL 3

/* The outline at "step" of the running animation, 0..ZOOMBOX_STEPS-1. */
static void zoombox_step_box(const wuss_t *wuss, int step, box_t *out)
{
  const box_t *a;
  const box_t *b;

  a = &wuss->zoombox.start;
  b = &wuss->zoombox.end;

  out->x0 = a->x0 + (b->x0 - a->x0) * step / (ZOOMBOX_STEPS - 1);
  out->y0 = a->y0 + (b->y0 - a->y0) * step / (ZOOMBOX_STEPS - 1);
  out->x1 = a->x1 + (b->x1 - a->x1) * step / (ZOOMBOX_STEPS - 1);
  out->y1 = a->y1 + (b->y1 - a->y1) * step / (ZOOMBOX_STEPS - 1);
}

/* Invalidate the edges of the outline at "step", if it is one. */
static void zoombox_invalidate_step(wuss_t *wuss, int step)
{
  box_t box;

  if (step < 0 || step >= ZOOMBOX_STEPS)
    return;

  zoombox_step_box(wuss, step, &box);
  wuss__invalidate_edges(wuss, &box);
}

void wuss_zoombox_arm(wuss_t *wuss, const box_t *from)
{
  assert(wuss != NULL);

  wuss->zoombox.from = (from != NULL) ? *from : (box_t) BOX_INIT;
}

void wuss__zoombox_take(wuss_t *wuss, const box_t *to)
{
  int step;

  if (box_is_empty(&wuss->zoombox.from))
    return;

  /* a zoom still running is cut short by the new one */
  for (step = wuss->zoombox.step - ZOOMBOX_TRAIL + 1;
       step <= wuss->zoombox.step;
       step++)
    zoombox_invalidate_step(wuss, step);

  wuss->zoombox.start = wuss->zoombox.from;
  wuss->zoombox.end   = *to;
  wuss->zoombox.step  = 0;
  wuss->zoombox.hold  = 0;
  wuss->zoombox.from  = (box_t) BOX_INIT;

  zoombox_invalidate_step(wuss, 0);
}

/* Called from idle.c once a frame: move the trail one step on. Only the
 * outline that leaves the tail and the one added at the head change. The
 * trail runs past the last step so that it closes up on the end box. */
void wuss__zoombox_tick(wuss_t *wuss)
{
  if (wuss->zoombox.step < 0)
    return;

  if (++wuss->zoombox.hold < ZOOMBOX_HOLD)
    return;
  wuss->zoombox.hold = 0;

  zoombox_invalidate_step(wuss, wuss->zoombox.step - ZOOMBOX_TRAIL + 1);
  wuss->zoombox.step++;
  if (wuss->zoombox.step >= ZOOMBOX_STEPS + ZOOMBOX_TRAIL - 1)
  {
    wuss->zoombox.step = -1;
    return;
  }
  zoombox_invalidate_step(wuss, wuss->zoombox.step);
}

/* Called from redraw.c after the drag, over every window. The edges are the
 * pixels zoombox_invalidate_step marks, so the redraw clip needs no pin. */
void wuss__zoombox_draw(wuss_t *wuss)
{
  colour_t black;
  int      step;
  box_t    box;

  if (wuss->zoombox.step < 0)
    return;

  black = wuss->palette[wuss__resolve_colour(wuss, wuss_COLOUR_BLACK)];
  for (step = wuss->zoombox.step - ZOOMBOX_TRAIL + 1;
       step <= wuss->zoombox.step;
       step++)
  {
    if (step < 0 || step >= ZOOMBOX_STEPS)
      continue;

    zoombox_step_box(wuss, step, &box);
    screen_draw_rect(wuss->scr, box.x0, box.y0, box_size(&box), black);
  }
}
