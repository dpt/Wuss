/* wuss/window/create.c -- wuss - minimal window manager */

#include <assert.h>
#include <stdlib.h>

#ifdef FORTIFY
#include "fortify/fortify.h"
#endif

#include "../impl.h"

/* The backdrop window, if one exists. It always sits at the back of the back
 * stack, but scanning the (short) stack does not depend on that. */
static int backdrop_exists(wuss_t *wuss)
{
  list_t        *l;
  wuss_window_t *window;

  for (l = wuss->z_order[wuss_STACK_BACK].next; l != NULL; l = l->next)
  {
    window = wuss__window_from_link(l);
    if (window->flags & wuss_WINDOW_BACKDROP)
      return 1;
  }

  return 0;
}

result_t wuss_window_create(wuss_task_t        *task,
                            const box_t        *content,
                            const char         *title,
                            wuss_window_flags_t flags,
                            wuss_backdrop_t     bg,
                            size2d_t            doc,
                            size2d_t            min_doc,
                            wuss_window_t     **out)
{
  wuss_t        *wuss;
  box_t          screen;
  wuss_window_t *win;
  int            width, height, outline_px, titlebar_height;
  point_t        carve;

  assert(task    != NULL);
  assert(content != NULL);
  assert(out     != NULL);

  wuss = task->wuss;

  if ((flags & wuss_WINDOW_STACK_TOP) && (flags & wuss_WINDOW_STACK_BACK))
    return result_BAD_ARG;

  /* the backdrop window is the whole screen, behind everything */
  if (flags & wuss_WINDOW_BACKDROP)
  {
    if (backdrop_exists(wuss))
      return result_WUSS_BACKDROP_EXISTS;

    flags &= (wuss_window_flags_t) ~wuss_WINDOW_STACK_TOP;
    flags |= wuss_WINDOW_STACK_BACK | wuss_WINDOW_PINNED |
             wuss_WINDOW_NO_TITLEBAR | wuss_WINDOW_NO_OUTLINE;

    screen.x0 = 0;
    screen.y0 = 0;
    screen.x1 = wuss->scr->size.w;
    screen.y1 = wuss->scr->size.h;
    content   = &screen;
    doc.w     = screen.x1;
    doc.h     = screen.y1;
    min_doc   = doc;
  }

  width  = content->x1 - content->x0;
  height = content->y1 - content->y0;
  if (!wuss__size_ok(width, height))
    return result_WUSS_TOO_SMALL;

  win = wuss__malloc(wuss, sizeof(*win));
  if (win == NULL)
    return result_OOM;

  outline_px      = wuss__outline_px_for(flags);
  titlebar_height = wuss__titlebar_height_for(wuss, flags);
  wuss__furniture_carve_for(flags, wuss__button_size_for(wuss, flags), &carve);

  win->wuss       = wuss;
  win->visible.x0 = content->x0 - outline_px;
  win->visible.y0 = content->y0 - outline_px - titlebar_height;
  win->visible.x1 = content->x1 + outline_px + carve.x;
  win->visible.y1 = content->y1 + outline_px + carve.y;
  win->panes.x0   = 0; /* read by the on-screen clamp below */
  win->panes.y0   = 0;
  win->panes.x1   = 0;
  win->panes.y1   = 0;

  if (flags & wuss_WINDOW_STACK_TOP)
    win->stack = wuss_STACK_TOP;
  else if (flags & wuss_WINDOW_STACK_BACK)
    win->stack = wuss_STACK_BACK;
  else
    win->stack = wuss_STACK_MIDDLE;

  /* the stack bits are creation-only; win->stack is the truth from here */
  win->flags      = flags & (wuss_window_flags_t) ~(wuss_WINDOW_STACK_TOP |
                                                    wuss_WINDOW_STACK_BACK);

  win->pointer_shape = wuss_POINTER_SHAPE_ARROW;

  /* nudge back on-screen so the titlebar/close icon stay reachable; a
   * window bigger than the screen keeps its top-left (titlebar) edge
   * on-screen rather than being centred or left alone. Needs win->flags
   * set (the helper reads the carve off it). */
  wuss__nudge_visible_onscreen(win);

  /* clamp so the window can never be born larger than the screen; done
   * after the on-screen nudge above so it measures from the final
   * top-left. only the bottom-right corner moves. */
  {
    size2d_t max;

    wuss__max_content_on_screen(win, &max);
    if (win->visible.x1 - win->visible.x0 - 2 * outline_px - carve.x > max.w)
      win->visible.x1 = win->visible.x0 + 2 * outline_px + carve.x + max.w;
    if (win->visible.y1 - win->visible.y0 - 2 * outline_px
        - titlebar_height - carve.y > max.h)
      win->visible.y1 = win->visible.y0 + 2 * outline_px + titlebar_height
                      + carve.y + max.h;
  }

  win->scroll.x   = 0;
  win->scroll.y   = 0;
  win->doc        = doc;
  win->min_doc    = min_doc;
  win->overlay    = SIZE2D(0, 0);
  win->state      = wuss_WINDOW_STATE_NONE;
  win->focus_lender = NULL;
  win->toolbar.parent = NULL;
  win->toolbar.first  = NULL;
  win->toolbar.next   = NULL;
#ifdef WUSS_FURNITURE
  win->furniture_layout.flags = 0; /* built lazily on first paint */
#endif
#ifdef WUSS_ICONS
  win->icons      = NULL;
  win->nicons     = 0;
  win->cap_icons  = 0;
  win->rules      = NULL;
  win->nrules     = 0;
#endif

  win->task = task;

  win->bg_raw        = bg.fill;
  bg.fill.colour     = wuss__resolve_colour(wuss, bg.fill.colour);
  bg.fill.pattern_bg = wuss__resolve_colour(wuss, bg.fill.pattern_bg);

  if (wuss__validate_fill(wuss, &bg.fill) != result_OK)
  {
    wuss__free(wuss, win);
    return result_WUSS_BAD_COLOUR;
  }
  win->bg = bg;

#ifdef WUSS_FURNITURE
  if (title != NULL)
    wuss__writable_copy(win->title, WUSS_TITLE_MAX + 1, title);
  else
    win->title[0] = '\0';
#else
  NOT_USED(title);
#endif

  if (flags & wuss_WINDOW_BACKDROP)
  {
    win->visible = screen; /* not nudged clear of the icon bar */
    list_add_to_tail(&wuss->z_order[win->stack], &win->link);
  }
  else
  {
    list_add_to_head(&wuss->z_order[win->stack], &win->link);
  }
  list_add_to_tail(&task->windows, &win->task_link);

  if (!(flags & wuss_WINDOW_HIDDEN))
    wuss_invalidate(wuss, &win->visible);

  /* ponytail: the zoom ends on the box at creation, so a window that is
   * placed or resized just after it lands a little off; a hidden one never
   * takes it. Track the window live if that shows. */
  if (!(flags & (wuss_WINDOW_HIDDEN | wuss_WINDOW_PINNED)))
    wuss__zoombox_take(wuss, &win->visible);

  *out = win;

  return result_OK;
}
