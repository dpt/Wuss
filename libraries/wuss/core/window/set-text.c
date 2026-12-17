/* wuss/window/set-text.c -- wuss - set or clear wuss_WINDOW_TEXT */

#include <assert.h>

#include "../impl.h"

void wuss_window_set_text(wuss_window_t *window, int text)
{
  assert(window != NULL);

  if (text)
    window->flags |= wuss_WINDOW_TEXT;
  else
    window->flags &= ~wuss_WINDOW_TEXT;
}
