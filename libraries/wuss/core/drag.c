/* wuss/drag.c -- wuss - minimal window manager */

#include <limits.h>

#include "impl.h"

/* Whether the drag shows its solid image rather than the ants. Read live, so
 * wuss_set_config can flip it mid-drag (it invalidates the whole screen). */
static int drag_is_solid(const wuss_t *wuss)
{
  return wuss->drag.draw != NULL &&
         (wuss->input.flags & wuss_INPUT__OUTLINE_DRAGS) == 0;
}

static void draw_bitmap(screen_t *scr, const box_t *box, void *opaque)
{
  (void) screen_copy_bitmap(scr, box->x0, box->y0, opaque);
}

/* Whether the drag casts a shadow. Only a bitmap does: its alpha gives the
 * shadow's shape, where an object's drawer says nothing of its outline. */
static int drag_has_shadow(const wuss_t *wuss)
{
  return drag_is_solid(wuss) && wuss->drag.draw == draw_bitmap;
}

/* Invalidate what the drag paints at "box": all of it for a solid image, and
 * its shadow, only the edges for the ants. */
static void invalidate_drawn(wuss_t *wuss, const box_t *box)
{
  box_t painted;

  if (!drag_is_solid(wuss))
  {
    wuss__invalidate_edges(wuss, box);
    return;
  }

  painted = *box;
  if (drag_has_shadow(wuss))
  {
    painted.x1 += WUSS_DRAG_SHADOW_OFFSET;
    painted.y1 += WUSS_DRAG_SHADOW_OFFSET;
  }
  wuss_invalidate(wuss, &painted);
}

static void box_for_pointer(const wuss_t *wuss, point_t p, box_t *out)
{
  *out = (box_t) BOX_POS_SIZE(p.x - wuss->drag.hotspot.x,
                              p.y - wuss->drag.hotspot.y,
                              wuss->drag.size.w, wuss->drag.size.h);
}

static result_t drag_begin(wuss_window_t       *window,
                           size2d_t             size,
                           point_t              hotspot,
                           wuss_drag_draw_fn_t *draw,
                           void                *opaque)
{
  wuss_t *wuss;

  if (window == NULL || window->task->handle == NULL)
    return result_BAD_ARG;

  wuss = window->wuss;

  /* the drag owns the pointer from here: a press that was captured by the
   * window starting the drag must not keep intercepting moves and the release */
  wuss->capture = NULL;

  /* nor keep the bounds of the press that led here: the drag sets its own */
  wuss->pointer_bounds = (box_t) BOX_INIT;

  wuss->drag.window  = window;
  wuss->drag.button  = wuss_BUTTON_NONE; /* set by the icon drag caller */
  wuss->drag.size    = size;
  wuss->drag.hotspot = hotspot;
  wuss->drag.frame   = 0;
  wuss->drag.draw    = draw;
  wuss->drag.opaque  = opaque;
  wuss->drag.grab    = 0;
  box_for_pointer(wuss, wuss->pointer, &wuss->drag.box);
  wuss->drag.drawn = wuss->drag.box;
  invalidate_drawn(wuss, &wuss->drag.drawn);

  return result_OK;
}

static result_t drag_start(wuss_window_t       *window,
                           size2d_t             size,
                           point_t              hotspot,
                           wuss_drag_draw_fn_t *draw,
                           void                *opaque)
{
  if (size.w <= 0 || size.h <= 0)
    return result_BAD_ARG;

  return drag_begin(window, size, hotspot, draw, opaque);
}

result_t wuss_drag_start(wuss_window_t *window,
                         size2d_t       size,
                         point_t        hotspot)
{
  return drag_start(window, size, hotspot, NULL, NULL);
}

