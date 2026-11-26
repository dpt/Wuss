/* wuss/furniture/click.c -- wuss - pointer clicks on window furniture */

#include "../core/types.h"
#include "../core/dispatch.h"
#include "../core/geometry.h"
#include "../core/invalidate.h"
#include "press.h"

void wuss__furniture_set_pressed(wuss_window_t          *win,
                                 wuss_furniture_region_t region)
{
  wuss_t *wuss;
  box_t   pressed;

  wuss = win->wuss;

  if (wuss->furniture.pressed_region != wuss_FURNITURE_NONE)
  {
    wuss__furniture_pressed_box(win, wuss->furniture.pressed_region, &pressed);
    wuss__invalidate_clipped(win, &pressed);
  }

  wuss->furniture.pressed_region = region;

  if (region != wuss_FURNITURE_NONE)
  {
    wuss__furniture_pressed_box(win, region, &pressed);
    wuss__invalidate_clipped(win, &pressed);
  }
}

void wuss__furniture_hold(wuss_window_t          *win,
                          wuss_furniture_region_t region)
{
  win->wuss->furniture.dragging    = win;
  win->wuss->furniture.drag_kind   = wuss_FURNITURE_DRAG_NONE;
  win->wuss->furniture.repeat_step = 0;
  wuss__furniture_set_pressed(win, region);
}

/* Repaint both sausages, so a sausage drag starting or ending shows or clears
 * its active colour even when the scroll offset never moved. Each is grown by
 * the well's outline, which a toolsprites sausage draws over. */
static void invalidate_sausages(wuss_window_t *win)
{
  box_t sausage;
  int   horizontal;

  for (horizontal = 0; horizontal < 2; horizontal++)
  {
    if (win->flags & (horizontal ? wuss_WINDOW_HSCROLL : wuss_WINDOW_VSCROLL))
    {
      wuss__scroll_sausage_box(win, horizontal, &sausage);
      box_grow(&sausage, WUSS_DIVIDER_PX);
      wuss__invalidate_clipped(win, &sausage);
    }
  }
}

void wuss__furniture_arm_drag(wuss_window_t             *win,
                              wuss_furniture_drag_kind_t kind,
                              point_t                    p,
                              wuss_button_t              button)
{
  wuss_t *wuss;
  point_t scroll;

  wuss = win->wuss;
  wuss_window_get_scroll(win, &scroll);

  wuss->furniture.dragging          = win;
  wuss->furniture.drag_kind         = kind;
  wuss->furniture.drag              = p;
  wuss->furniture.drag_scroll_start = scroll;
  wuss->furniture.drag_both         = (button & wuss_BUTTON_ADJUST) != 0;

  if (kind == wuss_FURNITURE_DRAG_VSCROLL_SAUSAGE ||
      kind == wuss_FURNITURE_DRAG_HSCROLL_SAUSAGE)
  {
    invalidate_sausages(win);
    wuss__furniture_sausage_bounds(win, kind, wuss->furniture.drag_both, p,
                                   &wuss->pointer_bounds);
  }
}

wuss_window_t *wuss__furniture_release(wuss_t             *wuss,
                                       wuss_mouse_action_t action)
{
  wuss_window_t *win;

  win = wuss->furniture.dragging;
  if (action != wuss_MOUSE_UP || win == NULL)
    return NULL;

  wuss__furniture_set_pressed(win, wuss_FURNITURE_NONE);

  if (wuss->furniture.drag_kind == wuss_FURNITURE_DRAG_VSCROLL_SAUSAGE ||
      wuss->furniture.drag_kind == wuss_FURNITURE_DRAG_HSCROLL_SAUSAGE)
    invalidate_sausages(win);

  wuss->furniture.dragging  = NULL;
  wuss->furniture.drag_kind = wuss_FURNITURE_DRAG_NONE;

  return win;
}

int wuss__furniture_click(wuss_window_t      *win,
                          point_t             p,
                          wuss_button_t       button,
                          wuss_mouse_action_t action,
                          result_t           *rc)
{
  const wuss__furniture_element_t *element;

  element = wuss__furniture_element(win->wuss->furniture_ops->hit_test(win, p));
  if (element == NULL || element->press == NULL)
    return 0;

  *rc = element->press(win, element, p, button, action);

  return 1;
}
