/* wuss/set-font.c -- replace a font slot mid-session */

#include <assert.h>

#include "geom/box.h"

#include "impl.h"

#ifdef WUSS_FURNITURE
/* Keep "window"'s content size across a titlebar height change: its visible
 * box grows or shrinks from the top-left by however much the chrome (the
 * titlebar itself, and the scrollbar/resize carve sized from it) did. Then
 * grow it further where the content is now too small for the resized
 * furniture (see wuss__furniture_min_content). */
static void regrow(wuss_window_t      *window,
                   int                 old_height,
                   wuss_toolsprites_t *old_sprites)
{
  wuss_t             *wuss;
  int                 new_height;
  wuss_toolsprites_t *new_sprites;
  box_t               before;
  box_t               after;
  size2d_t            need;
  int                 dx, dy;
  int                 chrome_w, chrome_h;

  wuss        = window->wuss;
  new_height  = wuss->titlebar_height;
  new_sprites = wuss->toolsprites;

  wuss->titlebar_height = old_height;
  wuss->toolsprites     = old_sprites;
  wuss__content_box(window, &before);
  wuss->titlebar_height = new_height;
  wuss->toolsprites     = new_sprites;
  wuss__content_box(window, &after);
  wuss__furniture_min_content(window, &need);

  dx = (before.x1 - before.x0) - (after.x1 - after.x0);
  dy = (before.y1 - before.y0) - (after.y1 - after.y0);

  window->visible.x1 += dx;
  window->visible.y1 += dy;
  if (wuss__window_toggled(window))
  {
    window->pre_toggle.x1 += dx;
    window->pre_toggle.y1 += dy;
  }

  /* the chrome is the same for the toggled and pre-toggle boxes */
  chrome_w = (window->visible.x1 - window->visible.x0) - (before.x1 - before.x0);
  chrome_h = (window->visible.y1 - window->visible.y0) - (before.y1 - before.y0);

  window->visible.x1 += MAX(0, need.w - (before.x1 - before.x0));
  window->visible.y1 += MAX(0, need.h - (before.y1 - before.y0));
  if (wuss__window_toggled(window))
  {
    window->pre_toggle.x1 += MAX(0, need.w - (window->pre_toggle.x1 - window->pre_toggle.x0 - chrome_w));
    window->pre_toggle.y1 += MAX(0, need.h - (window->pre_toggle.y1 - window->pre_toggle.y0 - chrome_h));
  }

  wuss__nudge_visible_onscreen(window);
  wuss__chrome_invalidate_layout(window);
}

void wuss__regrow_all(wuss_t             *wuss,
                      int                 old_height,
                      wuss_toolsprites_t *old_sprites)
{
  wuss_window_t *win;

  if (wuss->titlebar_height == old_height && wuss->toolsprites == old_sprites)
    return;

  for (win = wuss__z_first(wuss); win != NULL; win = wuss__z_below(win))
    regrow(win, old_height, old_sprites);
}
#endif

result_t wuss_set_font_n(wuss_t                 *wuss,
                         int                     index,
                         const wuss_font_desc_t *desc)
{
#ifdef WUSS_FURNITURE
  int old_height;
  int auto_height;
#endif
  wuss_window_t *win;

  assert(wuss != NULL);
  assert(desc != NULL);

  if (index < 0 || index >= wuss_MAX_FONTS || desc->font == NULL)
    return result_BAD_ARG;

#ifdef WUSS_FURNITURE
  old_height  = wuss->titlebar_height;
  auto_height = wuss__titlebar_height_auto(wuss);
#endif

  /* unlink the outgoing font too, as its owner may now free it or the symbol
   * font */
  wuss__fontset_set_fallback(&wuss->fonts, wuss->font_cache, NULL);
  wuss__fontset_set(&wuss->fonts, index, desc);
  wuss__fontset_set_fallback(&wuss->fonts, wuss->font_cache,
                             wuss->fonts.fonts[wuss_FONT_SLOT_SYMBOL]);

  /* the icon bar's height follows the system font */
  for (win = wuss__z_first(wuss); win != NULL; win = wuss__z_below(win))
    if (win->flags & wuss_WINDOW_PINNED)
      wuss__fit_pinned_window(win);

#ifdef WUSS_FURNITURE
  /* ponytail: an explicit config height that happens to equal the derived
   * one is taken as derived; store a flag if that ever matters */
  if (old_height == auto_height)
  {
    wuss->titlebar_height = wuss__titlebar_height_auto(wuss);
    wuss__regrow_all(wuss, old_height, wuss->toolsprites);
  }
#endif

  wuss__invalidate_screen(wuss);

  return wuss__relayout_all(wuss);
}
