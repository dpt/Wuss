/* wuss/tasks/common/textstyle.c -- text spacing, alignment and colours */

#ifdef WUSS_APP

#include <stddef.h>

#ifdef FORTIFY
#include "fortify/fortify.h"
#endif

#include "base/utils.h"
#include "wuss/component/colourmenu.h"

#include "textstyle.h"

/* ----------------------------------------------------------------------- */

enum { TEXTSTYLE_FG, TEXTSTYLE_BG };

/* extra pixels. The minimums can close the gaps up, but stay small enough
 * that text does not run backwards */
static const confdlg_row_t textstyle_spacing_rows[] =
{
  { "Letter", -2, 16, 0, offsetof(bmfont_spacing_t, letter_spacing), NULL },
  { "Word",   -2, 32, 0, offsetof(bmfont_spacing_t, word_spacing),   NULL }
};

static const bmfont_spacing_t textstyle_spacing_default = { 0, 0 };

static const char *textstyle_aligns[TEXTSTYLE_ALIGNS] =
{
  "Left", "Centre", "Right"
};

/* ----------------------------------------------------------------------- */

result_t textstyle_init(textstyle_t         *ts,
                        taskapp_instance_t  *instance,
                        int                  with_none,
                        confdlg_applied_fn_t applied)
{
  result_t           rc;
  const wuss_menu_t *colours;
  int                i;

  colours = wuss_colourmenu_menu(instance->wuss);
  if (colours == NULL)
    return result_OOM;

  ts->wuss      = instance->wuss;
  ts->with_none = with_none;
  ts->target    = NULL;
  textstyle_reset(ts);

  ts->spacing_desc.rows        = textstyle_spacing_rows;
  ts->spacing_desc.nrows       = NELEMS(textstyle_spacing_rows);
  ts->spacing_desc.defaults    = &textstyle_spacing_default;
  ts->spacing_desc.config_size = sizeof(ts->spacing);
  ts->spacing_desc.applied     = applied;

  rc = confdlg_create(&ts->spacing_dlg, instance, &ts->spacing_desc,
                      &ts->spacing);
  if (rc != result_OK)
    return rc;
  wuss_window_set_title(wuss_dialogue_window(ts->spacing_dlg.dialogue),
                        "Spacing");

  for (i = 0; i < TEXTSTYLE_ALIGNS; i++)
    WUSS_MENU_ITEM(ts->align_items, i, textstyle_aligns[i],
                   wuss_MENU_ITEM_NONE);
  WUSS_MENU_TITLE(ts->align_menu, "Alignment", ts->align_items,
                  TEXTSTYLE_ALIGNS);

  /* each row's submenu only has to be non-NULL to show its arrow: the
   * shared colour menu is set up for the row as it opens */
  WUSS_MENU_ITEM_MENU(ts->colours_items, TEXTSTYLE_FG, "Foreground",
                      wuss_MENU_ITEM_PRE_OPEN, colours);
  WUSS_MENU_ITEM_MENU(ts->colours_items, TEXTSTYLE_BG, "Background",
                      wuss_MENU_ITEM_PRE_OPEN, colours);
  WUSS_MENU_TITLE(ts->colours_menu, "Colours", ts->colours_items, 2);

  textstyle_ticks(ts, NULL);

  return result_OK;
}

void textstyle_reset(textstyle_t *ts)
{
  ts->spacing = textstyle_spacing_default;
  ts->align   = mdtext_ALIGN_LEFT;
  ts->fg      = wuss_COLOUR_BLACK;
  ts->bg      = wuss_COLOUR_WHITE;
}

/* The palette index for c. The defaults are symbolic, so that they follow a
 * palette change; a picked colour is already an index. */
static wuss_colour_t textstyle_resolve(const textstyle_t *ts,
                                       wuss_colour_t      c)
{
  if (c == wuss_COLOUR_BLACK)
    return wuss_nearest_colour(ts->wuss, 0x00, 0x00, 0x00);
  if (c == wuss_COLOUR_WHITE)
    return wuss_nearest_colour(ts->wuss, 0xFF, 0xFF, 0xFF);
  return c;
}

void textstyle_ticks(textstyle_t *ts, wuss_menu_handle_t handle)
{
  wuss_menu_tick_exclusive_live(handle, &ts->align_menu, (int) ts->align);
}

void textstyle_apply(const textstyle_t *ts, mdtext_t *md)
{
  md->spacing = ts->spacing;
  md->align   = ts->align;
}

void textstyle_colours(const textstyle_t *ts, colour_t *fg, colour_t *bg)
{
  const colour_t *palette;

  palette = wuss_get_palette(ts->wuss, NULL);
  *fg     = palette[textstyle_resolve(ts, ts->fg)];
  *bg     = ts->bg == wuss_NO_BACKGROUND ? colour_rgba(0, 0, 0, 0) :
            palette[textstyle_resolve(ts, ts->bg)];
}

int textstyle_pre_submenu_open(textstyle_t        *ts,
                               const wuss_event_t *event,
                               result_t           *rc)
{
  if (wuss_menu_handle_menu(event->data.pre_submenu_open.handle) !=
      &ts->colours_menu)
    return 0;

  if (event->data.pre_submenu_open.index == TEXTSTYLE_FG)
  {
    ts->target = &ts->fg;
    *rc = wuss_colourmenu_open(ts->wuss, event, "Foreground", 0,
                               textstyle_resolve(ts, ts->fg));
  }
  else
  {
    ts->target = &ts->bg;
    *rc = wuss_colourmenu_open(ts->wuss, event, "Background", ts->with_none,
                               textstyle_resolve(ts, ts->bg));
  }

  return 1;
}

int textstyle_select(textstyle_t        *ts,
                     wuss_menu_handle_t  handle,
                     const wuss_event_t *event)
{
  const wuss_menu_t *menu;
  int                index;
  wuss_colour_t      picked;

  menu  = event->data.menu_select.menu;
  index = event->data.menu_select.index;

  if (menu == &ts->align_menu)
    ts->align = (mdtext_align_t) index;
  else if (ts->target != NULL &&
           wuss_colourmenu_selected(ts->wuss, event, &picked))
    *ts->target = picked;
  else
    return 0;

  textstyle_ticks(ts, handle);
  return 1;
}

#endif /* WUSS_APP */
