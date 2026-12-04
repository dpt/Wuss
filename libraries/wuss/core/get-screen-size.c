/* wuss/get-screen-size.c -- wuss - minimal window manager */

#include <assert.h>

#include "impl.h"

void wuss_get_screen_size(const wuss_t *wuss, size2d_t *size)
{
  assert(wuss != NULL);
  assert(size != NULL);

  *size = wuss->scr->size;
}
