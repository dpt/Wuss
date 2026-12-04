/* wuss/core/geometry.h -- wuss - window geometry and furniture metrics */

#ifndef WUSS_CORE_GEOMETRY_H
#define WUSS_CORE_GEOMETRY_H

#include "types.h"
#include "../font/font.h"

/* height of the icon bar strip for the current system font */
static inline int wuss__iconbar_height(const wuss_t *wuss)
{
  return WUSS_ICONBAR_ABOVE + WUSS_ICONBAR_ICON + WUSS_ICONBAR_TEXT_PAD +
         wuss__system_font_height(wuss) + WUSS_ICONBAR_BELOW;
}


/* clamp "desired" to the window's scrollable range; step the current offset
 * by "delta" and apply it. Core (furniture-independent) -- used by the wheel
 * and, when built, the scrollbar furniture. */
point_t wuss__scroll_clamp(const wuss_window_t *window, point_t desired);
void    wuss__scroll_step(wuss_window_t *window, point_t delta);

/* A toolbar or pane whose document overruns its content box scrolls, as the
 * icon bar does, while the pointer rests within WUSS_TOOLBAR_SCROLL_ZONE
 * pixels of either end of an overrun axis that has no scrollbar: each idle
 * moves it WUSS_TOOLBAR_SCROLL_STEP pixels. Called from wuss_idle. */
#define WUSS_TOOLBAR_SCROLL_ZONE 16
#define WUSS_TOOLBAR_SCROLL_STEP 6
void    wuss__toolbar_scroll_tick(wuss_t *wuss);

/* "desired" clamped as wuss__scroll_clamp does, and further so that a
 * toolbar's shown icons, not its whole document, bound an axis without a
 * scrollbar: once they fit the content box, no blank space stays scrolled
 * into view. Defined in scroll.c. */
point_t wuss__toolbar_scroll_clamp(const wuss_window_t *window,
                                   point_t              desired);

#ifdef WUSS_FURNITURE
void            wuss__titlebar_box(const wuss_window_t *window, box_t *out);
void            wuss__title_hit_box(const wuss_window_t *window, box_t *out);
/* the part of the titlebar the title text may use, between its icons */
void            wuss__title_slot_box(const wuss_window_t *window,
                                     box_t               *out);
void            wuss__close_box(const wuss_window_t *window, box_t *out);
void            wuss__close_hit_box(const wuss_window_t *window, box_t *out);
void            wuss__inner_box(const wuss_window_t *window, box_t *out);

/* rule between a pane and the content it borders, drawn by the parent */
#define WUSS__PANE_DIVIDER_PX WUSS_DIVIDER_PX
#else
/* No furniture: the inner area is the whole visible footprint. */
static inline void wuss__inner_box(const wuss_window_t *window, box_t *out)
{
  *out = window->visible;
}

/* nothing draws a divider without furniture, so leave no room for one */
#define WUSS__PANE_DIVIDER_PX 0
#endif

/* The content area: the inner box (the footprint less its furniture) less
 * whatever room the window's panes take. */
static inline void wuss__content_box(const wuss_window_t *window, box_t *out)
{
  wuss__inner_box(window, out);
  out->x0 += window->panes.x0;
  out->y0 += window->panes.y0;
  out->x1 -= window->panes.x1;
  out->y1 -= window->panes.y1;
}

/* Non-zero if "window" is attached inside its parent as a pane. */
static inline int wuss__window_is_pane(const wuss_window_t *window)
{
  return (window->state & wuss_WINDOW_STATE_PANE) != 0;
}

/* The thickness "pane" has now across "edge": its width on a side edge, its
 * height on the top or bottom. */
static inline int wuss__pane_thickness(const wuss_window_t *pane,
                                       wuss_edge_t          edge)
{
  if (edge == wuss_EDGE_LEFT || edge == wuss_EDGE_RIGHT)
    return pane->visible.x1 - pane->visible.x0;

  return pane->visible.y1 - pane->visible.y0;
}

