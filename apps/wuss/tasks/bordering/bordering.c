/* wuss/tasks/bordering/bordering.c -- border tiles task */

#ifdef WUSS_APP

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef FORTIFY
#include "fortify/fortify.h"
#endif

#include "base/utils.h"
#include "framebuf/bitmap.h"
#include "framebuf/bordertiles.h"
#include "io/path.h"
#include "wuss/component/dialogue.h"
#include "wuss/component/saveas.h"
#include "wuss/menu.h"
#include "wuss/window.h"

#include "../common/common.h"
#include "../common/confdlg.h"
#include "../common/displaymenu.h"

#include "../apps.h"
#include "../common/taskapp.h"

/* Main menu rows */
enum
{
  BORDERING_MENU_DISPLAY,
  BORDERING_MENU_SAVE,
  BORDERING_MENU_SIZE,
  BORDERING_MENU_CORNERS,
  BORDERING_MENU_CONFIG,
  BORDERING_MENU_SWAP,
  BORDERING_MENU_RANDOMISE,
  BORDERING_MENU_RESET,
  BORDERING_MENU__LIMIT
};

/* ----------------------------------------------------------------------- */

static const int bordering_sizes[] = { 32, 64, 128, 256 };
static const char *const bordering_size_names[] =
{
  "32 x 32", "64 x 64", "128 x 128", "256 x 256"
};

/* Named by bordertiles_corner_t */
static const char *const bordering_corner_names[] = { "Round", "Angled" };

/* What the Configuration dialogue edits: see bordertiles_params_t */
typedef struct bordering_config
{
  int softness;
  int roughness;
}
bordering_config_t;

static const bordering_config_t bordering_defaults = { 20, 50 };

static const confdlg_row_t bordering_rows[] =
{
  { "Softness", 0, 100, 0, offsetof(bordering_config_t, softness) },
  { "Roughness", 0, 100, 0, offsetof(bordering_config_t, roughness) }
};

/* ----------------------------------------------------------------------- */

/* An image dropped on the task, at its own size */
typedef struct bordering_image
{
  bitmap_t bm; /* owned base: rgba8888; NULL base for none */
  char     path[DPTLIB_MAXPATH];
  char     name[TASKAPP_IMAGE_NAME_MAX]; /* leafname less the extension */
}
bordering_image_t;

/* Window's task: makes the tiles for the border between two images dropped on
 * it (DataLoad), with DPTLib's bordertiles. The first is the inner texture and
 * each later one the outer, which is transparent until then. MENU picks the
 * settings and Swap exchanges the two. Save writes the sheet of tiles as a
 * PNG. */
typedef struct bordering_task
{
  taskapp_instance_t   base;
  bordering_image_t    inner, outer;
  bitmap_t             sheet; /* owned base: rgba8888; NULL base until the
                               * first DataLoad */
  int                  alpha; /* nonzero: sheet has transparent pixels, so it
                               * needs a checkerboard behind it */

  int                  side;   /* of a tile, in pixels */
  int                  corner; /* a bordertiles_corner_t */
  uint32_t             seed;
  bordering_config_t   config;
  confdlg_t            conf;
  screen_dither_t      dithering; /* how the sheet is blitted to the screen */

  wuss_menu_item_t     size_items[NELEMS(bordering_sizes)];
  wuss_menu_t          size_menu;
  wuss_menu_item_t     corner_items[NELEMS(bordering_corner_names)];
  wuss_menu_t          corner_menu;
  displaymenu_t        display; /* "Display" submenu */
  wuss_menu_item_t     menu_items[BORDERING_MENU__LIMIT];
}
bordering_task_t;

/* ----------------------------------------------------------------------- */

/* Tick the current settings and shade Swap if there is nothing to swap,
 * whether or not the menu is open. */
static void bordering_menu_update(bordering_task_t *task)
{
  int i;

  for (i = 0; bordering_sizes[i] != task->side; i++)
    ;
  wuss_menu_tick_exclusive_live(task->base.menu_handle, &task->size_menu, i);
  wuss_menu_tick_exclusive_live(task->base.menu_handle, &task->corner_menu,
                                task->corner);
  wuss_menu_disable_item_live(task->base.menu_handle, &task->base.menu,
                              BORDERING_MENU_SWAP,
                              task->outer.bm.base == NULL);
}

