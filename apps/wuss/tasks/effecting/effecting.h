/* wuss/tasks/effecting/effecting.h -- bitmap effects task */

#ifndef TASKS_EFFECTING_H
#define TASKS_EFFECTING_H

#ifdef WUSS_APP

#include "framebuf/bitmap.h"
#include "framebuf/screen.h"
#include "io/path.h"
#include "wuss/component/saveas.h"
#include "wuss/menu.h"
#include "wuss/window.h"

#include "../common/displaymenu.h"
#include "../common/effectstack.h"
#include "../common/histview.h"
#include "../common/maskedit.h"
#include "../common/taskapp.h"

#define EFFECTING_MAX_NAME_LEN TASKAPP_IMAGE_NAME_MAX

/* menu rows: File reduces to Save, Edit to Undo, View to Histogram and
 * Display; the objects are the Mask and the effect stack, whose rows are
 * Mutate, Randomise and Reset */
enum
{
  EFFECTING_MENU_SAVE,
  EFFECTING_MENU_UNDO,
  EFFECTING_MENU_HISTOGRAM,
  EFFECTING_MENU_DISPLAY,
  EFFECTING_MENU_MASK,
  EFFECTING_MENU_MUTATE,
  EFFECTING_MENU_RANDOMISE,
  EFFECTING_MENU_RESET,
  EFFECTING_MENU__LIMIT
};

/* "Mask" submenu rows */
enum
{
  EFFECTING_MASK_EDIT,
  EFFECTING_MASK_SAVE,
  EFFECTING_MASK_CLEAR,
  EFFECTING_MASK__LIMIT
};

/* effecting_task::flags bits */
enum
{
  effecting_FLAG_MODIFIED      = 1u << 0, /* the result has unsaved changes */
  effecting_FLAG_EMPTY_CLEAN   = 1u << 1, /* an empty stack gives the image as
                                           * last loaded or saved */
  effecting_FLAG_MASK_EDITING  = 1u << 2, /* as effecting_mask_changed last
                                           * saw */
  effecting_FLAG_SHOW_ORIGINAL = 1u << 3  /* the window shows the original,
                                           * not the result */
};

/* window's task: a PNG or JPEG dropped on its icon or window (DataLoad) is
 * run through an effect stack (see effectstack.h). SELECT toggles between
 * the result and the original. Menu sets the dithering used on paletted
 * screens, shows the result's histogram, edits the mask, randomises, mutates,
 * resets or undoes the stack or writes the result as a PNG. The stack window
 * edits the stack; its Apply makes the result permanent and Reset discards
 * it. A mask (see maskedit.h) limits where the stack applies; while it is
 * edited the image window's pointer paints it. Every change re-applies at
 * once. */
typedef struct effecting_task
{
  taskapp_instance_t base;
  bitmap_t           source;  /* owned base; NULL until DataLoad */
  effectstack_t      stack;
  histview_t         histogram; /* of the result */
  maskedit_t         mask;

  char               path[DPTLIB_MAXPATH]; /* file shown; "" until
                                * DataLoad */
  char               name[EFFECTING_MAX_NAME_LEN]; /* leafname of the shown
                                * image, less ".png" */

  /* the document is the result: base.path is the PNG it was last saved as,
   * "" until then, so that no save writes over the original by itself */
  unsigned int       flags;     /* effecting_FLAG_* */

  displaymenu_t       display;
  screen_dither_t    dithering; /* method for paletted screens */
  int                scale;     /* percent the image is shown at */
  wuss_scaleview_t  *scaleview; /* borrowed: "Display"'s "Scale view" leaf,
                                 * shared by every instance; dropped at
                                 * QUIT */
  wuss_menu_item_t   menu_items[EFFECTING_MENU__LIMIT];
  wuss_menu_t        mask_menu;
  wuss_menu_item_t   mask_items[EFFECTING_MASK__LIMIT];
}
effecting_task_t;

/* install the icon bar app that opens effects windows on demand */
result_t effecting_app_create(wuss_t *wuss);

/* the app's description, for a Filer's "Open with" */
extern const taskapp_desc_t effecting_desc;

#endif /* WUSS_APP */

#endif /* TASKS_EFFECTING_H */