/* The first window from "tb" on along a parent's toolbar list that is a
 * pane (panes != 0) or an outside toolbar (panes == 0), or NULL. Walk one
 * kind with:
 *   for (tb = wuss__next_member(parent->toolbar.first, panes); tb != NULL;
 *        tb = wuss__next_member(tb->toolbar.next, panes)) */
static inline wuss_window_t *wuss__next_member(wuss_window_t *tb, int panes)
{
  while (tb != NULL && !wuss__window_is_pane(tb) != !panes)
    tb = tb->toolbar.next;

  return tb;
}

/* How much of a window's width/height its panes take, dividers included. */
static inline void wuss__pane_carve(const wuss_window_t *window,
                                    point_t             *carve)
{
  carve->x = window->panes.x0 + window->panes.x1;
  carve->y = window->panes.y0 + window->panes.y1;
}

/* The divider strip along the content-facing side of a pane at "pane" on
 * "edge". */
static inline void wuss__pane_divider_box(const box_t *pane,
                                          wuss_edge_t  edge,
                                          box_t       *out)
{
  *out = *pane;
  switch (edge)
  {
  case wuss_EDGE_LEFT:
    out->x0 = pane->x1;
    out->x1 = pane->x1 + WUSS__PANE_DIVIDER_PX;
    break;
  case wuss_EDGE_RIGHT:
    out->x1 = pane->x0;
    out->x0 = pane->x0 - WUSS__PANE_DIVIDER_PX;
    break;
  case wuss_EDGE_TOP:
    out->y0 = pane->y1;
    out->y1 = pane->y1 + WUSS__PANE_DIVIDER_PX;
    break;
  case wuss_EDGE_BOTTOM:
    out->y1 = pane->y0;
    out->y0 = pane->y0 - WUSS__PANE_DIVIDER_PX;
    break;
  }
}

/* Map screen point "p" to "window"'s virtual document space: the one place
 * the content origin and scroll offset are applied, so hit-testing,
 * delivery and hover cannot drift apart. */
static inline point_t wuss__screen_to_doc(const wuss_window_t *window,
                                          point_t              p)
{
  box_t content;

  wuss__content_box(window, &content);
  return POINT(p.x - content.x0 + window->scroll.x,
               p.y - content.y0 + window->scroll.y);
}

static inline int wuss__size_ok(int width, int height)
{
  return width > 0 && height > 0;
}

#ifdef WUSS_FURNITURE
static inline int wuss__titlebar_height_for(const wuss_t       *wuss,
                                            wuss_window_flags_t flags)
{
  return (flags & wuss_WINDOW_NO_TITLEBAR) ? 0 : wuss->titlebar_height;
}

static inline int wuss__titlebar_height(const wuss_window_t *window)
{
  return wuss__titlebar_height_for(window->wuss, window->flags);
}

static inline int wuss__window_toggled(const wuss_window_t *window)
{
  return (window->state & wuss_WINDOW_STATE_TOGGLED) != 0;
}

static inline void wuss__window_set_toggled(wuss_window_t *window,
                                            int            toggled)
{
  if (toggled)
    window->state |= wuss_WINDOW_STATE_TOGGLED;
  else
    window->state &= (wuss_window_state_t) ~wuss_WINDOW_STATE_TOGGLED;
}

static inline int wuss__outline_px_for(wuss_window_flags_t flags)
{
  return (flags & wuss_WINDOW_NO_OUTLINE) ? 0 : 1;
}

static inline int wuss__outline_px(const wuss_window_t *window)
{
  return wuss__outline_px_for(window->flags);
}

/* Space between a titlebar icon and the titlebar's end. Sprites butt the
 * ends: their outline overlies the window's. */
static inline int wuss__button_inset(const wuss_t *wuss)
{
  return (wuss->toolsprites != NULL) ? 0 : WUSS_BUTTON_INSET;
}

/* Space between two titlebar icons. Neighbouring sprites share one outline
 * column. */
