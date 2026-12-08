/* wuss/autoscroll.c -- scroll a window while a drag nears its edges */

#include <assert.h>
#include <stdlib.h>

#include "impl.h"

/* wuss_t::autoscroll.state */
enum
{
  wuss_AUTOSCROLL_STATE_IDLE,     /* pointer between the zones */
  wuss_AUTOSCROLL_STATE_PAUSING,  /* pointer in a zone, timing the pause */
  wuss_AUTOSCROLL_STATE_SCROLLING
};

result_t wuss_autoscroll_start(wuss_window_t          *window,
                               wuss_autoscroll_flags_t flags,
                               const inset_t          *zones,
                               int                     pause_ms)
{
  wuss_t *wuss;

  if (window == NULL || zones == NULL ||
      zones->t < 0 || zones->r < 0 || zones->b < 0 || zones->l < 0)
    return result_BAD_ARG;

  wuss = window->wuss;
  if (!wuss__pointer_held(wuss))
    return result_BAD_ARG;

  wuss->autoscroll.window   = window;
  wuss->autoscroll.flags    = flags;
  wuss->autoscroll.zones    = *zones;
  wuss->autoscroll.pause_ms = pause_ms < 0 ? WUSS_AUTOSCROLL_PAUSE_MS
                                           : pause_ms;
  wuss->autoscroll.state    = wuss_AUTOSCROLL_STATE_IDLE;

  return result_OK;
}

void wuss_autoscroll_stop(wuss_t *wuss)
{
  assert(wuss != NULL);

  wuss->autoscroll.window = NULL;
}

/* One axis: how far "p" lies past the inner edge of the zone at either end
 * of [lo, hi), negative towards lo, or zero between the zones. */
static int autoscroll_depth(int p, int lo, int hi, int zlo, int zhi)
{
  if (p < lo + zlo)
    return p - (lo + zlo);
  if (p >= hi - zhi)
    return p - (hi - zhi) + 1;
  return 0;
}

/* The step for a depth: half of it, rounded away from zero, capped. */
static int autoscroll_step(int depth)
{
  int step;

  step = MIN((abs(depth) + 1) / 2, WUSS_AUTOSCROLL_MAX);
  return depth < 0 ? -step : step;
}

void wuss__autoscroll_tick(wuss_t *wuss)
{
  wuss_window_t *win;
  box_t          content;
  point_t        p;
  point_t        depth;
  int            past;
  point_t        before;

  win = wuss->autoscroll.window;
  if (win == NULL)
    return;

  /* autoscrolling lives as long as the drag or capture it was started in */
  if (!wuss__pointer_held(wuss))
  {
    wuss->autoscroll.window = NULL;
    return;
  }

  p = wuss->pointer;
  wuss__content_box(win, &content);

  depth = POINT(0, 0);
  past  = 0;
  if (wuss->autoscroll.flags & wuss_AUTOSCROLL_HORIZONTAL)
  {
    depth.x = autoscroll_depth(p.x, content.x0, content.x1,
                               wuss->autoscroll.zones.l,
                               wuss->autoscroll.zones.r);
    past   |= p.x < content.x0 || p.x >= content.x1;
  }
  if (wuss->autoscroll.flags & wuss_AUTOSCROLL_VERTICAL)
  {
    depth.y = autoscroll_depth(p.y, content.y0, content.y1,
                               wuss->autoscroll.zones.t,
                               wuss->autoscroll.zones.b);
    past   |= p.y < content.y0 || p.y >= content.y1;
  }

  if (depth.x == 0 && depth.y == 0)
  {
    wuss->autoscroll.state = wuss_AUTOSCROLL_STATE_IDLE;
    return;
  }

  if (wuss->autoscroll.state == wuss_AUTOSCROLL_STATE_IDLE)
  {
    wuss->autoscroll.state    = wuss_AUTOSCROLL_STATE_PAUSING;
    wuss->autoscroll.since_ms = wuss->now_ms;
  }
  if (wuss->autoscroll.state == wuss_AUTOSCROLL_STATE_PAUSING && !past &&
      wuss->now_ms - wuss->autoscroll.since_ms <
      (unsigned int) wuss->autoscroll.pause_ms)
    return;
  wuss->autoscroll.state = wuss_AUTOSCROLL_STATE_SCROLLING;

  before = win->scroll;
  wuss__scroll_step(win, POINT(autoscroll_step(depth.x),
                               autoscroll_step(depth.y)));
  if (win->scroll.x == before.x && win->scroll.y == before.y)
    return;

  /* the pointer is still but the content moved under it */
  if (wuss->capture == win)
    (void) wuss__capture_deliver(wuss, p, wuss_BUTTON_SELECT,
                                 wuss_MOUSE_MOVE);
}

/* Called from wuss_window_destroy: the struct is about to be freed. */
void wuss__autoscroll_forget_window(wuss_t *wuss, wuss_window_t *window)
{
  if (wuss->autoscroll.window == window)
    wuss->autoscroll.window = NULL;
}