result_t wuss_drag_start_bitmap(wuss_window_t  *window,
                                const bitmap_t *bitmap,
                                point_t         hotspot)
{
  if (bitmap == NULL)
    return result_BAD_ARG;

  /* the drawer only reads the bitmap: the cast just fits the opaque slot */
  return drag_start(window, bitmap->size, hotspot, draw_bitmap,
                    (void *) bitmap);
}

result_t wuss_drag_start_object(wuss_window_t       *window,
                                size2d_t             size,
                                point_t              hotspot,
                                wuss_drag_draw_fn_t *draw,
                                void                *opaque)
{
  if (draw == NULL)
    return result_BAD_ARG;

  return drag_start(window, size, hotspot, draw, opaque);
}

/* The box the pointer can move within, from "p", before "window" runs out of
 * document to scroll. An axis with no scrollbar leaves it no room at all. */
static void grab_bounds(const wuss_window_t *window, point_t p, box_t *out)
{
  point_t max;

  max = wuss__scroll_clamp(window, POINT(INT_MAX, INT_MAX));

  *out = (box_t) BOX_POS_SIZE(p.x, p.y, 1, 1);
  if (window->flags & wuss_WINDOW_HSCROLL)
  {
    out->x0 += window->scroll.x - max.x;
    out->x1 += window->scroll.x;
  }
  if (window->flags & wuss_WINDOW_VSCROLL)
  {
    out->y0 += window->scroll.y - max.y;
    out->y1 += window->scroll.y;
  }
}

result_t wuss_drag_start_grab(wuss_window_t *window)
{
  result_t rc;
  wuss_t  *wuss;

  /* an empty box: the ants' paths all fall through to doing nothing */
  rc = drag_begin(window, SIZE2D(0, 0), POINT(0, 0), NULL, NULL);
  if (rc != result_OK)
    return rc;

  wuss = window->wuss;

  wuss->drag.grab         = 1;
  wuss->drag.grab_pointer = wuss->pointer;
  wuss->drag.grab_scroll  = window->scroll;
  grab_bounds(window, wuss->pointer, &wuss->pointer_bounds);

  return result_OK;
}

/* Called from mouse-move.c on every move while a drag is active: recompute
 * the ants box at the new pointer position. Nothing is invalidated here --
 * several moves can land in one frame, and invalidating every intermediate
 * box would overflow the dirty list into one big merged region; the next
 * wuss__drag_tick catches the painted box up instead.
 *
 * A grab scrolls instead, measuring from where it started rather than the last
 * move, so the content catches the pointer up after it strays past the end of
 * the document. */
void wuss__drag_move(wuss_t *wuss, point_t p)
{
  wuss_window_t *window;
  point_t        desired;

  if (!wuss->drag.grab)
  {
    box_for_pointer(wuss, p, &wuss->drag.box);
    return;
  }

  window    = wuss->drag.window;
  desired.x = wuss->drag.grab_scroll.x - (p.x - wuss->drag.grab_pointer.x);
  desired.y = wuss->drag.grab_scroll.y - (p.y - wuss->drag.grab_pointer.y);
  wuss__scroll_step(window, POINT(desired.x - window->scroll.x,
                                  desired.y - window->scroll.y));
}

/* Called from scroll.c once a wheel turn over the drag's own window has been
 * handled. A grab measures from where it started, so re-anchor it to the new
 * scroll offset, or the next move would undo the wheel's work. grab_scroll
 * stays as it was, for Escape to restore. */
void wuss__drag_scrolled(wuss_t *wuss)
{
  const wuss_window_t *window;

  if (!wuss->drag.grab)
    return;

  window = wuss->drag.window;

  wuss->drag.grab_pointer.x = wuss->pointer.x + window->scroll.x -
                              wuss->drag.grab_scroll.x;
  wuss->drag.grab_pointer.y = wuss->pointer.y + window->scroll.y -
                              wuss->drag.grab_scroll.y;
  grab_bounds(window, wuss->pointer, &wuss->pointer_bounds);
}