static inline int wuss__button_gap(const wuss_t *wuss)
{
  return (wuss->toolsprites != NULL) ? WUSS_DIVIDER_PX : WUSS_BUTTON_INSET;
}

/* Non-zero if the vertical scrollbar stops short of the bottom-right corner:
 * a resize icon owns it, or sprites fill it with a blank where the two
 * scrollbars meet. */
static inline int wuss__vscroll_short(const wuss_t       *wuss,
                                      wuss_window_flags_t flags)
{
  return (flags & wuss_WINDOW_RESIZE) ||
         (wuss->toolsprites != NULL && (flags & wuss_WINDOW_HSCROLL));
}

/* ponytail: falls back to wuss's own titlebar height when the window has
 * none, so titleless windows that still opt into scrollbars/resize match
 * their titled siblings instead of a hardcoded size; the hardcoded default
 * is only a last-resort floor if even that isn't positive */
static inline int wuss__button_size_for(const wuss_t       *wuss,
                                        wuss_window_flags_t flags)
{
  int size;

  /* a sprite spans the titlebar less its divider, and its own outline
   * overlies the window's */
  if (wuss->toolsprites != NULL)
    return wuss->titlebar_height - WUSS_DIVIDER_PX;

  size = wuss__titlebar_height_for(wuss, flags) - 2 * WUSS_BUTTON_INSET;
  if (size > 0)
    return size;

  size = wuss->titlebar_height - 2 * WUSS_BUTTON_INSET;

  return (size > 0) ? size : WUSS_DEFAULT_TITLEBAR_HEIGHT - 2 * WUSS_BUTTON_INSET;
}

static inline int wuss__button_size(const wuss_window_t *window)
{
  return wuss__button_size_for(window->wuss, window->flags);
}

/* how much of a content box's width/height is furniture (scrollbars, the
 * resize icon's corner), reserved outside the content area rather than
 * carved out of it -- shared by wuss__content_box (subtracts it back off
 * visible) and window creation/resize (add it to visible up front) so the
 * two stay consistent with each other */
static inline void wuss__furniture_carve_for(wuss_window_flags_t flags,
                                             int                 button_size,
                                             point_t            *carve)
{
  carve->x = (flags & wuss_WINDOW_VSCROLL) ? button_size : 0;
  carve->y = (flags & wuss_WINDOW_HSCROLL) ? button_size : 0;

  /* resize icon with no scrollbars: it sits at the foot of a right-hand
   * column alone, with no strip along the bottom */
  if ((flags & wuss_WINDOW_RESIZE) &&
      !(flags & wuss_WINDOW_VSCROLL) &&
      !(flags & wuss_WINDOW_HSCROLL))
    carve->x = button_size;

  /* where furniture abuts the content area, a rule divides the two */
  if (carve->x > 0)
    carve->x += WUSS_DIVIDER_PX;
  if (carve->y > 0)
    carve->y += WUSS_DIVIDER_PX;
}
#else /* !WUSS_FURNITURE */
/* No furniture: every geometry helper collapses to "no chrome", so the core
 * window create/move/resize maths still compiles and yields visible ==
 * content. */
static inline int wuss__titlebar_height_for(const wuss_t       *wuss,
                                            wuss_window_flags_t flags)
{
  NOT_USED(wuss);
  NOT_USED(flags);
  return 0;
}

static inline int wuss__titlebar_height(const wuss_window_t *window)
{
  NOT_USED(window);
  return 0;
}

static inline int wuss__outline_px_for(wuss_window_flags_t flags)
{
  NOT_USED(flags);
  return 0;
}

static inline int wuss__outline_px(const wuss_window_t *window)
{
  NOT_USED(window);
  return 0;
}

static inline int wuss__button_size_for(const wuss_t       *wuss,
                                        wuss_window_flags_t flags)
{
  NOT_USED(wuss);
  NOT_USED(flags);
  return 0;
}

static inline int wuss__button_size(const wuss_window_t *window)
{
  NOT_USED(window);
  return 0;
}

