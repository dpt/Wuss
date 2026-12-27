/* wuss/window/set-overlay.c -- wuss - minimal window manager */

#include "geom/box.h"

#include "../impl.h"

/* Invalidate the overlay's place at the bottom left of "content", moved by
 * (dx, dy), as far as it lies in "clip". */
static void invalidate_overlay(wuss_window_t *window,
                               const box_t   *content,
                               int            dx,
                               int            dy,
                               const box_t   *clip)
{
  box_t box;

  box.x0 = content->x0 + dx;
  box.y0 = content->y1 + dy - window->overlay.h;
  box.x1 = box.x0 + window->overlay.w;
  box.y1 = box.y0 + window->overlay.h;
  if (box_intersection(&box, clip, &box))
    return;

  wuss__invalidate_clipped(window, &box);
}

void wuss__overlay_repaint(wuss_window_t *window,
                           const box_t   *before,
                           int            dx,
                           int            dy)
{
  box_t content;

  if (window->overlay.w <= 0 || window->overlay.h <= 0 ||
      (window->flags & wuss_WINDOW_HIDDEN))
    return;

  wuss__content_box(window, &content);
  invalidate_overlay(window, before, dx, dy, &content);
  invalidate_overlay(window, &content, 0, 0, &content);
}

void wuss_window_set_overlay(wuss_window_t *window, size2d_t size)
{
  window->overlay = size;
}
