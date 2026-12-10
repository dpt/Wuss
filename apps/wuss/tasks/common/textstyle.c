/* wuss/tasks/common/textstyle.c -- Spacing, Alignment and Colours menus */

#ifdef WUSS_APP

#ifdef FORTIFY
#include "fortify/fortify.h"
#endif

#include "base/utils.h"
#include "wuss/component/colourmenu.h"

#include "textstyle.h"

/* ----------------------------------------------------------------------- */

enum { TEXTSTYLE_FG, TEXTSTYLE_BG };

static const struct
{
  const char *name;
  int         letter;
  int         word;
}
textstyle_spacings[TEXTSTYLE_SPACINGS] =
{
  { "Normal",      0, 0 },
  { "Letter",      1, 0 },
  { "Word",        0, 1 },
  { "Letter+Word", 1, 1 }
};

static const char *textstyle_aligns[TEXTSTYLE_ALIGNS] =
{
  "Left", "Centre", "Right"
};

/* ----------------------------------------------------------------------- */

result_t textstyle_init(textstyle_t *ts, wuss_t *wuss, int with_none)
{
  const wuss_menu_t *colours;
  int                i;

  colours = wuss_colourmenu_menu(wuss);
  if (colours == NULL)
    return result_OOM;

  ts->wuss      = wuss;
  ts->with_none = with_none;
  ts->target    = NULL;
  textstyle_reset(ts);

  for (i = 0; i < TEXTSTYLE_SPACINGS; i++)
    WUSS_MENU_ITEM(ts->spacing_items, i, textstyle_spacings[i].name,
                   wuss_MENU_ITEM_NONE);
  WUSS_MENU_TITLE(ts->spacing_menu, "Spacing", ts->spacing_items,
                  TEXTSTYLE_SPACINGS);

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
  ts->spacing = 0;
  ts->align   = mdtext_ALIGN_LEFT;
  ts->fg      = wuss_COLOUR_BLACK;
  ts->bg      = ts->with_none ? wuss_NO_BACKGROUND : wuss_COLOUR_WHITE;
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
  wuss_menu_tick_exclusive_live(handle, &ts->spacing_menu, ts->spacing);
  wuss_menu_tick_exclusive_live(handle, &ts->align_menu, (int) ts->align);
}

void textstyle_apply(const textstyle_t *ts, mdtext_t *md)
{
  md->spacing.letter_spacing = textstyle_spacings[ts->spacing].letter;
  md->spacing.word_spacing   = textstyle_spacings[ts->spacing].word;
  md->align                  = ts->align;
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

  if (menu == &ts->spacing_menu)
    ts->spacing = index;
  else if (menu == &ts->align_menu)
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
