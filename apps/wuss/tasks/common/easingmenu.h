/* wuss/tasks/common/easingmenu.h -- "Easing" submenu */

#ifndef TASKS_EASINGMENU_H
#define TASKS_EASINGMENU_H

#include "base/utils.h"
#include "utils/easing.h"
#include "wuss/menu.h"

/* an "Easing" submenu with one row per easing_kind_t, for a task to embed and
 * hang off its main menu. Row easing_LINEAR reads "None" */
typedef struct easingmenu
{
  wuss_menu_item_t items[easing_NKINDS]; /* indexed by easing_kind_t */
  wuss_menu_t      menu;
}
easingmenu_t;

/* build em's rows, none ticked */
static inline void easingmenu_init(easingmenu_t *em)
{
  static const char *const names[easing_NKINDS] =
  {
    "None", "Quad", "Cubic", "Quart", "Quint", "Sine",
    "Expo", "Circ", "Back", "Elastic", "Bounce"
  };

  int i;

  for (i = 0; i < easing_NKINDS; i++)
    WUSS_MENU_ITEM(em->items, i, names[i], wuss_MENU_ITEM_NONE);

  WUSS_MENU_TITLE(em->menu, "Easing", em->items, NELEMS(em->items));
}

#endif /* TASKS_EASINGMENU_H */