/* Called from idle.c once a frame while a drag is active: step the ants one
 * phase on and move them to the latest box, repainting only the edges they
 * leave and the edges they now sit on (the same four when the box has not
 * moved -- wuss_invalidate drops the repeats). A solid image does not march,
 * so it repaints only when it has moved, and then its whole old and new
 * boxes. */
void wuss__drag_tick(wuss_t *wuss)
{
  wuss->drag.frame++;
  if (drag_is_solid(wuss) &&
      box_equal(&wuss->drag.drawn, &wuss->drag.box))
    return;

  invalidate_drawn(wuss, &wuss->drag.drawn);
  wuss->drag.drawn = wuss->drag.box;
  invalidate_drawn(wuss, &wuss->drag.drawn);
}

/* Called before "area" of the screen is blitted: the drag is painted into the
 * framebuffer, so mark what it covers as stale, or the blit would carry a copy
 * of it along and leave that behind. */
void wuss__drag_pre_blit(wuss_t *wuss, const box_t *area)
{
  box_t reach;

  if (wuss->drag.window == NULL)
    return;

  reach     = wuss->drag.drawn;
  reach.x1 += WUSS_DRAG_SHADOW_OFFSET;
  reach.y1 += WUSS_DRAG_SHADOW_OFFSET;
  if (box_intersects(&reach, area))
    invalidate_drawn(wuss, &wuss->drag.drawn);
}

/* Called from mouse-click.c (a MOUSE_UP) and key.c (Escape) to end an active
 * drag: settles deferred POINTER_ENTER/EXIT, invalidates the ants box's last
 * position and delivers wuss_EVENT_DRAG_END. "drop" is the window under the
 * pointer, ignored (and reported NULL) when cancelled. */
void wuss__drag_end(wuss_t        *wuss,
                    point_t        p,
                    wuss_window_t *drop,
                    int            cancelled)
{
  wuss_window_t *window;
  wuss_event_t   event;

  window = wuss->drag.window;

  event.data.drag_end.drop_icon = NULL;
#ifdef WUSS_ICONBAR
  if (!cancelled && drop != NULL && drop == wuss->iconbar.window)
    event.data.drag_end.drop_icon = wuss__iconbar_hit_test(wuss, p);
#endif

  invalidate_drawn(wuss, &wuss->drag.drawn);
  wuss->drag.window = NULL;

  /* clamped, as a Ctrl-wheel zoom may have shrunk the document since */
  if (cancelled && wuss->drag.grab)
    wuss_window_set_scroll(window,
                           wuss__scroll_clamp(window, wuss->drag.grab_scroll));

  wuss__pointer_set_window(wuss, cancelled ? NULL : drop);

  event.kind                  = wuss_EVENT_DRAG_END;
  event.data.drag_end.drop    = cancelled ? NULL : drop;
  event.data.drag_end.point   = p;
  event.data.drag_end.cancelled = cancelled;
  event.data.drag_end.button  = wuss->drag.button;
  (void) wuss__deliver(window->task, window, &event);
}

/* Called from wuss_window_destroy: abandon an active drag whose source window
 * is closing. No wuss_EVENT_DRAG_END -- the task hears about the window
 * going through PRE_CLOSE/CLOSE, and may already have been sent QUIT. */
void wuss__drag_forget_window(wuss_t *wuss, wuss_window_t *window)
{
  if (wuss->drag.window != window)
    return;

  invalidate_drawn(wuss, &wuss->drag.drawn);
  wuss->drag.window = NULL;
}

/* Paint the silhouette of the dragged bitmap, offset from where the bitmap
 * itself will go. A shadow which fails to draw is simply left out. */
