/* wuss/furniture/drag-resize.c -- wuss - minimal window manager */

#include "base/utils.h"

#include "../core/types.h"
#include "../core/geometry.h"

void wuss__furniture_drag_resize(wuss_window_t *window, point_t p)
{
  box_t    content;
  size2d_t min, max;
  int      width, height;
  int      dx, dy;

  wuss__content_box(window, &content);
  wuss__min_content(window, &min);
  wuss__max_content_anywhere_on_screen(window, &max);

  /* Subtract the offset recorded at drag start so the point originally
   * grabbed on the resize icon stays under the pointer, rather than the
   * window's edge snapping to meet the pointer on the first move. */
  width  = p.x - window->wuss->furniture.drag_offset.x - content.x0;
  height = p.y - window->wuss->furniture.drag_offset.y - content.y0;
  width  = CLAMP(width,  min.w, MAX(window->doc.w, min.w));
  height = CLAMP(height, min.h, MAX(window->doc.h, min.h));
  width  = MIN(width,  max.w);
  height = MIN(height, max.h);

  /* A window hanging off the left or top edge comes back on-screen once the
   * drag changes its size. Its bottom-right corner stays under the pointer,
   * so the size shrinks by however far the window moves. */
  dx = MAX(0, -window->visible.x0);
  dy = MAX(0, -window->visible.y0);
  if ((dx != 0 || dy != 0) &&
      (width != content.x1 - content.x0 || height != content.y1 - content.y0))
  {
    wuss_window_move(window, POINT(content.x0 + dx, content.y0 + dy));
    width  = MAX(width  - dx, min.w);
    height = MAX(height - dy, min.h);
    wuss_window_resize(window, SIZE2D(width, height));
    wuss__furniture_resize_bounds(window, &window->wuss->pointer_bounds);
    return;
  }

  wuss_window_resize(window, SIZE2D(width, height));
}

void wuss__furniture_resize_bounds(const wuss_window_t *window, box_t *out)
{
  box_t    content, screen;
  size2d_t min, max;
  point_t  origin;

  wuss__content_box(window, &content);
  wuss__min_content(window, &min);
  wuss__max_content_anywhere_on_screen(window, &max);

  /* the pointer positions wuss__furniture_drag_resize maps onto the sizes it
   * allows, kept on the screen */
  origin.x = content.x0 + window->wuss->furniture.drag_offset.x;
  origin.y = content.y0 + window->wuss->furniture.drag_offset.y;
  out->x0  = origin.x + min.w;
  out->y0  = origin.y + min.h;
  out->x1  = origin.x + MIN(MAX(window->doc.w, min.w), max.w) + 1;
  out->y1  = origin.y + MIN(MAX(window->doc.h, min.h), max.h) + 1;

  screen = (box_t) BOX_POS_SIZE(0, 0, window->wuss->scr->size.w,
                                window->wuss->scr->size.h);
  (void) box_intersection(out, &screen, out);
}

/* How far to push one axis back: none unless the pointer is pressed against
 * the far screen edge, and no further than the size can still grow ("room")
 * or the window can move before its near edge leaves the screen ("space"). */
static int push_by(int at_edge, int room, int space)
{
  if (!at_edge)
    return 0;

  return MAX(0, MIN(WUSS_RESIZE_PUSH_PX, MIN(room, space)));
}

void wuss__furniture_resize_push(wuss_t *wuss)
{
  wuss_window_t *window;
  box_t          content;
  size2d_t       min, max, scr;
  int            dx, dy;

  window = wuss->furniture.dragging;
  if (window == NULL || wuss->furniture.drag_kind != wuss_FURNITURE_DRAG_RESIZE)
    return;

  wuss__content_box(window, &content);
  wuss__min_content(window, &min);
  wuss__max_content_anywhere_on_screen(window, &max);
  scr = wuss->scr->size;

  dx = push_by(wuss->pointer.x >= scr.w - 1,
               MIN(MAX(window->doc.w, min.w), max.w) - (content.x1 - content.x0),
               window->visible.x0);
  dy = push_by(wuss->pointer.y >= scr.h - 1,
               MIN(MAX(window->doc.h, min.h), max.h) - (content.y1 - content.y0),
               window->visible.y0);
  if (dx == 0 && dy == 0)
    return;

  /* slide away from the edge, then let the held pointer take the freed room */
  wuss_window_move(window, POINT(content.x0 - dx, content.y0 - dy));
  wuss__furniture_drag_resize(window, wuss->pointer);
  wuss__furniture_resize_bounds(window, &wuss->pointer_bounds);
}
