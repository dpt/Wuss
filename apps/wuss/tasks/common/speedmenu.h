/* wuss/tasks/common/speedmenu.h -- "Speed" submenu */

#ifndef TASKS_SPEEDMENU_H
#define TASKS_SPEEDMENU_H

#include "base/utils.h"
#include "wuss/menu.h"
#include "wuss/task.h"

#define SPEEDMENU_NRATES 5
#define SPEEDMENU_NORMAL 2 /* the rate that scales by 1.0 */

/* a "Speed" submenu with one row per animation rate, for a task to embed and
 * hang off its main menu. The task sets rate to SPEEDMENU_NORMAL to start
 * with and multiplies its idle step by speedmenu_scale */
typedef struct speedmenu
{
  wuss_menu_item_t items[SPEEDMENU_NRATES];
  wuss_menu_t      menu;
  int              rate; /* index of the current row */
}
speedmenu_t;

/* build sm's rows, none ticked, and hang them off row index of items. Leaves
 * the rate alone */
static inline void speedmenu_init(speedmenu_t      *sm,
                                  wuss_menu_item_t *items,
                                  int               index)
{
  static const char *const names[SPEEDMENU_NRATES] =
  {
    "Very slow", "Slow", "Normal", "Fast", "Very fast"
  };

  int i;

  for (i = 0; i < SPEEDMENU_NRATES; i++)
    WUSS_MENU_ITEM(sm->items, i, names[i], wuss_MENU_ITEM_NONE);

  WUSS_MENU_TITLE(sm->menu, "Speed", sm->items, NELEMS(sm->items));

  WUSS_MENU_ITEM_MENU(items, index, "Speed", wuss_MENU_ITEM_NONE, &sm->menu);
  items[index].shortcut = "< >";
}

/* the current rate as a multiple of the normal one */
static inline double speedmenu_scale(const speedmenu_t *sm)
{
  static const double scales[SPEEDMENU_NRATES] = { 0.25, 0.5, 1.0, 2.0, 4.0 };

  return scales[sm->rate];
}

/* set the rate, clamped to the rows, and tick its row, on screen too if the
 * menu is open */
static inline void speedmenu_set(speedmenu_t       *sm,
                                 wuss_menu_handle_t handle,
                                 int                rate)
{
  sm->rate = CLAMP(rate, 0, SPEEDMENU_NRATES - 1);
  wuss_menu_tick_exclusive_live(handle, &sm->menu, sm->rate);
}

/* '<' and '>' step the rate. Returns non-zero if code was one of them */
static inline int speedmenu_key(speedmenu_t       *sm,
                                wuss_menu_handle_t handle,
                                int                code)
{
  if (code != '<' && code != '>')
    return 0;

  speedmenu_set(sm, handle, sm->rate + (code == '<' ? -1 : 1));

  return 1;
}

/* act on a pick from the submenu. Returns non-zero if event was one */
static inline int speedmenu_selected(speedmenu_t        *sm,
                                     wuss_menu_handle_t  handle,
                                     const wuss_event_t *event)
{
  if (event->data.menu_select.menu != &sm->menu)
    return 0;

  speedmenu_set(sm, handle, event->data.menu_select.index);

  return 1;
}

#endif /* TASKS_SPEEDMENU_H */
