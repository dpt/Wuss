/* wuss/window/z-order.c -- wuss - minimal window manager */

#include "../impl.h"

/* First window at or after stack "from", or NULL if those stacks are empty. */
static wuss_window_t *first_from(wuss_t *wuss, int from)
{
  int s;

  for (s = from; s < WUSS_STACK_COUNT; s++)
    if (wuss->z_order[s].next != NULL)
      return wuss__window_from_link(wuss->z_order[s].next);

  return NULL;
}

wuss_window_t *wuss__z_first(wuss_t *wuss)
{
  return first_from(wuss, 0);
}

int wuss_window_is_front(const wuss_window_t *window)
{
  list_t        *l;
  wuss_window_t *front;

  window = wuss__toolbar_root(window);

  for (l = window->wuss->z_order[window->stack].next; l != NULL; l = l->next)
  {
    front = wuss__window_from_link(l);
    if (!(front->flags & wuss_WINDOW_HIDDEN))
      return wuss__toolbar_root(front) == window;
  }

  return 0;
}

void wuss_window_count(const wuss_t *wuss, int *total, int *visible)
{
  int           s;
  const list_t *l;

  *total   = 0;
  *visible = 0;

  for (s = 0; s < WUSS_STACK_COUNT; s++)
    for (l = wuss->z_order[s].next; l != NULL; l = l->next)
    {
      (*total)++;
      if (!(wuss__window_from_link(l)->flags & wuss_WINDOW_HIDDEN))
        (*visible)++;
    }
}

wuss_window_t *wuss__z_below(const wuss_window_t *window)
{
  if (window->link.next != NULL)
    return wuss__window_from_link(window->link.next);

  return first_from(window->wuss, (int) window->stack + 1);
}
