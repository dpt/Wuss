/* wuss/get-pointer-shape.c -- wuss - pointer shape for the host to draw */

#include <assert.h>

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

wuss_pointer_shape_t wuss_get_pointer_shape(const wuss_t *wuss)
{
#ifdef WUSS_ICONS
  const wuss_icon_t *icon;
  const bitmap_t    *image;
#endif
  const wuss_window_t *window;
  box_t                content;

  assert(wuss != NULL);

  if (wuss->drag.window != NULL)
    return wuss->drag.grab ? wuss_POINTER_SHAPE_GRAB
                           : wuss_POINTER_SHAPE_ARROW;

#ifdef WUSS_ICONS
  icon = wuss->hover.icon;
  if (icon == NULL)
#endif
  {
    window = wuss->pointer_window;
    if (window == NULL || (window->flags & wuss_WINDOW_TEXT) == 0)
      return wuss_POINTER_SHAPE_ARROW;

    wuss__content_box(window, &content);
    return box_contains_point(&content, wuss->pointer.x, wuss->pointer.y)
           ? wuss_POINTER_SHAPE_CARET : wuss_POINTER_SHAPE_ARROW;
  }

#ifdef WUSS_ICONS
  if (icon->spec.type == wuss_ICON_TYPE_WRITABLE)
    return wuss_POINTER_SHAPE_CARET;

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
