/* wuss/window/set-grab.c -- wuss - set or clear wuss_WINDOW_GRAB */

#include <assert.h>

#include "../impl.h"

void wuss_window_set_grab(wuss_window_t *window, int grab)
{
  assert(window != NULL);

  if (grab)
    window->flags |= wuss_WINDOW_GRAB;
  else
    window->flags &= ~wuss_WINDOW_GRAB;
}
