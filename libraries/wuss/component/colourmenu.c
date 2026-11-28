/* wuss/component/colourmenu.c -- a menu of the system palette colours */

#include <stddef.h>
#include <stdio.h>
#include <string.h>

#ifdef FORTIFY
#include "fortify/fortify.h"
#endif

#include "base/result.h"
#include "framebuf/colour.h"
#include "framebuf/pixelfmt.h"

#include "wuss/menu.h"
#include "wuss/task.h"
#include "wuss/wuss.h"

#include "wuss/component/colourmenu.h"

#include "../core/types.h"
#include "../core/alloc.h"

/* ----------------------------------------------------------------------- */

#define COLOURMENU_LABEL_SIZE 8 /* "#RRGGBB" and its terminator */

/* ponytail: flat list, one item per palette entry plus a trailing "None"
 * row (always built, shown/hidden via npalette/menu->nitems), index order.
 * One per wuss_t, built on first use and freed by wuss_destroy. Not rebuilt
 * when the palette changes. */
struct wuss__colourmenu
{
  int               npalette;  /* palette rows in menu, None excluded */
  wuss_menu_t      *menu;      /* one block: menu, items, then labels */
  wuss_menu_item_t *items;
  char             *title;
  int               with_none; /* caller's last wuss_colourmenu_set_none */
};

/* The menu is a cache the owner keeps for its callers, so it is reached
 * through a const wuss_t like the palette it shows. */
static struct wuss__colourmenu *colourmenu_state(const wuss_t *wuss)
{
  wuss_t                  *owner;
  struct wuss__colourmenu *cm;

  owner = (wuss_t *) wuss; /* discard const: see above */
  if (owner->colourmenu != NULL)
    return owner->colourmenu;

  cm = owner->alloc.malloc(sizeof(*cm));
  if (cm == NULL)
    return NULL;

  cm->npalette  = 0;
  cm->menu      = NULL;
  cm->items     = NULL;
  cm->title     = NULL;
  cm->with_none = 1;

  owner->colourmenu = cm;
  return cm;
}

/* The built menu, or NULL if wuss has not built one yet. */
static struct wuss__colourmenu *colourmenu_built(const wuss_t *wuss)
{
  if (wuss == NULL || wuss->colourmenu == NULL ||
      wuss->colourmenu->menu == NULL)
    return NULL;

  return wuss->colourmenu;
}

void wuss__colourmenu_free(wuss_t *wuss)
{
  struct wuss__colourmenu *cm;

  cm = wuss->colourmenu;
  if (cm == NULL)
    return;

  wuss->alloc.free(cm->title);
  wuss->alloc.free(cm->menu);
  wuss->alloc.free(cm);
  wuss->colourmenu = NULL;
}

/* Build cm's menu against wuss's current palette. */
static result_t colourmenu_build(const wuss_t            *wuss,
                                 struct wuss__colourmenu *cm)
{
  int   npalette;
  char *labels;
  int   i;

  npalette = wuss->npalette;
  if (npalette > wuss_COLOUR_SYMBOLIC)
    npalette = wuss_COLOUR_SYMBOLIC; /* wuss_colour_t indices above this are
                                      * the symbolic/chrome-role namespace,
                                      * not real palette slots -- don't hand
                                      * them out as swatches */

  cm->title = alloc_strdup(&wuss->alloc, "Colour");
  if (cm->title == NULL)
    return result_OOM;

  cm->menu = wuss->alloc.malloc(sizeof(*cm->menu) +
                                (size_t) (npalette + 1) * sizeof(*cm->items) +
                                (size_t) npalette * COLOURMENU_LABEL_SIZE);
  if (cm->menu == NULL)
  {
    wuss->alloc.free(cm->title);
    cm->title = NULL;
    return result_OOM;
  }

  cm->items = (wuss_menu_item_t *) (cm->menu + 1);
  labels    = (char *) (cm->items + npalette + 1);
  memset(cm->items, 0, (size_t) (npalette + 1) * sizeof(*cm->items));

  cm->menu->title = cm->title;
  cm->menu->items = cm->items;

  for (i = 0; i < npalette; i++)
  {
    unsigned int r, gr, b;

    colour_get_rgb(&wuss->palette[i], &r, &gr, &b);
    snprintf(labels, COLOURMENU_LABEL_SIZE, "#%02X%02X%02X", r, gr, b);

    cm->items[i].text   = labels;
    cm->items[i].flags  = wuss_MENU_ITEM_SWATCH;
    cm->items[i].swatch = (wuss_colour_t) i;

    labels += COLOURMENU_LABEL_SIZE;
  }

