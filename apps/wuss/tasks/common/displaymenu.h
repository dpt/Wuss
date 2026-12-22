/* wuss/tasks/common/displaymenu.h -- "Display" submenu holding "Dithering" */

#ifndef TASKS_DISPLAYMENU_H
#define TASKS_DISPLAYMENU_H

#include <limits.h>
#include <stdint.h>

#include "base/utils.h"
#include "framebuf/screen.h"
#include "geom/size.h"
#include "wuss/component/scaleview.h"
#include "wuss/menu.h"
#include "wuss/window.h"

/* a "Display" submenu whose one row opens a "Dithering" submenu with one row
 * per screen_dither_t, for a task to embed and hang off the top row of its
 * main menu. displaymenu_add_scale adds "Scale view", then "Fit to screen"
 * and "Fit to window" beneath a divider */
typedef struct displaymenu
{
  wuss_menu_item_t dithering_items[3]; /* indexed by screen_dither_t */
  wuss_menu_t      dithering;          /* "Dithering" */
  wuss_menu_item_t items[4];
  wuss_menu_t      menu;               /* "Display": the main menu's
                                        * submenu */
}
displaymenu_t;

/* rows of the "Display" submenu that displaymenu_add_scale adds */
#define DISPLAYMENU_SCALE      1
#define DISPLAYMENU_FIT_SCREEN 2
#define DISPLAYMENU_FIT_WINDOW 3

/* build dm's rows and tick the one for dithering */
static inline void displaymenu_init(displaymenu_t  *dm,
                                    screen_dither_t dithering)
{
  WUSS_MENU_ITEM(dm->dithering_items, screen_DITHER_NEAREST, "Nearest",
                 wuss_MENU_ITEM_NONE);
  WUSS_MENU_ITEM(dm->dithering_items, screen_DITHER_BAYER, "Bayer",
                 wuss_MENU_ITEM_NONE);
  WUSS_MENU_ITEM(dm->dithering_items, screen_DITHER_BLUE_NOISE, "Blue noise",
                 wuss_MENU_ITEM_NONE);
  WUSS_MENU_TITLE(dm->dithering, "Dithering", dm->dithering_items,
                  NELEMS(dm->dithering_items));
  wuss_menu_tick_exclusive(&dm->dithering, (int) dithering);

  WUSS_MENU_ITEM_MENU(dm->items, 0, "Dithering", wuss_MENU_ITEM_NONE,
                      &dm->dithering);
  WUSS_MENU_TITLE(dm->menu, "Display", dm->items, 1);
}

/* after displaymenu_init: add "Scale view" (opening scaleview's dialogue,
 * from wuss_scaleview_window, as its leaf), then "Fit to screen" and
 * "Fit to window" to the "Display" submenu */
static inline void displaymenu_add_scale(displaymenu_t *dm,
                                         wuss_window_t *scaleview)
{
  WUSS_MENU_ITEM_WINDOW(dm->items, DISPLAYMENU_SCALE, "Scale view",
                        wuss_MENU_ITEM_PRE_OPEN, scaleview);
  WUSS_MENU_ITEM(dm->items, DISPLAYMENU_FIT_SCREEN, "Fit to screen",
                 wuss_MENU_ITEM_DASHED);
  WUSS_MENU_ITEM(dm->items, DISPLAYMENU_FIT_WINDOW, "Fit to window",
                 wuss_MENU_ITEM_NONE);
  WUSS_MENU_TITLE(dm->menu, "Display", dm->items, NELEMS(dm->items));
}

/* shade or unshade the scaling rows ("Scale view", "Fit to screen" and
 * "Fit to window") in dm and in the open chain handle */
static inline void displaymenu_disable_scale(displaymenu_t     *dm,
                                             wuss_menu_handle_t handle,
                                             int                disable)
{
  wuss_menu_disable_item_live(handle, &dm->menu, DISPLAYMENU_SCALE, disable);
  wuss_menu_disable_item_live(handle, &dm->menu, DISPLAYMENU_FIT_SCREEN,
                              disable);
  wuss_menu_disable_item_live(handle, &dm->menu, DISPLAYMENU_FIT_WINDOW,
                              disable);
}

/* ----- one "Scale view" dialogue shared by every instance of a task ----- */

/* A task keeps one of these, zeroed, as a static. The dialogue acts on owner:
 * set it to the instance whose menu opens. The choice function gets the
 * displaymenu_scale_t as its opaque. */
typedef struct displaymenu_scale
{
  wuss_scaleview_t *scaleview; /* owned; NULL until first used */
  int               refs;      /* instances holding scaleview */
  void             *owner;     /* instance the dialogue acts on, or NULL */
}
displaymenu_scale_t;

/* take a reference to ss's dialogue in *out, creating it on first use */
static inline result_t displaymenu_scale_get(displaymenu_scale_t        *ss,
                                             wuss_t                     *wuss,
                                             wuss_scaleview_choice_fn_t *fn,
                                             wuss_scaleview_t          **out)
{
  result_t rc;

  if (ss->scaleview == NULL)
  {
    rc = wuss_scaleview_create(wuss, fn, ss, &ss->scaleview);
    if (rc != result_OK)
      return rc;
  }
  ss->refs++;
  *out = ss->scaleview;

  return result_OK;
}

