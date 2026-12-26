/* wuss/window/set-pointer.c -- wuss - set the content's pointer shape */

#include <assert.h>

#include "../impl.h"

void wuss_window_set_pointer(wuss_window_t       *window,
                             wuss_pointer_shape_t shape)
{
  assert(window != NULL);

  window->pointer_shape = shape;
}