/* Name the window and the file to save after the inner image. */
static void bordering_retitle(bordering_task_t *task)
{
  char leafname[TASKAPP_IMAGE_NAME_MAX + 16];

  snprintf(leafname, sizeof(leafname), "%s-border.png", task->inner.name);
  wuss_saveas_set_leafname(task->base.saveas, leafname);
  task_set_doc_title(task->base.window, path_leaf(task->inner.path),
                     "Bordering", 0, 0);
}

/* Make the sheet afresh, fitting the window to it if its size has changed. A
 * failure keeps the current sheet. */
static result_t bordering_remake(bordering_task_t *task)
{
  result_t             rc;
  size2d_t             tile;
  size2d_t             size;
  bordertiles_params_t params;
  bitmap_t            *inner, *outer;
  bitmap_t             sheet;

  if (task->inner.bm.base == NULL)
    return result_OK;

  tile       = SIZE2D(task->side, task->side);
  size       = SIZE2D(task->side * bordertiles_COLUMNS,
                      task->side * bordertiles_ROWS);
  params     = (bordertiles_params_t) { task->corner, task->config.softness,
                                        task->config.roughness, task->seed };
  inner      = NULL;
  outer      = NULL;
  sheet.base = NULL;

  rc = bitmap_resize(NULL, &task->inner.bm, tile, bitmap_resample_BOX, 1,
                     &inner);
  if (rc == result_OK && task->outer.bm.base != NULL)
    rc = bitmap_resize(NULL, &task->outer.bm, tile, bitmap_resample_BOX, 1,
                       &outer);
  if (rc == result_OK)
    rc = bitmap_create(NULL, &sheet, size, pixelfmt_rgba8888, NULL);
  if (rc == result_OK)
    rc = bordertiles_make(inner, outer, &params, &sheet);
  bitmap_destroy(NULL, inner);
  bitmap_destroy(NULL, outer);
  if (rc == result_OK &&
      (task->base.window == NULL || task->sheet.size.w != size.w))
    rc = task_window_fit(task->base.delegate, &task->base.window, "Bordering",
                         wuss_WINDOW_DEFAULT | wuss_WINDOW_FOCUSABLE |
                         wuss_WINDOW_GRAB_SCROLL,
                         wuss_NO_BACKDROP, /* the sheet covers it all */
                         size, SIZE2D(0, 0));
  if (rc != result_OK)
  {
    free(sheet.base);
    return rc;
  }

  free(task->sheet.base);
  task->sheet = sheet;
  task->alpha = bitmap_has_transparency(&task->sheet);

  bordering_menu_update(task);
  wuss_window_invalidate_visible(task->base.window);

  return result_OK;
}

/* confdlg_applied_fn_t */
static result_t bordering_applied(bordering_task_t *task, int old)
{
  NOT_USED(old);

  return bordering_remake(task);
}

static const confdlg_desc_t bordering_conf =
{
  bordering_rows, NELEMS(bordering_rows),
  &bordering_defaults, sizeof(bordering_defaults),
  (confdlg_applied_fn_t) bordering_applied
};

/* Exchange the two images. */
static result_t bordering_swap(bordering_task_t *task)
{
  result_t          rc;
  bordering_image_t image;

  image       = task->inner;
  task->inner = task->outer;
  task->outer = image;

  rc = bordering_remake(task);
  if (rc != result_OK)
  {
    task->outer = task->inner;
    task->inner = image;
    return rc;
  }

  bordering_retitle(task);

  return result_OK;
}

/* wuss_saveas_save_fn_t: opaque is the bordering_task_t */
static result_t bordering_save(const char *path, void *opaque)
{
  bordering_task_t *task;

  task = opaque;
  if (task->sheet.base == NULL)
    return result_BAD_ARG;

  return bitmap_save_png(NULL, &task->sheet, path);
}

/* taskapp_desc_t::bitmap: instance is the bordering_task_t */
static const bitmap_t *bordering_bitmap(void *instance)
{
  bordering_task_t *task;

  task = instance;

  return task->sheet.base != NULL ? &task->sheet : NULL;
}

/* Use next, an rgba8888 bitmap whose pixels it takes, named path and name, as
 * the inner texture if there is none, else as the outer. A failure keeps the
 * current images. */