/* drop instance's reference in *sv, if it holds one; the last frees the
 * dialogue */
static inline void displaymenu_scale_put(displaymenu_scale_t *ss,
                                         void                *instance,
                                         wuss_scaleview_t   **sv)
{
  if (ss->owner == instance)
    ss->owner = NULL;
  if (*sv == NULL)
    return;

  *sv = NULL;
  if (--ss->refs == 0)
  {
    wuss_scaleview_destroy(ss->scaleview);
    ss->scaleview = NULL;
  }
}

/* tick row index, both in dm and in the open chain handle, and return the
 * method it names */
static inline screen_dither_t displaymenu_select(displaymenu_t     *dm,
                                                 wuss_menu_handle_t handle,
                                                 int                index)
{
  wuss_menu_tick_exclusive_live(handle, &dm->dithering, index);

  return (screen_dither_t) index;
}

/* ----- scaling, for a window whose content is exactly one image ----- */

/* size at percent, rounded up as screen_copy_bitmap_scaled rounds its
 * extent */
static inline size2d_t displaymenu_scaled_size(size2d_t size, int percent)
{
  int64_t w, h;

  w = ((int64_t) size.w * percent + 99) / 100;
  h = ((int64_t) size.h * percent + 99) / 100;

  return SIZE2D((int) MIN(w, (int64_t) INT_MAX),
                (int) MIN(h, (int64_t) INT_MAX));
}

/* the percent a key press zooms a view at percent to, or 0 if it is not a
 * zoom key: + (or =) and - step through the usual zooms, staying put past
 * either end, and 1 to 9 give 100% to 900% */
static inline int displaymenu_zoom_key(int                  code,
                                       wuss_key_modifiers_t modifiers,
                                       int                  percent)
{
  static const int zooms[] =
  {
    25, 33, 50, 67, 100, 150, 200, 300, 400, 600,
    800, 1200, 1600, 2400, 3200, 4800, 6400
  };

  int n;
  int i;

  if (modifiers & (wuss_KEY_MOD_CTRL | wuss_KEY_MOD_ALT))
    return 0;

  if (code >= '1' && code <= '9')
    return (code - '0') * 100;

  if (code != '+' && code != '=' && code != '-')
    return 0;

  n = (int) NELEMS(zooms);
  for (i = 0; i < n; i++)
  {
    if (code != '-' && zooms[i] > percent)
      return zooms[i];
    if (code == '-' && zooms[n - 1 - i] < percent)
      return zooms[n - 1 - i];
  }

  return percent;
}

/* blit bm at percent with its top left at (x, y) */
static inline result_t displaymenu_draw(screen_t       *scr,
                                        int             x,
                                        int             y,
                                        const bitmap_t *bm,
                                        int             percent,
                                        screen_dither_t dithering)
{
  size2d_t       sz;
  box_t          box;
  screen_scale_t scale;

  sz         = displaymenu_scaled_size(bm->size, percent);
  box        = (box_t) { x, y, x + sz.w, y + sz.h };
  scale.xmul = scale.ymul = percent;
  scale.xdiv = scale.ydiv = 100;

  return screen_copy_bitmap_scaled_dithered(scr, &box, bm, &scale, dithering);
}

/* where a window fitted to the screen goes once resized: centred on the
 * whole screen, as the safe area is smaller than the fit */
static const wuss_place_t displaymenu_fit_place =
{
  wuss_PLACE_IGNORE_SAFE_AREA, wuss_ALIGN_CENTRE, NULL, { 0, 0 },
  { 0, 0, 0, 0 }
};

/* the percent that fits an image of size at 1:1 into the screen (to_screen
 * non-zero) or window. Fitting to the screen first moves window to the
 * screen's top left, as a resize stops at the screen's edge: place it with
 * displaymenu_fit_place after resizing */
static inline int displaymenu_fit_percent(wuss_window_t *window,
                                          int            to_screen,
                                          size2d_t       size)
{
  box_t    visible;
  box_t    content;
  size2d_t avail;
  int64_t  pw, ph;
  int64_t  percent;

  if (to_screen)
  {
    wuss_window_get_visible_bounds(window, &visible);
    wuss_window_get_content_bounds(window, &content);
    wuss_window_move(window, POINT(content.x0 - visible.x0,
                                   content.y0 - visible.y0));
    wuss_window_get_max_content(window, &avail);
  }
  else
  {
    wuss_window_get_content_bounds(window, &content);
    avail = SIZE2D(content.x1 - content.x0, content.y1 - content.y0);
  }

  pw      = ((int64_t) avail.w * 100) / size.w;
  ph      = ((int64_t) avail.h * 100) / size.h;
  percent = MIN(pw, ph);

  return (int) CLAMP(percent, (int64_t) wuss_SCALEVIEW_MIN,
                     (int64_t) wuss_SCALEVIEW_MAX);
}

#endif /* TASKS_DISPLAYMENU_H */