static inline int wuss__button_inset(const wuss_t *wuss)
{
  NOT_USED(wuss);
  return 0;
}

static inline int wuss__button_gap(const wuss_t *wuss)
{
  NOT_USED(wuss);
  return 0;
}

static inline int wuss__vscroll_short(const wuss_t       *wuss,
                                      wuss_window_flags_t flags)
{
  NOT_USED(wuss);
  NOT_USED(flags);
  return 0;
}

static inline void wuss__furniture_carve_for(wuss_window_flags_t flags,
                                             int                 button_size,
                                             point_t            *carve)
{
  NOT_USED(flags);
  NOT_USED(button_size);
  carve->x = 0;
  carve->y = 0;
}
#endif /* WUSS_FURNITURE */

/* How much of a window's width/height lies between its outline and its
 * content beyond the titlebar: the furniture carve plus the panes'. For
 * turning a content size into a footprint and back. */
static inline void wuss__chrome_carve(const wuss_window_t *window,
                                      point_t             *carve)
{
  point_t panes;

  wuss__furniture_carve_for(window->flags, wuss__button_size(window), carve);
  wuss__pane_carve(window, &panes);
  carve->x += panes.x;
  carve->y += panes.y;
}

/* The smallest content size at which a window's furniture still fits: its
 * titlebar icons side by side, both arrows of each scrollbar and a
 * WUSS_MIN_WELL well between them. 0 where the window has no such
 * furniture. */
static inline void wuss__furniture_min_content(const wuss_window_t *window,
                                               size2d_t            *need)
{
  wuss_window_flags_t flags;
  int                 size;
  point_t             carve;
  int                 icons;
  point_t             panes;
  int                 strip;
  int                 corner;

  flags = window->flags;
  size  = wuss__button_size(window);
  wuss__furniture_carve_for(flags, size, &carve);

  need->w = 0;
  need->h = 0;

  /* the titlebar spans the content plus carve.x and lays its icons out
   * WUSS_BUTTON_INSET apart, with an inset at each end */
  if (wuss__titlebar_height(window) > 0)
  {
    icons = ((flags & wuss_WINDOW_BACK)        != 0) +
            ((flags & wuss_WINDOW_CLOSE)       != 0) +
            ((flags & wuss_WINDOW_TOGGLE_SIZE) != 0);
    if (icons > 0)
      need->w = wuss__button_inset(window->wuss)
              + icons * (size + wuss__button_gap(window->wuss))
              - carve.x;
  }

  /* a scrollbar holds an arrow at each end, each behind a divider, with a
   * well of at least WUSS_MIN_WELL between them. Its strip spans the content
   * plus the carve and the panes, less the corner when something owns it
   * (must match scroll_strip). */
  wuss__pane_carve(window, &panes);
  strip = 2 * (size + WUSS_DIVIDER_PX) + WUSS_MIN_WELL;
  if (flags & wuss_WINDOW_VSCROLL)
  {
    corner  = wuss__vscroll_short(window->wuss, flags) ? size + WUSS_DIVIDER_PX : 0;
    need->h = MAX(need->h, strip - carve.y - panes.y + corner);
  }
  if (flags & wuss_WINDOW_HSCROLL)
  {
    corner  = (flags & (wuss_WINDOW_RESIZE | wuss_WINDOW_VSCROLL)) ? size + WUSS_DIVIDER_PX : 0;
    need->w = MAX(need->w, strip - carve.x - panes.x + corner);
  }
}

/* The floor a resize-drag or toggle-size will shrink a window's content to:
 * the client's min_doc where it set one, but never below what the window's
 * furniture needs (wuss__furniture_min_content) nor WUSS_MIN_CONTENT (a
 * window must stay big enough to grab). Nor above the window's own doc
 * extent (a window can't be forced larger than the document it shows)
 * unless the furniture needs more than that. */