static result_t bordering_take(bordering_task_t *task,
                               const bitmap_t   *next,
                               const char       *path,
                               const char       *name)
{
  result_t           rc;
  bordering_image_t *image;
  bitmap_t           old;

  image     = task->inner.bm.base == NULL ? &task->inner : &task->outer;
  old       = image->bm;
  image->bm = *next;

  rc = bordering_remake(task);
  if (rc != result_OK)
  {
    free(image->bm.base);
    image->bm = old;
    return rc;
  }

  free(old.base);
  snprintf(image->path, sizeof(image->path), "%s", path);
  snprintf(image->name, sizeof(image->name), "%s", name);
  bordering_retitle(task);

  return result_OK;
}

/* Load the image at path and use it. */
static result_t bordering_show(bordering_task_t *task, const char *path)
{
  result_t rc;
  char     name[TASKAPP_IMAGE_NAME_MAX];
  bitmap_t next;

  rc = task_image_load(path, name, sizeof(name), &next, "bordering");
  if (rc != result_OK)
    return rc;

  /* an opaque image loads as rgbx8888, with its spare bytes already 0xFF */
  next.format = pixelfmt_rgba8888;

  return bordering_take(task, &next, path, name);
}

/* ----------------------------------------------------------------------- */

/* Put the settings as they start out, apart from the tile size. */
static void bordering_set_defaults(bordering_task_t *task)
{
  task->corner = bordertiles_CORNER_ROUND;
  task->seed   = 1;
  task->config = bordering_defaults;
}

/* The window opens with the first image. */
static result_t bordering_init(bordering_task_t *task)
{
  result_t rc;
  int      i;

  task->side      = 128;
  task->dithering = screen_DITHER_BLUE_NOISE;
  bordering_set_defaults(task);

  for (i = 0; i < NELEMS(bordering_sizes); i++)
    WUSS_MENU_ITEM(task->size_items, i, bordering_size_names[i],
                   wuss_MENU_ITEM_NONE);
  WUSS_MENU_TITLE(task->size_menu, "Tile size", task->size_items,
                  NELEMS(task->size_items));

  for (i = 0; i < NELEMS(bordering_corner_names); i++)
    WUSS_MENU_ITEM(task->corner_items, i, bordering_corner_names[i],
                   wuss_MENU_ITEM_NONE);
  WUSS_MENU_TITLE(task->corner_menu, "Corners", task->corner_items,
                  NELEMS(task->corner_items));

  displaymenu_init(&task->display, task->dithering);
  WUSS_MENU_ITEM_MENU(task->menu_items, BORDERING_MENU_DISPLAY, "Display",
                      wuss_MENU_ITEM_NONE, &task->display.menu);
  taskapp_save_row(&task->base, task->menu_items, BORDERING_MENU_SAVE,
                   wuss_MENU_ITEM_DASHED);
  WUSS_MENU_ITEM_MENU(task->menu_items, BORDERING_MENU_SIZE, "Tile size",
                      wuss_MENU_ITEM_DASHED, &task->size_menu);
  WUSS_MENU_ITEM_MENU(task->menu_items, BORDERING_MENU_CORNERS, "Corners",
                      wuss_MENU_ITEM_NONE, &task->corner_menu);
  WUSS_MENU_ITEM(task->menu_items, BORDERING_MENU_CONFIG, "Configuration",
                 wuss_MENU_ITEM_BORROWED_SUBMENU | wuss_MENU_ITEM_PRE_OPEN);
  WUSS_MENU_ITEM(task->menu_items, BORDERING_MENU_SWAP, "Swap images",
                 wuss_MENU_ITEM_DASHED);
  WUSS_MENU_ITEM_SHORTCUT(task->menu_items, BORDERING_MENU_RANDOMISE,
                          "Randomise", wuss_MENU_ITEM_NONE, "^R");
  WUSS_MENU_ITEM_SHORTCUT(task->menu_items, BORDERING_MENU_RESET, "Reset",
                          wuss_MENU_ITEM_NONE, "R");
  WUSS_MENU_TITLE(task->base.menu, "Bordering", task->menu_items,
                  BORDERING_MENU__LIMIT);

  rc = confdlg_create(&task->conf, &task->base, &bordering_conf,
                      &task->config);
  if (rc != result_OK)
    return rc;

  task->menu_items[BORDERING_MENU_CONFIG].window =
    wuss_dialogue_window(task->conf.dialogue);

  return result_OK;
}

/* ----------------------------------------------------------------------- */

