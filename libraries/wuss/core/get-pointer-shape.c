/* wuss/get-pointer-shape.c -- wuss - pointer shape for the host to draw */

#include <assert.h>
#include <limits.h>

#include "impl.h"

#ifdef WUSS_ICONS
/* Whether "image" is the icon pool entry "name". Icons keep only the
 * resolved bitmap, not the name it came from. */
static int is_pool_bitmap(const wuss_t   *wuss,
                          const bitmap_t *image,
                          const char     *name)
{
  return image == wuss_iconpool_bitmap(wuss, wuss_iconpool_lookup(wuss,
                                       name));
}
#endif

/* Whether wuss_drag_start_grab would have anywhere to scroll "window". */
static int can_scroll(const wuss_window_t *window)
{
  point_t max;

  max = wuss__scroll_clamp(window, POINT(INT_MAX, INT_MAX));

  return ((window->flags & wuss_WINDOW_HSCROLL) && max.x > 0) ||
         ((window->flags & wuss_WINDOW_VSCROLL) && max.y > 0);
}

/* The shape for the content of "window", away from its icons. */
static wuss_pointer_shape_t content_shape(const wuss_window_t *window)
{
  if (window->pointer_shape != wuss_POINTER_SHAPE_ARROW)
    return window->pointer_shape;

  if (window->flags & wuss_WINDOW_TEXT)
    return wuss_POINTER_SHAPE_CARET;

  if ((window->flags & wuss_WINDOW_GRAB_SCROLL) && can_scroll(window))
    return wuss_POINTER_SHAPE_GRAB;

  return wuss_POINTER_SHAPE_ARROW;
}

wuss_pointer_shape_t wuss_get_pointer_shape(const wuss_t *wuss)
{
#ifdef WUSS_ICONS
  const wuss_icon_t *icon;
  const bitmap_t    *image;
#endif
  const wuss_window_t *window;
  box_t                content;

  assert(wuss != NULL);

  /* only the drop shapes: another is left over from before the drag */
  if (wuss->drag.window != NULL)
    return wuss->drag.window->pointer_shape == wuss_POINTER_SHAPE_COPY ||
           wuss->drag.window->pointer_shape == wuss_POINTER_SHAPE_NO_ENTRY
           ? wuss->drag.window->pointer_shape : wuss_POINTER_SHAPE_GRAB;

#ifdef WUSS_FURNITURE
  /* a held scroll arrow has no drag kind: it drags nothing */
  if (wuss->furniture.dragging != NULL &&
      wuss->furniture.drag_kind != wuss_FURNITURE_DRAG_NONE)
    return wuss->furniture.drag_kind == wuss_FURNITURE_DRAG_RESIZE
           ? wuss_POINTER_SHAPE_RESIZE : wuss_POINTER_SHAPE_GRAB;
#endif

#ifdef WUSS_ICONS
  if (wuss->pressed.icon != NULL &&
      wuss->pressed.icon->spec.type == wuss_ICON_TYPE_SLIDER)
    return wuss_POINTER_SHAPE_GRAB;
#endif

  /* a drag of the content holds on wherever the pointer strays */
  if (wuss->capture != NULL &&
      wuss->capture->pointer_shape == wuss_POINTER_SHAPE_GRAB)
    return wuss_POINTER_SHAPE_GRAB;

#ifdef WUSS_ICONS
  icon = wuss->hover.icon;
  if (icon == NULL)
#endif
  {
    window = wuss->pointer_window;
    if (window == NULL)
      return wuss_POINTER_SHAPE_ARROW;

    wuss__content_box(window, &content);
    if (box_contains_point(&content, wuss->pointer.x, wuss->pointer.y))
      return content_shape(window);

#ifdef WUSS_FURNITURE
    if (wuss->furniture_ops->hit_test(window, wuss->pointer) ==
        wuss_FURNITURE_RESIZE)
      return wuss_POINTER_SHAPE_RESIZE;
#endif

    return wuss_POINTER_SHAPE_ARROW;
  }

#ifdef WUSS_ICONS
  if (icon->spec.type == wuss_ICON_TYPE_WRITABLE)
    return wuss_POINTER_SHAPE_CARET;

  if (icon->spec.type == wuss_ICON_TYPE_DRAGGABLE)
    return wuss_POINTER_SHAPE_GRAB;

  if (icon->spec.type != wuss_ICON_TYPE_BITMAP)
    return wuss_POINTER_SHAPE_ARROW;

  image = icon->spec.u.bitmap.image;
  if (image != NULL &&
      (is_pool_bitmap(wuss, image, "gright") ||
       is_pool_bitmap(wuss, image, "grightc")))
    return wuss_POINTER_SHAPE_MENU;
#endif

  return wuss_POINTER_SHAPE_ARROW;
}
