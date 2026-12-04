/* wuss/get-pointer.c -- wuss - minimal window manager */

#include <assert.h>

#include "impl.h"

void wuss_get_pointer(const wuss_t *wuss, point_t *p)
{
  assert(wuss != NULL);
  assert(p != NULL);

  *p = wuss->pointer;
}