static result_t bordering_redraw(bordering_task_t   *task,
                                 const wuss_event_t *event)
{
  const box_t *bounds;
  point_t      origin;

  if (task->sheet.base == NULL)
    return result_OK; /* the window opens just before the first sheet is set */

  bounds = event->data.redraw.bounds;
  origin = POINT(bounds->x0 - event->data.redraw.scroll.x,
                 bounds->y0 - event->data.redraw.scroll.y);
  if (task->alpha)
    task_draw_checks(event->data.redraw.scr, bounds, origin);

  return screen_copy_bitmap_dithered(event->data.redraw.scr, origin.x,
                                     origin.y, &task->sheet,
                                     task->dithering);
}

static result_t bordering_menu_select(bordering_task_t   *task,
                                      const wuss_event_t *event)
{
  const wuss_menu_t *menu;
  int                index;

  menu  = event->data.menu_select.menu;
  index = event->data.menu_select.index;

  /* display only: the sheet itself is unchanged */
  if (menu == &task->display.dithering)
  {
    task->dithering = displaymenu_select(&task->display,
                                         task->base.menu_handle, index);
    wuss_window_invalidate_visible(task->base.window);
    return result_OK;
  }

  if (menu == &task->size_menu)
  {
    task->side = bordering_sizes[index];
    return bordering_remake(task);
  }

  if (menu == &task->corner_menu)
  {
    task->corner = index;
    return bordering_remake(task);
  }

  if (menu == &task->base.menu && index == BORDERING_MENU_SWAP)
    return bordering_swap(task);

  if (menu == &task->base.menu && index == BORDERING_MENU_RANDOMISE)
  {
    task->seed++;
    return bordering_remake(task);
  }

  if (menu == &task->base.menu && index == BORDERING_MENU_RESET)
  {
    bordering_set_defaults(task);
    return bordering_remake(task);
  }

  return result_OK;
}

static result_t bordering_handle(wuss_window_t      *window,
                                 const wuss_event_t *event,
                                 void               *task_data)
{
  bordering_task_t *task;

  task = task_data;

  switch (event->kind)
  {
  case wuss_EVENT_REDRAW:
    return bordering_redraw(task, event);

  case wuss_EVENT_MOUSE:
    if (window != task->base.window ||
        event->data.mouse.action != wuss_MOUSE_DOWN)
      return result_OK;

    if (event->data.mouse.button & wuss_BUTTON_MENU)
    {
      bordering_menu_update(task);
      return wuss_menu_open_at_pointer(task->base.delegate, &task->base.menu,
                                       &task->base.menu_handle);
    }

    return wuss_drag_start_grab(task->base.window);

  case wuss_EVENT_MENU_SELECT:
    return bordering_menu_select(task, event);

  case wuss_EVENT_MESSAGE:
    if (task->base.window == NULL || window != task->base.window)
      return result_OK;
    return taskapp_window_data_load(task->base.wuss, task->base.delegate, task,
                                    (taskapp_data_load_fn_t) bordering_show,
                                    event->data.message);

  case wuss_EVENT_CLOSE_ADJUST:
    if (window != task->base.window)
      return result_OK;
    return task_close_adjust(task->base.wuss, task->base.delegate, window,
                             task->inner.path, event);

  case wuss_EVENT_QUIT:
    free(task->sheet.base);
    free(task->outer.bm.base);
    free(task->inner.bm.base);
    return confdlg_event(&task->conf, window, event);

  case wuss_EVENT_ICON:
  case wuss_EVENT_PRE_SHOW:
  case wuss_EVENT_CLOSE:
  case wuss_EVENT_RELAYOUT:
    return confdlg_event(&task->conf, window, event);

  case wuss_EVENT_KEY:
    return wuss_menu_dispatch_shortcut(task->base.delegate, &task->base.menu,
                                       event);

  default:
    return result_OK;
  }
}

const taskapp_desc_t bordering_desc =
{
  .name             = "Bordering",
  .purpose          = "Border tiles",
  .data_load        = (taskapp_data_load_fn_t) bordering_show,
  .flags            = taskapp_desc_FLAG_DROP_ONLY,
  .instance_size    = sizeof(bordering_task_t),
  .init             = (taskapp_init_fn_t) bordering_init,
  .handle           = bordering_handle,
  .save             = bordering_save,
  .bitmap           = bordering_bitmap,
  .data_load_bitmap = taskapp_take_bitmap,
  .take_image       = (taskapp_take_image_fn_t) bordering_take,
  .edits            = taskapp_image_types
};

result_t bordering_app_create(wuss_t *wuss)
{
  return taskapp_install(wuss, &bordering_desc);
}

#endif /* WUSS_APP */