static void draw_shadow(wuss_t *wuss)
{
  const bitmap_t *bitmap;
  pixelfmt_t      format;
  box_t           box, clipped;
  colour_t        colour;

  bitmap = wuss->drag.opaque;
  format = pixelfmt_base(bitmap->format); /* it may be compressed */

  box_translated(&wuss->drag.drawn,
                 WUSS_DRAG_SHADOW_OFFSET, WUSS_DRAG_SHADOW_OFFSET,
                 &box);
  if (box_intersection(&box, &wuss->scr->clip, &clipped))
    return; /* wholly outside the redraw region */

  colour = wuss->palette[wuss__resolve_colour(wuss,
                                              wuss_COLOUR_BUTTON_SHADOW)];

  /* A deep bitmap with no alpha is a plain rectangle. Don't fade one:
   * screen_copy_bitmap_faded takes its unused byte for alpha. */
  if (pixelfmt_log2bpp(format) >= 4 && !pixelfmt_has_alpha(format))
  {
    screen_fill_rect(wuss->scr, box.x0, box.y0, bitmap->size, colour);
    return;
  }

  /* faded all the way: one flat colour, with the bitmap's own alpha */
  (void) screen_copy_bitmap_faded(wuss->scr, box.x0, box.y0, bitmap, colour,
                                  256);
}

/* Called from redraw.c, painted last so the drag sits over every window. A
 * solid image is handed to its drawer, clipped to its box, over its shadow if
 * it has one. Otherwise each edge starts its dash pattern "phase" steps in,
 * walking the pattern one step further round the box every frame so it
 * appears to march; corners keep the phase continuous rather than each edge
 * restarting at 0. */
void wuss__drag_draw(wuss_t *wuss)
{
  colour_t black;
  box_t    box, saved_clip, clipped;
  int      period, phase;

  if (wuss->drag.window == NULL)
    return;

  /* before the box is clipped to: the shadow falls partly outside it */
  if (drag_has_shadow(wuss))
    draw_shadow(wuss);

  black  = wuss->palette[wuss__resolve_colour(wuss, wuss_COLOUR_BLACK)];
  box    = wuss->drag.drawn;
  period = WUSS_DRAG_ANTS_ON + WUSS_DRAG_ANTS_OFF;
  phase  = wuss->drag.frame % period;

  /* Each dash pattern is anchored outside "box" (box.x0 - phase, etc.) so it
   * marches continuously; screen_draw_dashed_line only clips to the screen
   * and the caller's existing clip, neither of which stops it painting past
   * the box's own edge into pixels wuss__invalidate_edges() never marks dirty.
   * Pin the clip to box, intersected with whatever the caller (wuss_redraw /
   * wuss_redraw_dirty) already set, and restore it afterwards. */
  saved_clip = wuss->scr->clip;
  if (box_intersection(&box, &saved_clip, &clipped))
    return; /* box is wholly outside the redraw region */
  wuss->scr->clip = clipped;

  if (drag_is_solid(wuss))
  {
    wuss->drag.draw(wuss->scr, &box, wuss->drag.opaque);
    wuss->scr->clip = saved_clip;
    return;
  }

  screen_draw_dashed_line(wuss->scr, box.x0 - phase, box.y0, box.x1 - 1, box.y0,
                          WUSS_DRAG_ANTS_ON, WUSS_DRAG_ANTS_OFF, black);
  screen_draw_dashed_line(wuss->scr, box.x1 - 1 + phase, box.y1 - 1, box.x0, box.y1 - 1,
                          WUSS_DRAG_ANTS_ON, WUSS_DRAG_ANTS_OFF, black);
  screen_draw_dashed_line(wuss->scr, box.x0, box.y1 - 1 + phase, box.x0, box.y0,
                          WUSS_DRAG_ANTS_ON, WUSS_DRAG_ANTS_OFF, black);
  screen_draw_dashed_line(wuss->scr, box.x1 - 1, box.y0 - phase, box.x1 - 1, box.y1 - 1,
                          WUSS_DRAG_ANTS_ON, WUSS_DRAG_ANTS_OFF, black);

  wuss->scr->clip = saved_clip;
}
