/* wuss/mouse-move.c -- wuss - minimal window manager */

#include <stdlib.h>

#include "impl.h"

#ifdef WUSS_FURNITURE
/* Snap one axis of a visible box starting at "v" of length "len" to whichever
 * screen edge (if "edges") or safe area edge (if "safe") it is within
 * WUSS_SNAP_PX of. */
static int snap_axis(int v,
                     int len,
                     int scr,
                     int inset_lo,
                     int inset_hi,
                     int edges,
                     int safe)
{
  if (edges && abs(v) < WUSS_SNAP_PX)
    return 0;
  if (safe && abs(v - inset_lo) < WUSS_SNAP_PX)
    return inset_lo;
  if (edges && abs(v + len - scr) < WUSS_SNAP_PX)
    return scr - len;
  if (safe && abs(v + len - (scr - inset_hi)) < WUSS_SNAP_PX)
    return scr - inset_hi - len;

  return v;
}

/* Snap a move-drag's content top-left "p" so that the window's visible box
 * sits flush against any screen or safe area edge it comes within
 * WUSS_SNAP_PX of, as far as the config lets each kind snap. */
static point_t snap_to_screen(const wuss_window_t *win, point_t p)
{
  int      edges, safe;
  box_t    content;
  point_t  off;
  size2d_t size, scr;
  point_t  v;

  edges = (win->wuss->input.flags & wuss_INPUT__NO_WINDOW_SNAP) == 0;
  safe  = (win->wuss->input.flags & wuss_INPUT__NO_SAFE_AREA_SNAP) == 0;
  if (!edges && !safe)
    return p;

  wuss__content_box(win, &content);
  off.x  = content.x0 - win->visible.x0;
  off.y  = content.y0 - win->visible.y0;
  size   = box_size(&win->visible);
  scr    = win->wuss->scr->size;

  v.x = snap_axis(p.x - off.x, size.w, scr.w,
                  WUSS_SAFE_INSET, WUSS_SAFE_INSET, edges, safe);
  v.y = snap_axis(p.y - off.y, size.h, scr.h,
                  WUSS_SAFE_INSET, WUSS_SAFE_INSET_BOTTOM(win->wuss), edges,
                  safe);

  return POINT(v.x + off.x, v.y + off.y);
}
#endif

