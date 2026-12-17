/* wuss/gadget/stringset.c -- a field with a pop-up menu of fixed strings */

#include <limits.h>
#include <stddef.h>
#include <string.h>

#ifdef FORTIFY
#include "fortify/fortify.h"
#endif

#include "base/result.h"
#include "framebuf/bitmap.h"
#include "framebuf/bmfont.h"
#include "geom/box.h"
#include "geom/point.h"

#include "wuss/icon.h"
#include "wuss/icon-spec.h"
#include "wuss/menu.h"
#include "wuss/window.h"

#include "wuss/gadget/stringset.h"

#include "../core/types.h"
#include "../font/font.h"
#include "../icon.h"
#include "popup.h"

/* ----------------------------------------------------------------------- */

/* The menu's items[] trails the struct, one per string, so the whole gadget
 * is a single allocation. handle is non-NULL only while the gadget's chain
 * is open: a closing pick or a wuss_EVENT_MENU_CLOSED drops it, since the
 * chain is freed by then and wuss_menu_close would dereference it. */
struct wuss_stringset
{
  alloc_t                      alloc;  /* copied hooks; wuss_t not retained */
  wuss_window_t               *window;
  wuss_icon_t                 *field;
  wuss_icon_t                 *arrow;
  wuss_icon_t                 *title_icon; /* NULL if none */
  wuss_icon_t                 *suffix_icon; /* NULL if none */
  box_t                        bbox;
  const char                  *title;
  int                          title_width;
  const char                  *suffix; /* NULL if none */
  const char *const           *strings;
  int                          count;
  int                          index;
  wuss_stringset_changed_fn_t *changed;
  void                        *opaque;
  wuss_menu_handle_t           handle;
  wuss_menu_t                  menu;
  wuss_menu_item_t             items[];
};

/* ----------------------------------------------------------------------- */

result_t wuss_stringset_create(wuss_window_t               *window,
                               box_t                        bbox,
                               const char                  *title,
                               int                          title_width,
                               const char *const           *strings,
                               int                          count,
                               wuss_stringset_changed_fn_t *changed,
                               void                        *opaque,
                               wuss_stringset_t           **out)
{
  result_t          rc;
  wuss_t           *wuss;
  wuss_stringset_t *ss;
  wuss_icon_spec_t  specs[3];
  wuss_icon_t      *icons[3];
  box_t             field;
  int               nspecs;
  int               i;

  if (out == NULL || window == NULL || strings == NULL)
    return result_NULL_ARG;

  if (count < 1)
    return result_BAD_ARG;

  wuss = window->task->wuss;

  ss = wuss->alloc.malloc(sizeof(*ss) + (size_t) count * sizeof(ss->items[0]));
  if (ss == NULL)
    return result_OOM;

  memset(ss->items, 0, (size_t) count * sizeof(ss->items[0]));
  for (i = 0; i < count; i++)
    WUSS_MENU_ITEM(ss->items, i, strings[i], wuss_MENU_ITEM_NONE);
  WUSS_MENU_TITLE(ss->menu, title, ss->items, count);

  nspecs = wuss__popup_layout(wuss, bbox, title, title_width, "gright",
                              "gright-p", specs, &field);

  wuss_icon_spec_display(&specs[0], field, strings[0], 0);

  rc = wuss_icon_create_array(window, specs, nspecs, icons);
  if (rc != result_OK)
  {
    wuss->alloc.free(ss);
    return rc;
  }

  ss->alloc       = wuss->alloc;
  ss->window      = window;
  ss->field       = icons[0];
  ss->arrow       = icons[1];
  ss->title_icon  = (nspecs > 2) ? icons[2] : NULL;
  ss->suffix_icon = NULL;
  ss->bbox        = bbox;
  ss->title       = title;
  ss->title_width = title_width;
  ss->suffix      = NULL;
  ss->strings     = strings;
  ss->count       = count;
  ss->index       = 0;
  ss->changed     = changed;
  ss->opaque      = opaque;
  ss->handle      = NULL;

  *out = ss;
  return result_OK;
}

void wuss_stringset_destroy(wuss_stringset_t *doomed)
{
  if (doomed == NULL)
    return;

  wuss_menu_close(doomed->handle);
  doomed->alloc.free(doomed);
}

void wuss_stringset_remove(wuss_stringset_t *doomed)
{
  if (doomed == NULL)
    return;

  wuss_icon_destroy(doomed->window, doomed->suffix_icon);
  wuss_icon_destroy(doomed->window, doomed->title_icon);
  wuss_icon_destroy(doomed->window, doomed->arrow);
  wuss_icon_destroy(doomed->window, doomed->field);
  wuss_stringset_destroy(doomed);
}

/* Split bbox into the suffix's box at its right edge, fitted to the text,
 * and the rest for the title, field and arrow. Without a suffix "rest" is
 * all of bbox. */
