/* wuss/relayout.c -- wuss - minimal window manager */

#include "impl.h"

result_t wuss__relayout_all(wuss_t *wuss)
{
  result_t       rc;
  wuss_window_t *win;
  wuss_window_t *next;

  rc = result_OK;

  wuss->relayout_depth++;

  for (win = wuss__z_first(wuss); win != NULL; win = next)
  {
    result_t     crc;

    next = wuss__z_below(win); /* the handler may close this window */
    /* the icon bar lays itself out; the backdrop's owner rearranges for the
     * new screen */
    if ((win->flags & wuss_WINDOW_PINNED) &&
        !(win->flags & wuss_WINDOW_BACKDROP))
      continue;

    crc = wuss__deliver_kind(win->task, win, wuss_EVENT_RELAYOUT);
    if (crc != result_OK && rc == result_OK)
      rc = crc;
  }

  wuss->relayout_depth--;

  return rc;
}
