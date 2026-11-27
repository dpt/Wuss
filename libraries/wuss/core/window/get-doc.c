/* wuss/window/get-doc.c -- wuss - minimal window manager */

#include "../impl.h"

void wuss_window_get_doc(const wuss_window_t *window, size2d_t *doc)
{
  *doc = window->doc;
}