  cm->items[npalette].text   = "None";
  cm->items[npalette].flags  = wuss_MENU_ITEM_SWATCH | wuss_MENU_ITEM_DASHED;
  cm->items[npalette].swatch = wuss_NO_BACKGROUND;

  cm->npalette     = npalette;
  cm->menu->nitems = cm->with_none ? npalette + 1 : npalette;

  return result_OK;
}

const wuss_menu_t *wuss_colourmenu_menu(const wuss_t *wuss)
{
  struct wuss__colourmenu *cm;

  if (wuss == NULL)
    return NULL;

  cm = colourmenu_state(wuss);
  if (cm == NULL)
    return NULL;

  if (cm->menu == NULL)
    if (colourmenu_build(wuss, cm) != result_OK)
      return NULL;

  return cm->menu;
}

void wuss_colourmenu_set_none(const wuss_t *wuss, int with_none)
{
  struct wuss__colourmenu *cm;

  if (wuss == NULL)
    return;

  cm = colourmenu_state(wuss);
  if (cm == NULL)
    return;

  cm->with_none = with_none;

  if (cm->menu == NULL)
    return;

  cm->menu->nitems = with_none ? cm->npalette + 1 : cm->npalette;
}

result_t wuss_colourmenu_set_title(const wuss_t *wuss, const char *title)
{
  struct wuss__colourmenu *cm;
  char                    *copy;

  cm = colourmenu_built(wuss);
  if (cm == NULL)
    return result_NULL_ARG;

  copy = alloc_strdup(&wuss->alloc, title ? title : "Colour");
  if (copy == NULL)
  {
    wuss_oom((wuss_t *) wuss); /* callers drop the result */
    return result_OOM;
  }

  wuss->alloc.free(cm->title);
  cm->title       = copy;
  cm->menu->title = cm->title;

  return result_OK;
}

void wuss_colourmenu_set_ticked(const wuss_t *wuss, wuss_colour_t colour)
{
  struct wuss__colourmenu *cm;
  int                      i;

  cm = colourmenu_built(wuss);
  if (cm == NULL)
    return;

  /* walk the None row too, even while hidden, so its tick clears */
  for (i = 0; i < cm->npalette + 1; i++)
    if (cm->items[i].swatch == colour)
      cm->items[i].flags |= wuss_MENU_ITEM_TICKED;
    else
      cm->items[i].flags &= ~(wuss_menu_item_flags_t) wuss_MENU_ITEM_TICKED;
}

void wuss_colourmenu_set_ticked_rgb(const wuss_t *wuss, colour_t colour)
{
  struct wuss__colourmenu *cm;
  wuss_colour_t index;
  int           i;

  cm = colourmenu_built(wuss);
  if (cm == NULL)
    return;

  index = wuss_COLOUR_SYMBOLIC; /* never a row's swatch: ticks nothing */
  for (i = 0; i < cm->npalette; i++)
    if (wuss->palette[i].primary == colour.primary)
    {
      index = (wuss_colour_t) i;
      break;
    }

  wuss_colourmenu_set_ticked(wuss, index);
}

int wuss_colourmenu_selected(const wuss_t       *wuss,
                             const wuss_event_t *ev,
                             wuss_colour_t      *colour)
{
  struct wuss__colourmenu *cm;
  int                      index;

  cm = colourmenu_built(wuss);
  if (cm == NULL)
    return 0;

  index = wuss_menu_select_index(ev, cm->menu);
  if (index < 0)
    return 0;

  /* the pick is now the current colour: move the tick to it, both for the
   * next open and on the rows of a chain an ADJUST pick left open (a no-op
   * once a SELECT pick has torn the chain down) */
  wuss_colourmenu_set_ticked(wuss, cm->items[index].swatch);
  wuss_menu_tick_exclusive_live(wuss__menu_chain(wuss), cm->menu, index);

  *colour = cm->items[index].swatch;
  return 1;
}

const wuss_menu_t *wuss_colourmenu_prepare(const wuss_t *wuss,
                                           const char   *title,
                                           int           with_none,
                                           wuss_colour_t ticked)
{
  const wuss_menu_t *menu;

  /* build first: set_title needs the menu to exist */
  menu = wuss_colourmenu_menu(wuss);
  if (menu == NULL)
    return NULL;

  wuss_colourmenu_set_none(wuss, with_none);
  (void) wuss_colourmenu_set_title(wuss, title); /* ponytail: OOM keeps the
                                                  * old title */
  wuss_colourmenu_set_ticked(wuss, ticked);

  return menu;
}