static void stringset_split(const wuss_stringset_t *ss,
                            box_t                   bbox,
                            box_t                  *rest,
                            box_t                  *suffix)
{
  bmfont_t *font;
  int       w;

  *rest   = bbox;
  *suffix = bbox;

  font = ss->window->task->wuss->fonts.fonts[wuss_FONT_SLOT_REGULAR];
  if (ss->suffix == NULL || font == NULL)
    return;

  w          = (int) wuss__text_width(font, ss->suffix) +
               2 * WUSS_LABEL_TEXT_PAD;
  suffix->x0 = bbox.x1 - w;
  rest->x1   = suffix->x0 - wuss_STD_GAP;
}

void wuss_stringset_set_bbox(wuss_stringset_t *stringset, const box_t *bbox)
{
  box_t rest;
  box_t suffix;
  box_t field;

  stringset->bbox = *bbox;
  stringset_split(stringset, stringset->bbox, &rest, &suffix);

  wuss__popup_relayout(stringset->window, rest, stringset->title,
                       stringset->title_width, "gright", "gright-p",
                       stringset->arrow, stringset->title_icon, &field);
  wuss_icon_set_bbox(stringset->window, stringset->field, &field);
  if (stringset->suffix_icon != NULL)
    wuss_icon_set_bbox(stringset->window, stringset->suffix_icon, &suffix);
}

result_t wuss_stringset_set_suffix(wuss_stringset_t *stringset,
                                   const char       *suffix)
{
  result_t         rc;
  box_t            rest;
  box_t            box;
  wuss_icon_spec_t spec;

  if (suffix != NULL && suffix[0] == '\0')
    suffix = NULL;

  wuss_icon_destroy(stringset->window, stringset->suffix_icon);
  stringset->suffix_icon = NULL;
  stringset->suffix      = suffix;

  if (stringset->suffix != NULL)
  {
    stringset_split(stringset, stringset->bbox, &rest, &box);
    wuss_icon_spec_label(&spec, box, stringset->suffix, 0);
    rc = wuss_icon_create(stringset->window, &spec, &stringset->suffix_icon);
    if (rc != result_OK)
    {
      stringset->suffix = NULL;
      wuss_stringset_set_bbox(stringset, &stringset->bbox);
      return rc;
    }
  }

  wuss_stringset_set_bbox(stringset, &stringset->bbox);
  return result_OK;
}

/* ----------------------------------------------------------------------- */

/* Open the menu with its top-left at the arrow's top-right, current entry
 * ticked. */
static result_t stringset_open(wuss_stringset_t *ss)
{
  wuss_menu_tick_exclusive(&ss->menu, ss->index);
  return wuss__popup_open(ss->window, ss->arrow, &ss->menu, &ss->handle);
}

int wuss_stringset_handle_event(wuss_stringset_t   *ss,
                                const wuss_event_t *event,
                                result_t           *out_result)
{
  result_t rc;
  int      index;

  switch (event->kind)
  {
  case wuss_EVENT_ICON:
    if (event->data.icon.icon != ss->arrow)
      return 0;

    rc = result_OK;
    if (event->data.icon.action == wuss_MOUSE_DOWN &&
        (event->data.icon.button & WUSS_BUTTON_CLICK))
      rc = stringset_open(ss);
    *out_result = rc;
    return 1;

  case wuss_EVENT_MENU_SELECT:
    if (event->data.menu_select.menu != &ss->menu)
      return 0;

    index = event->data.menu_select.index;
    rc    = result_OK;
    if (index >= 0 && index < ss->count && index != ss->index)
    {
      rc = wuss_stringset_set_index(ss, index);
      if (rc == result_OK && ss->changed != NULL)
        rc = ss->changed(ss, index, ss->opaque);
    }

    /* an ADJUST pick leaves the menu open: move its tick too */
    if (wuss_menu_should_keep_open(event))
      wuss_menu_tick_exclusive_live(ss->handle, &ss->menu, ss->index);
    else
      ss->handle = NULL;

    *out_result = rc;
    return 1;

  case wuss_EVENT_MENU_CLOSED:
    /* carries no menu, but only one chain is ever open: if ours was live it
     * is the one that closed. Not consumed -- the task may hold a handle of
     * its own to drop. */
    ss->handle = NULL;
    return 0;

  default:
    return 0;
  }
}

/* ----------------------------------------------------------------------- */

int wuss_stringset_get_index(const wuss_stringset_t *ss)
{
  return ss->index;
}

result_t wuss_stringset_set_index(wuss_stringset_t *ss, int index)
{
  result_t rc;

  if (index < 0 || index >= ss->count)
    return result_BAD_ARG;

  rc = wuss_icon_set_text(ss->window, ss->field, ss->strings[index]);
  if (rc != result_OK)
    return rc;

  ss->index = index;
  return result_OK;
}
