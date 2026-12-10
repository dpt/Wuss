/* wuss/tasks/common/textstyle.h -- Spacing, Alignment and Colours menus */

#ifndef TASKS_TEXTSTYLE_H
#define TASKS_TEXTSTYLE_H

#ifdef WUSS_APP

#include "base/result.h"
#include "framebuf/colour.h"
#include "text/mdtext.h"
#include "wuss/menu.h"
#include "wuss/wuss.h"

/* the rows of the Spacing and Alignment submenus */
#define TEXTSTYLE_SPACINGS 4 /* Normal, Letter, Word, Letter+Word */
#define TEXTSTYLE_ALIGNS   3 /* Left, Centre, Right: mdtext_align_t order */

/* how a task sets mdtext: its spacing, alignment and colours, with the three
 * submenus that pick them. Point a task's own menu rows at spacing_menu,
 * align_menu and colours_menu */
typedef struct textstyle
{
  wuss_t          *wuss;
  int              with_none; /* Background offers "None" */
  int              spacing;   /* Spacing row */
  mdtext_align_t   align;
  wuss_colour_t    fg;        /* an index, or wuss_COLOUR_BLACK by default */
  wuss_colour_t    bg;        /* an index, wuss_COLOUR_WHITE by default or
                               * wuss_NO_BACKGROUND, if with_none */
  wuss_colour_t   *target;    /* &fg or &bg: the Colours row last opened */
  wuss_menu_item_t spacing_items[TEXTSTYLE_SPACINGS];
  wuss_menu_t      spacing_menu;
  wuss_menu_item_t align_items[TEXTSTYLE_ALIGNS];
  wuss_menu_t      align_menu;
  wuss_menu_item_t colours_items[2];
  wuss_menu_t      colours_menu;
}
textstyle_t;

/* build the submenus and set the defaults (see textstyle_reset). With
 * with_none the Background menu offers "None". result_OOM if the shared
 * colour menu cannot be built. The struct must not move after this */
result_t textstyle_init(textstyle_t *ts, wuss_t *wuss, int with_none);

/* back to the defaults: Normal spacing, Left alignment, black on white, or
 * on None with with_none. Does not tick: call textstyle_ticks */
void textstyle_reset(textstyle_t *ts);

/* tick the Spacing and Alignment rows, in the menus and, if open, on screen
 * through handle (NULL for the menus only) */
void textstyle_ticks(textstyle_t *ts, wuss_menu_handle_t handle);

/* copy the spacing and alignment into md, for its next layout */
void textstyle_apply(const textstyle_t *ts, mdtext_t *md);

/* the colours to draw with: bg is transparent for None */
void textstyle_colours(const textstyle_t *ts, colour_t *fg, colour_t *bg);

/* answer a wuss_EVENT_PRE_SUBMENU_OPEN for a Colours row by opening the
 * shared colour menu on its colour. Returns 1 with *rc set if the event was
 * for colours_menu, else 0 */
int textstyle_pre_submenu_open(textstyle_t        *ts,
                               const wuss_event_t *event,
                               result_t           *rc);

/* take a wuss_EVENT_MENU_SELECT from one of the submenus, ticking the
 * picked row. Returns 1 if the style changed, so the caller redraws */
int textstyle_select(textstyle_t        *ts,
                     wuss_menu_handle_t  handle,
                     const wuss_event_t *event);

#endif /* WUSS_APP */

#endif /* TASKS_TEXTSTYLE_H */