const wuss_menu_t *wuss_colourmenu_prepare_rgb(const wuss_t *wuss,
                                               const char   *title,
                                               colour_t      ticked)
{
  const wuss_menu_t *menu;

  menu = wuss_colourmenu_menu(wuss);
  if (menu == NULL)
    return NULL;

  wuss_colourmenu_set_none(wuss, 0);
  (void) wuss_colourmenu_set_title(wuss, title);
  wuss_colourmenu_set_ticked_rgb(wuss, ticked);

  return menu;
}

result_t wuss_colourmenu_open(const wuss_t       *wuss,
                              const wuss_event_t *ev,
                              const char         *title,
                              int                 with_none,
                              wuss_colour_t       ticked)
{
  const wuss_menu_t *menu;

  menu = wuss_colourmenu_prepare(wuss, title, with_none, ticked);
  if (menu == NULL)
    return result_OOM;

  return wuss_menu_open_submenu_now(ev->data.pre_submenu_open.handle,
                                    ev->data.pre_submenu_open.index,
                                    menu);
}

result_t wuss_colourmenu_open_rgb(const wuss_t       *wuss,
                                  const wuss_event_t *ev,
                                  const char         *title,
                                  colour_t            ticked)
{
  const wuss_menu_t *menu;

  menu = wuss_colourmenu_prepare_rgb(wuss, title, ticked);
  if (menu == NULL)
    return result_OOM;

  return wuss_menu_open_submenu_now(ev->data.pre_submenu_open.handle,
                                    ev->data.pre_submenu_open.index,
                                    menu);
}

int wuss_colourmenu_selected_rgb(const wuss_t       *wuss,
                                 const wuss_event_t *ev,
                                 colour_t           *colour)
{
  const colour_t *palette;
  int             npalette;
  wuss_colour_t   picked;

  if (!wuss_colourmenu_selected(wuss, ev, &picked))
    return 0;

  palette = wuss_get_palette(wuss, &npalette);
  if (picked >= (wuss_colour_t) npalette)
    return 0;

  *colour = palette[picked];
  return 1;
}

/* ----- colour list ----------------------------------------------------- */

static const char *const colourlist_pair_names[2] =
{
  "Foreground", "Background"
};

result_t wuss_colourlist_init(wuss_colourlist_t *list,
                              const wuss_t      *wuss,
                              int                n,
                              colour_t *const    fields[],
                              const char *const  names[])
{
  int i;

  if (n < 1 || n > WUSS_COLOURLIST_MAX || fields == NULL)
    return result_BAD_ARG;
  if (names == NULL)
  {
    if (n > 2)
      return result_BAD_ARG;
    names = colourlist_pair_names;
  }

  list->target = NULL;

  for (i = 0; i < n; i++)
  {
    list->names[i]  = names[i];
    list->fields[i] = fields[i];

    /* the rows' .submenu only gives each an arrow and a hover target; which
     * menu opens is decided by wuss_colourlist_pre_open */
    WUSS_MENU_ITEM_MENU(list->items, i, names[i], wuss_MENU_ITEM_PRE_OPEN,
                        wuss_colourmenu_menu(wuss));
  }

  WUSS_MENU_TITLE(list->menu, "Colours", list->items, n);

  return result_OK;
}

void wuss_colourlist_init_pair(wuss_colourlist_t *list,
                               const wuss_t      *wuss,
                               colour_t          *fg,
                               colour_t          *bg)
{
  colour_t *fields[2];

  fields[0] = fg;
  fields[1] = bg;

  (void) wuss_colourlist_init(list, wuss, 2, fields, NULL);
}

int wuss_colourlist_pre_open(wuss_colourlist_t  *list,
                             const wuss_t       *wuss,
                             const wuss_event_t *ev,
                             result_t           *out_result)
{
  int index;

  if (ev->kind != wuss_EVENT_PRE_SUBMENU_OPEN ||
      wuss_menu_handle_menu(ev->data.pre_submenu_open.handle) != &list->menu)
    return 0;

  index = ev->data.pre_submenu_open.index;
  if (index < 0 || index >= list->menu.nitems)
    return 0;

  list->target = list->fields[index];

  *out_result = wuss_colourmenu_open_rgb(wuss, ev, list->names[index],
                                         *list->target);
  return 1;
}

int wuss_colourlist_selected(wuss_colourlist_t  *list,
                             const wuss_t       *wuss,
                             const wuss_event_t *ev)
{
  if (list->target == NULL)
    return 0;

  return wuss_colourmenu_selected_rgb(wuss, ev, list->target);
}