static result_t mouse_move(wuss_t *wuss, point_t p, wuss_window_t **hit)
{
  wuss_window_t *win;
  int            x, y;

  /* Clamp inbound coordinates to the screen so a drag can never carry a
   * window off the desktop edges on a pointer report from outside the frame. */
  x = CLAMP(p.x, 0, wuss->scr->size.w - 1);
  y = CLAMP(p.y, 0, wuss->scr->size.h - 1);

  p.x = x;
  p.y = y;

  wuss->pointer = p;

  /* A captured press owns the pointer until released: no hit test, hover or
   * enter/exit tracking, just the move to the capturing window. */
  if (wuss->capture != NULL)
  {
    if (hit != NULL)
      *hit = wuss->capture;

    return wuss__capture_deliver(wuss, p, wuss_BUTTON_SELECT, wuss_MOUSE_MOVE);
  }

  if (wuss->drag.window != NULL)
  {
    win = wuss__window_at(wuss, p);
    if (hit != NULL)
      *hit = win;

    /* POINTER_ENTER/EXIT for windows the ants cross are deferred and settled
     * by wuss__drag_end, not tracked live -- a drag is not real pointer
     * traffic for the windows it passes over. */
    wuss__drag_move(wuss, p);
    return result_OK;
  }

#ifdef WUSS_FURNITURE
  if (wuss->furniture.dragging != NULL)
  {
    win = wuss->furniture.dragging;
    if (hit != NULL)
      *hit = win;

    switch (wuss->furniture.drag_kind)
    {
    case wuss_FURNITURE_DRAG_RESIZE:
      wuss->furniture_ops->drag_resize(win, POINT(x, y));
      break;

    case wuss_FURNITURE_DRAG_VSCROLL_SAUSAGE:
    case wuss_FURNITURE_DRAG_HSCROLL_SAUSAGE:
      /* an ADJUST drag moves the other axis too, where there's a bar for it */
      if (wuss->furniture.drag_kind == wuss_FURNITURE_DRAG_VSCROLL_SAUSAGE ||
          (wuss->furniture.drag_both && (win->flags & wuss_WINDOW_VSCROLL)))
        wuss->furniture_ops->drag_sausage(win, y - wuss->furniture.drag.y, wuss->furniture.drag_scroll_start.y, 0);
      if (wuss->furniture.drag_kind == wuss_FURNITURE_DRAG_HSCROLL_SAUSAGE ||
          (wuss->furniture.drag_both && (win->flags & wuss_WINDOW_HSCROLL)))
        wuss->furniture_ops->drag_sausage(win, x - wuss->furniture.drag.x, wuss->furniture.drag_scroll_start.x, 1);
      break;

    case wuss_FURNITURE_DRAG_MOVE:
      wuss_window_move(win, snap_to_screen(win, POINT(x - wuss->furniture.drag.x, y - wuss->furniture.drag.y)));
      break;

    case wuss_FURNITURE_DRAG_NONE:
    default:
      /* A pressed scroll arrow or resize icon arms "dragging" purely so
       * MOUSE_UP's generic release path can clear the press highlight; it is
       * not a real drag and must not move the window on every mouse move
       * until the button is released. */
      break;
    }

    return result_OK;
  }
#endif

  win = wuss__window_at(wuss, p);
  if (hit != NULL)
    *hit = win;

  /* Whole-footprint enter/exit tracking, before any furniture/no-handler
   * early return -- a furniture hover still counts as "inside the window". */
  wuss__pointer_set_window(wuss, win);

  if (win == NULL)
  {
#ifdef WUSS_ICONS
    wuss__icon_set_hover(wuss, NULL, NULL);
#endif
    return result_OK;
  }

#ifdef WUSS_FURNITURE
  if (wuss->furniture_ops->hit_test(win, POINT(x, y)) != wuss_FURNITURE_CONTENT)
  {
#ifdef WUSS_ICONS
    wuss__icon_set_hover(wuss, NULL, NULL);
#endif
    return result_OK;
  }
#endif

  if (win->task->handle == NULL)
  {
#ifdef WUSS_ICONS
    wuss__icon_set_hover(wuss, NULL, NULL);
#endif
    return result_OK;
  }

  {
    box_t        content;
    point_t      doc_point;
    wuss_event_t event;

    wuss__content_box(win, &content);
    doc_point = wuss__screen_to_doc(win, POINT(x, y));

#ifdef WUSS_ICONS
    /* a DRAGGABLE starts a core drag once the pointer clears
     * drag_threshold_px from the DOWN that pressed it; a plain click (no
     * movement past the threshold) leaves it as an ordinary icon press,
     * released and delivered as wuss_EVENT_ICON on MOUSE_UP as usual */
    if (wuss->pressed.icon != NULL && wuss->pressed.window == win &&
        wuss->pressed.icon->spec.type == wuss_ICON_TYPE_DRAGGABLE)
    {
      wuss_icon_t *icon;

      icon = wuss->pressed.icon;

      if (wuss_drag_past_threshold(wuss, wuss->pressed.point, POINT(x, y)))
      {
        box_t    box;
        size2d_t size;
        point_t  hotspot;

        box     = icon->spec.bbox;
        size    = box_size(&box);
        hotspot = POINT(wuss->pressed.point.x - (content.x0 - win->scroll.x + box.x0),
                        wuss->pressed.point.y - (content.y0 - win->scroll.y + box.y0));

        wuss__icon_set_state(icon, wuss_ICON_STATE_PRESSED, 0);
        wuss__icon_invalidate(win, icon);
        wuss->pressed.icon   = NULL;
        wuss->pressed.window = NULL;

        /* drag the icon's own image, drawn at its bbox's top-left, so the
         * same hotspot holds; with no image, the ants of its bbox */
        if (icon->spec.u.bitmap.image != NULL)
          (void) wuss_drag_start_bitmap(win, icon->spec.u.bitmap.image,
                                        hotspot);
        else
          (void) wuss_drag_start(win, size, hotspot);
        wuss->drag.button = wuss->pressed.button;
      }

      if (hit != NULL)
        *hit = win;
      return result_OK;
    }

    /* a slider drag keeps tracking the pointer even once it strays outside
     * the icon's own bbox, matching a furniture sausage drag */
    if (wuss->pressed.icon != NULL && wuss->pressed.window == win &&
        wuss->pressed.icon->spec.type == wuss_ICON_TYPE_SLIDER)
    {
      wuss_icon_t *icon;

      icon = wuss->pressed.icon;

      wuss__icon_set_value(win, icon,
                           wuss__slider_value_for_point(win, icon,
                                                        POINT(x, y)));

      event.kind             = wuss_EVENT_ICON;
      event.data.icon.icon   = icon;
      event.data.icon.action = wuss_MOUSE_MOVE;
      event.data.icon.button = wuss_BUTTON_SELECT;
      event.data.icon.value  = icon->value;
      return wuss__deliver(win->task, win, &event);
    }
#endif

#ifdef WUSS_ICONS
    {
      wuss_icon_t *icon;
      int          k;

      icon = wuss__icon_hit_test(win, doc_point);

      wuss__icon_set_hover(wuss, win, icon);

      /* Clear the pressed state of any button the pointer has left. This does
       * not re-press a button on drag-back-in, and does not track which mouse
       * button is held -- wuss keeps no persistent "button down over content"
       * state. */
      for (k = 0; k < win->nicons; k++)
      {
        wuss_icon_t *it = win->icons[k];

        if (wuss__icon_pressed(it) && it != icon)
        {
          wuss__icon_set_state(it, wuss_ICON_STATE_PRESSED, 0);
          if (wuss->pressed.icon == it)
          {
            wuss->pressed.icon   = NULL;
            wuss->pressed.window = NULL;
          }
          wuss__icon_invalidate(win, it);
        }
      }

      /* a slider only wants MOVE while its own drag is tracked above; without
       * this it would also get one on every plain hover, with no button
       * actually held. Other icon types (menu rows, buttons) rely on this
       * hover MOVE to light up/open on mouse-over, so keep it for them. */
      if (icon != NULL &&
          (icon->spec.type != wuss_ICON_TYPE_SLIDER || icon == wuss->pressed.icon))
      {
        event.kind             = wuss_EVENT_ICON;
        event.data.icon.icon   = icon;
        event.data.icon.action = wuss_MOUSE_MOVE;
        event.data.icon.button = wuss_BUTTON_SELECT;
        event.data.icon.value  = icon->value;
        return wuss__deliver(win->task, win, &event);
      }
    }
#endif

    event.kind                 = wuss_EVENT_MOUSE;
    event.data.mouse.action    = wuss_MOUSE_MOVE;
    event.data.mouse.point     = doc_point;
    event.data.mouse.button    = wuss_BUTTON_SELECT;
    event.data.mouse.modifiers = wuss->modifiers;
    return wuss__deliver(win->task, win, &event);
  }

  return result_OK;
}

result_t wuss_mouse_move(wuss_t *wuss, point_t p, wuss_window_t **hit)
{
  result_t rc;

  wuss__message_enter(wuss);
  rc = mouse_move(wuss, p, hit);
  wuss__message_leave(wuss);

  return rc;
}