static inline void wuss__min_content(const wuss_window_t *window,
                                     size2d_t            *min)
{
  size2d_t need;

  wuss__furniture_min_content(window, &need);
  need.w = MAX(need.w, WUSS_MIN_CONTENT);
  need.h = MAX(need.h, WUSS_MIN_CONTENT);

  min->w = CLAMP(window->min_doc.w, need.w, MAX(window->doc.w, need.w));
  min->h = CLAMP(window->min_doc.h, need.h, MAX(window->doc.h, need.h));
}

/* Largest content width/height whose visible box (content + outline +
 * titlebar + scrollbar/resize carve) still fits the screen from the
 * window's current top-left. Never returns below WUSS_MIN_CONTENT: a
 * window jammed hard against the far edge stays grabbable even though it
 * then overhangs. Shared by wuss_window_create and wuss_window_resize so
 * no path can produce a window larger than the screen. */
static inline void wuss__max_content_on_screen(const wuss_window_t *window,
                                               size2d_t            *max)
{
  int     outline_px, titlebar_height;
  point_t carve;

  outline_px      = wuss__outline_px(window);
  titlebar_height = wuss__titlebar_height(window);
  wuss__chrome_carve(window, &carve);

  max->w = window->wuss->scr->size.w - window->visible.x0
         - 2 * outline_px - carve.x;
  max->h = window->wuss->scr->size.h - window->visible.y0
         - 2 * outline_px - titlebar_height - carve.y;

  max->w = MAX(max->w, WUSS_MIN_CONTENT);
  max->h = MAX(max->h, WUSS_MIN_CONTENT);
}

/* Largest content width/height whose visible box fits the screen when the
 * window may be repositioned -- i.e. the whole screen less chrome, with no
 * allowance for the window's current top-left. Toggle-size uses this and
 * then nudges the top-left toward the origin by the minimum needed to fit.
 * Floored at WUSS_MIN_CONTENT like wuss__max_content_on_screen.
 * ponytail: a named helper (~6 lines) to stay parallel with its sibling
 * above rather than open-coded into toggle-action.c. */
static inline void wuss__max_content_anywhere_on_screen(const wuss_window_t *window,
                                                        size2d_t            *max)
{
  int     outline_px, titlebar_height;
  point_t carve;

  outline_px      = wuss__outline_px(window);
  titlebar_height = wuss__titlebar_height(window);
  wuss__chrome_carve(window, &carve);

  max->w = window->wuss->scr->size.w - 2 * outline_px - carve.x;
  max->h = window->wuss->scr->size.h
         - 2 * outline_px - titlebar_height - carve.y;

  max->w = MAX(max->w, WUSS_MIN_CONTENT);
  max->h = MAX(max->h, WUSS_MIN_CONTENT);
}

/* Nudge window->visible back onto the screen by the minimum needed to bring
 * its top-left (titlebar/close-icon) edge into view: shift right/down if it
 * is off the top or left, shift left/up if it hangs off the right or bottom,
 * but never so far that the top-left goes off the opposite edge -- a window
 * bigger than the screen keeps its top-left on and overhangs bottom-right.
 * Only the position moves, not the size. Shared by wuss_window_create and the
 * menu code's borrowed-window opener so no menu can place a window off-screen.
 */
static inline void wuss__nudge_visible_onscreen(wuss_window_t *window)
{
  int scr_width, scr_height, dx, dy;

  scr_width  = window->wuss->scr->size.w;
  scr_height = window->wuss->scr->size.h;

  dx = 0;
  if (window->visible.x0 < 0)
    dx = -window->visible.x0;
  else if (window->visible.x1 > scr_width)
    dx = scr_width - window->visible.x1;
  if (window->visible.x0 + dx < 0)
    dx = -window->visible.x0;

  dy = 0;
  if (window->visible.y0 < 0)
    dy = -window->visible.y0;
  else if (window->visible.y1 > scr_height)
    dy = scr_height - window->visible.y1;
  if (window->visible.y0 + dy < 0)
    dy = -window->visible.y0;

  box_translated(&window->visible, dx, dy, &window->visible);
}

#endif /* WUSS_CORE_GEOMETRY_H */
