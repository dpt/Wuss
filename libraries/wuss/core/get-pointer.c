/* wuss/get-pointer.c -- wuss - minimal window manager */

#include <assert.h>

#include "impl.h"

void wuss_get_pointer(const wuss_t *wuss, point_t *p)
{
  assert(wuss != NULL);
  assert(p != NULL);

  *p = wuss->pointer;
}

wuss_window_t *wuss_get_pointer_window(wuss_t *wuss)
{
  assert(wuss != NULL);

  return wuss__window_at(wuss, wuss->pointer);
}

wuss_iconbar_icon_t *wuss_get_pointer_iconbar_icon(wuss_t *wuss)
{
  wuss_window_t *window;

  window = wuss_get_pointer_window(wuss);

#ifdef WUSS_ICONBAR
  if (window != NULL && window == wuss->iconbar.window)
    return wuss__iconbar_hit_test(wuss, wuss->pointer);
#else
  NOT_USED(window);
#endif

  return NULL;
}
