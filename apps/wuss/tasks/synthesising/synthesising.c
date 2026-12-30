/* wuss/tasks/synthesising/synthesising.c -- texture synthesis task */

#ifdef WUSS_APP

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef FORTIFY
#include "fortify/fortify.h"
#endif

#include "base/utils.h"
#include "framebuf/bitmap.h"
#include "framebuf/synth.h"
#include "geom/box.h"
#include "io/path.h"
#include "utils/rng.h"
#include "wuss/component/saveas.h"
#include "wuss/menu.h"
#include "wuss/window.h"

#include "../common/common.h"
#include "../common/displaymenu.h"

#include "../apps.h"
#include "../common/taskapp.h"

#define SYNTHESISING_MAX_NAME_LEN TASKAPP_IMAGE_NAME_MAX

/* A sample is reduced until its longer side is at most MAX_SAMPLE, but its
 * shorter side is not taken below MIN_SAMPLE */
#define SYNTHESISING_MAX_SAMPLE (256)
#define SYNTHESISING_MIN_SAMPLE (48)

/* Pixels compared for each candidate place, in one idle event.
 * ponytail: a fixed amount of work, a few ms on a desktop. Time the steps
 * instead if a slow machine stutters. */
#define SYNTHESISING_WORK (400000)

/* The window shows the texture repeated this many times each way, so that
 * any seam would show */
#define SYNTHESISING_REPEAT (2)

/* Main menu rows */
enum
{
  SYNTHESISING_MENU_DISPLAY,
  SYNTHESISING_MENU_RESET_ORIGIN,
  SYNTHESISING_MENU_SAVE,
  SYNTHESISING_MENU_SIZE,
  SYNTHESISING_MENU_RADIUS,
  SYNTHESISING_MENU_COHERENCE,
  SYNTHESISING_MENU_PASSES,
  SYNTHESISING_MENU_RANDOMISE,
  SYNTHESISING_MENU_RESET,
  SYNTHESISING_MENU__LIMIT
};

/* ----------------------------------------------------------------------- */

/* Powers of two, as synthesising_mouse wraps the origin by masking */
static const int synthesising_sizes[] = { 64, 128, 256, 512, 1024 };
static const char *const synthesising_size_names[] =
{
  "64 x 64", "128 x 128", "256 x 256", "512 x 512", "1024 x 1024"
};

static const int synthesising_radii[] = { 1, 2, 3, 4 };
static const char *const synthesising_radius_names[] =
{
  "3 x 3", "5 x 5", "7 x 7", "9 x 9"
};

static const int synthesising_coherences[] = { 0, 25, 50, 100 };
static const char *const synthesising_coherence_names[] =
{
  "None", "Low", "Medium", "High"
};

static const int synthesising_passes[] = { 1, 2, 4, 8, 16 };
static const char *const synthesising_pass_names[] =
{
  "1", "2", "4", "8", "16"
};

/* Window's task: an image dropped on its icon or window (DataLoad) is the
 * sample from which DPTLib's synth makes a texture that tiles. The work is
 * done a step at a time on idle events and the window shows it form, tiled.
 * A SELECT drag moves the tiles, a crosshair marking each tile's top-left.
 * MENU picks the settings, and every change starts again. Save writes one
 * tile as a PNG. */
typedef struct synthesising_task
{
  taskapp_instance_t base;
  bitmap_t           sample; /* owned base: rgbx8888 or rgba8888; NULL base
                              * until the first DataLoad */
  bitmap_t           result; /* owned base: the sample's format; NULL base
                              * until then */
  int                alpha;  /* nonzero: sample has transparent pixels, so the
                              * result needs a checkerboard behind it */
  synth_t           *synth;  /* owned; borrows sample and result. NULL once
                              * finished */

  int                side;   /* of the result, in pixels */
  synth_params_t     params;
  screen_dither_t    dithering; /* how the result is blitted to the screen */
  point_t            origin;   /* a tile's top-left, within one tile */
  point_t            grab;     /* pointer position at the last drag event */
  int                dragging; /* SELECT held: pointer moves drag origin */

  char               path[DPTLIB_MAXPATH]; /* the sample's file */
  char               name[SYNTHESISING_MAX_NAME_LEN]; /* its leafname, less
                                                       * the extension */

  wuss_menu_item_t   size_items[NELEMS(synthesising_sizes)];
  wuss_menu_t        size_menu;
  wuss_menu_item_t   radius_items[NELEMS(synthesising_radii)];
  wuss_menu_t        radius_menu;
  wuss_menu_item_t   coherence_items[NELEMS(synthesising_coherences)];
  wuss_menu_t        coherence_menu;
  wuss_menu_item_t   pass_items[NELEMS(synthesising_passes)];
  wuss_menu_t        pass_menu;
  displaymenu_t      display; /* "Display" submenu */
  wuss_menu_item_t   menu_items[SYNTHESISING_MENU__LIMIT];
}
synthesising_task_t;

/* ----------------------------------------------------------------------- */

/* The index of value in values, which holds it */
static int synthesising_index(const int *values, int value)
{
  int i;

  for (i = 0; values[i] != value; i++)
    ;

  return i;
}

/* Tick the current settings and shade Reset origin if there is nothing to
 * reset, whether or not the menu is open. */
static void synthesising_menu_update(synthesising_task_t *task)
{
  wuss_menu_handle_t handle;

  handle = task->base.menu_handle;

  wuss_menu_tick_exclusive_live(handle, &task->size_menu,
                                synthesising_index(synthesising_sizes,
                                                   task->side));
  wuss_menu_tick_exclusive_live(handle, &task->radius_menu,
                                synthesising_index(synthesising_radii,
                                                   task->params.radius));
  wuss_menu_tick_exclusive_live(handle, &task->coherence_menu,
                                synthesising_index(synthesising_coherences,
                                                   task->params.coherence));
  wuss_menu_tick_exclusive_live(handle, &task->pass_menu,
                                synthesising_index(synthesising_passes,
                                                   task->params.passes));
  wuss_menu_disable_item_live(handle, &task->base.menu,
                              SYNTHESISING_MENU_RESET_ORIGIN,
                              task->origin.x == 0 && task->origin.y == 0);
}

/* Redraw changed, a box of the result, in every tile on show. */
static void synthesising_invalidate(synthesising_task_t *task,
                                    const box_t         *changed)
{
  point_t scroll;
  box_t   content;
  int     x1, y1;
  int     x, y;
  box_t   box;

  wuss_window_get_scroll(task->base.window, &scroll);
  wuss_window_get_content_bounds(task->base.window, &content);
  x1 = scroll.x + content.x1 - content.x0;
  y1 = scroll.y + content.y1 - content.y0;

  /* in document coordinates; tiles scrolled out of view are clipped away */
  for (y = task->origin.y - task->side; y < y1; y += task->side)
    for (x = task->origin.x - task->side; x < x1; x += task->side)
    {
      box_translated(changed, x, y, &box);
      wuss_window_invalidate(task->base.window, &box);
    }
}

/* Do some of the work and show it. */
static void synthesising_step(synthesising_task_t *task, int npixels)
{
  box_t changed;

  if (task->synth == NULL || task->base.window == NULL)
    return;

  if (!synth_step(task->synth, npixels, &changed))
  {
    synth_destroy(task->synth);
    task->synth = NULL;
  }

  synthesising_invalidate(task, &changed);
}

/* Do the rest of the work, before the result leaves the task. */
static void synthesising_finish(synthesising_task_t *task)
{
  wuss_hourglass_on(task->base.wuss);
  while (task->synth != NULL && task->base.window != NULL)
    synthesising_step(task, SYNTHESISING_WORK);
  wuss_hourglass_off(task->base.wuss);
}

/* Start again with the current settings, first making a new result and fitting
 * the window to it if its size or format has changed. */
static result_t synthesising_restart(synthesising_task_t *task)
{
  result_t rc;
  size2d_t size;
  bitmap_t result;

  if (task->sample.base == NULL)
    return result_OK;

  /* the new tile may be smaller */
  task->origin.x &= task->side - 1;
  task->origin.y &= task->side - 1;

  synthesising_menu_update(task);

  synth_destroy(task->synth);
  task->synth = NULL;

  size = SIZE2D(task->side, task->side);
  if (task->result.base == NULL || task->result.size.w != size.w ||
      task->result.format != task->sample.format)
  {
    rc = bitmap_create(NULL, &result, size, task->sample.format, NULL);
    if (rc != result_OK)
      return rc;

    free(task->result.base);
    task->result = result;

    rc = task_window_fit(task->base.delegate, &task->base.window,
                         "Synthesising",
                         wuss_WINDOW_DEFAULT | wuss_WINDOW_FOCUSABLE,
                         wuss_NO_BACKDROP, /* the tiles cover it all */
                         SIZE2D(size.w * SYNTHESISING_REPEAT,
                                size.h * SYNTHESISING_REPEAT),
                         SIZE2D(0, 0));
    if (rc != result_OK)
      return rc;

    /* see synthesising_mouse */
    wuss_window_set_pointer(task->base.window, wuss_POINTER_SHAPE_GRAB);
  }

  rc = synth_create(NULL, &task->sample, &task->result, &task->params,
                    &task->synth);
  if (rc != result_OK)
    return rc;

  wuss_window_invalidate_visible(task->base.window);

  return result_OK;
}

/* A new seed. Shared by the menu row and its Ctrl-R shortcut. */
static result_t synthesising_randomise(synthesising_task_t *task)
{
  task->params.seed++;

  return synthesising_restart(task);
}

/* Replace *bm by a smaller copy if it is larger than a sample need be. */
static result_t synthesising_reduce(bitmap_t *bm)
{
  result_t  rc;
  int       shorter, longer;
  int       to;
  size2d_t  size;
  bitmap_t *reduced;

  shorter = MIN(bm->size.w, bm->size.h);
  longer  = MAX(bm->size.w, bm->size.h);
  if (longer <= SYNTHESISING_MAX_SAMPLE)
    return result_OK;

  /* the shorter side's new length sets the scale */
  to     = MAX(shorter * SYNTHESISING_MAX_SAMPLE / longer,
               MIN(shorter, SYNTHESISING_MIN_SAMPLE));
  size.w = (int) ((long long) bm->size.w * to / shorter);
  size.h = (int) ((long long) bm->size.h * to / shorter);

  rc = bitmap_resize(NULL, bm, size, bitmap_resample_BOX, 1, &reduced);
  if (rc != result_OK)
    return rc;

  free(bm->base);
  *bm = *reduced;
  free(reduced); /* its pixels are taken */

  return result_OK;
}

/* wuss_saveas_save_fn_t: opaque is the synthesising_task_t */
static result_t synthesising_save(const char *path, void *opaque)
{
  synthesising_task_t *task;

  task = opaque;
  if (task->result.base == NULL)
    return result_BAD_ARG;

  synthesising_finish(task);

  return bitmap_save_png(NULL, &task->result, path);
}

/* taskapp_desc_t::bitmap: instance is the synthesising_task_t */
static const bitmap_t *synthesising_bitmap(void *instance)
{
  synthesising_task_t *task;

  task = instance;
  if (task->result.base == NULL)
    return NULL;

  synthesising_finish(task);

  return &task->result;
}

/* Sample next, an rgbx8888 or rgba8888 bitmap whose pixels it takes, named
 * path and name */
static result_t synthesising_take(synthesising_task_t *task,
                                  const bitmap_t      *next,
                                  const char          *path,
                                  const char          *name)
{
  result_t rc;
  bitmap_t sample;
  char     leafname[SYNTHESISING_MAX_NAME_LEN + 16];

  sample = *next;

  /* must hold the largest neighbourhood */
  if (MIN(sample.size.w, sample.size.h) < 2 * synth_MAX_RADIUS + 1)
  {
    taskapp_report(task->base.wuss, "Synthesising",
                   "The image is too small to sample.");
    rc = result_BAD_ARG;
  }
  else
  {
    rc = synthesising_reduce(&sample);
  }
  if (rc != result_OK)
  {
    free(sample.base);
    return rc;
  }

  /* it borrows the old sample */
  synth_destroy(task->synth);
  task->synth = NULL;

  free(task->sample.base);
  task->sample = sample;
  task->alpha  = bitmap_has_transparency(&task->sample);

  strcpy(task->name, name);
  snprintf(leafname, sizeof(leafname), "%s-synth.png", task->name);
  wuss_saveas_set_leafname(task->base.saveas, leafname);

  rc = synthesising_restart(task);
  if (rc != result_OK)
    return rc;

  snprintf(task->path, sizeof(task->path), "%s", path);
  task_set_doc_title(task->base.window, path_leaf(path), "Synthesising", 0, 0);

  return result_OK;
}

/* Load the image at path and sample it. A load failure keeps the current
 * sample and is returned. */
static result_t synthesising_show(synthesising_task_t *task,
                                  const char          *path)
{
  result_t rc;
  char     name[SYNTHESISING_MAX_NAME_LEN];
  bitmap_t next;

  rc = task_image_load(path, name, sizeof(name), &next, "synthesising");
  if (rc != result_OK)
    return rc;

  return synthesising_take(task, &next, path, name);
}

/* ----------------------------------------------------------------------- */

/* Fill in a submenu of n plain rows. */
static void synthesising_submenu(wuss_menu_t       *menu,
                                 const char        *title,
                                 wuss_menu_item_t  *items,
                                 const char *const *names,
                                 int                n)
{
  int i;

  for (i = 0; i < n; i++)
    WUSS_MENU_ITEM(items, i, names[i], wuss_MENU_ITEM_NONE);
  WUSS_MENU_TITLE(*menu, title, items, n);
}

/* Put the settings as they start out, apart from the size and origin. */
static void synthesising_set_defaults(synthesising_task_t *task)
{
  task->params.radius    = 3;
  task->params.coherence = 25;
  task->params.passes    = 4;
  task->params.seed      = 1;
}

/* The window opens with the first sample. */
static result_t synthesising_init(synthesising_task_t *task)
{
  task->side      = 256;
  task->dithering = screen_DITHER_BLUE_NOISE;
  synthesising_set_defaults(task);

  synthesising_submenu(&task->size_menu, "Size", task->size_items,
                       synthesising_size_names, NELEMS(task->size_items));
  synthesising_submenu(&task->radius_menu, "Neighbourhood",
                       task->radius_items, synthesising_radius_names,
                       NELEMS(task->radius_items));
  synthesising_submenu(&task->coherence_menu, "Coherence",
                       task->coherence_items, synthesising_coherence_names,
                       NELEMS(task->coherence_items));
  synthesising_submenu(&task->pass_menu, "Passes", task->pass_items,
                       synthesising_pass_names, NELEMS(task->pass_items));

  displaymenu_init(&task->display, task->dithering);
  WUSS_MENU_ITEM_MENU(task->menu_items, SYNTHESISING_MENU_DISPLAY, "Display",
                      wuss_MENU_ITEM_NONE, &task->display.menu);
  WUSS_MENU_ITEM(task->menu_items, SYNTHESISING_MENU_RESET_ORIGIN,
                 "Reset origin", wuss_MENU_ITEM_DISABLED);
  taskapp_save_row(&task->base, task->menu_items, SYNTHESISING_MENU_SAVE,
                   wuss_MENU_ITEM_DASHED);
  WUSS_MENU_ITEM_MENU(task->menu_items, SYNTHESISING_MENU_SIZE, "Size",
                      wuss_MENU_ITEM_DASHED, &task->size_menu);
  WUSS_MENU_ITEM_MENU(task->menu_items, SYNTHESISING_MENU_RADIUS,
                      "Neighbourhood", wuss_MENU_ITEM_NONE,
                      &task->radius_menu);
  WUSS_MENU_ITEM_MENU(task->menu_items, SYNTHESISING_MENU_COHERENCE,
                      "Coherence", wuss_MENU_ITEM_NONE,
                      &task->coherence_menu);
  WUSS_MENU_ITEM_MENU(task->menu_items, SYNTHESISING_MENU_PASSES, "Passes",
                      wuss_MENU_ITEM_NONE, &task->pass_menu);
  WUSS_MENU_ITEM_SHORTCUT(task->menu_items, SYNTHESISING_MENU_RANDOMISE,
                          "Randomise", wuss_MENU_ITEM_DASHED, "^R");
  WUSS_MENU_ITEM_SHORTCUT(task->menu_items, SYNTHESISING_MENU_RESET, "Reset",
                          wuss_MENU_ITEM_NONE, "R");
  WUSS_MENU_TITLE(task->base.menu, "Synthesising", task->menu_items,
                  SYNTHESISING_MENU__LIMIT);

  return result_OK;
}

/* ----------------------------------------------------------------------- */

static result_t synthesising_redraw(synthesising_task_t *task,
                                    const wuss_event_t  *event)
{
  const box_t *bounds;
  const box_t *content;
  point_t      base;

  if (task->result.base == NULL)
    return result_OK; /* unreachable: the window opens with the first sample */

  bounds  = event->data.redraw.bounds;
  content = event->data.redraw.content;
  base    = POINT(bounds->x0 - event->data.redraw.scroll.x + task->origin.x,
                  bounds->y0 - event->data.redraw.scroll.y + task->origin.y);
  if (task->alpha)
    task_draw_checks(event->data.redraw.scr, content, base);

  return task_draw_tiles(event->data.redraw.scr, content, &task->result, base,
                         task->dithering);
}

/* MENU opens the menu and a SELECT drag moves the tile origin. */
static result_t synthesising_mouse(synthesising_task_t *task,
                                   const wuss_event_t  *event)
{
  point_t point;

  point = event->data.mouse.point;

  if (event->data.mouse.action == wuss_MOUSE_UP)
  {
    task->dragging = 0;
  }
  else if (event->data.mouse.action == wuss_MOUSE_DOWN)
  {
    if (event->data.mouse.button & wuss_BUTTON_MENU)
    {
      synthesising_menu_update(task);
      return wuss_menu_open_at_pointer(task->base.delegate, &task->base.menu,
                                       &task->base.menu_handle);
    }
    if (event->data.mouse.button & wuss_BUTTON_SELECT)
    {
      task->dragging = 1;
      task->grab     = point;
    }
  }
  else if (task->dragging) /* wuss_MOUSE_MOVE */
  {
    /* the side is a power of two, so masking wraps both signs */
    task->origin.x = (task->origin.x + point.x - task->grab.x) &
                     (task->side - 1);
    task->origin.y = (task->origin.y + point.y - task->grab.y) &
                     (task->side - 1);
    task->grab     = point;
    synthesising_menu_update(task);
    wuss_window_invalidate_visible(task->base.window);
  }

  return result_OK;
}

static result_t synthesising_menu_select(synthesising_task_t *task,
                                         const wuss_event_t  *event)
{
  const wuss_menu_t *menu;
  int                index;

  menu  = event->data.menu_select.menu;
  index = event->data.menu_select.index;

  /* display only: the texture itself is unchanged */
  if (menu == &task->display.dithering)
  {
    task->dithering = displaymenu_select(&task->display,
                                         task->base.menu_handle, index);
    wuss_window_invalidate_visible(task->base.window);
    return result_OK;
  }

  if (menu == &task->base.menu && index == SYNTHESISING_MENU_RESET_ORIGIN)
  {
    task->origin = POINT(0, 0);
    synthesising_menu_update(task);
    wuss_window_invalidate_visible(task->base.window);
    return result_OK;
  }

  if (menu == &task->base.menu && index == SYNTHESISING_MENU_RANDOMISE)
    return synthesising_randomise(task);

  if (menu == &task->base.menu && index == SYNTHESISING_MENU_RESET)
    synthesising_set_defaults(task);
  else if (menu == &task->size_menu)
    task->side = synthesising_sizes[index];
  else if (menu == &task->radius_menu)
    task->params.radius = synthesising_radii[index];
  else if (menu == &task->coherence_menu)
    task->params.coherence = synthesising_coherences[index];
  else if (menu == &task->pass_menu)
    task->params.passes = synthesising_passes[index];
  else
    return result_OK;

  return synthesising_restart(task); /* updates the ticks */
}

static result_t synthesising_handle(wuss_window_t      *window,
                                    const wuss_event_t *event,
                                    void               *task_data)
{
  synthesising_task_t *task;
  int                  across;

  task = task_data;

  switch (event->kind)
  {
  case wuss_EVENT_REDRAW:
    return synthesising_redraw(task, event);

  case wuss_EVENT_IDLE:
    across = 2 * task->params.radius + 1;
    synthesising_step(task, SYNTHESISING_WORK / (across * across));
    return result_OK;

  case wuss_EVENT_MOUSE:
    return synthesising_mouse(task, event);

  case wuss_EVENT_MENU_SELECT:
    return synthesising_menu_select(task, event);

  case wuss_EVENT_MESSAGE:
    if (task->base.window == NULL || window != task->base.window)
      return result_OK;
    return taskapp_window_data_load(task->base.wuss, task->base.delegate, task,
                                    (taskapp_data_load_fn_t) synthesising_show,
                                    event->data.message);

  case wuss_EVENT_CLOSE_ADJUST:
    if (window != task->base.window)
      return result_OK;
    return task_close_adjust(task->base.wuss, task->base.delegate, window,
                             task->path, event);

  case wuss_EVENT_QUIT:
    synth_destroy(task->synth);
    free(task->result.base);
    free(task->sample.base);
    return result_OK;

  case wuss_EVENT_KEY:
    return wuss_menu_dispatch_shortcut(task->base.delegate, &task->base.menu,
                                       event);

  default:
    return result_OK;
  }
}

const taskapp_desc_t synthesising_desc =
{
  .name             = "Synthesising",
  .purpose          = "Texture synthesis",
  .data_load        = (taskapp_data_load_fn_t) synthesising_show,
  .flags            = taskapp_desc_FLAG_DROP_ONLY,
  .instance_size    = sizeof(synthesising_task_t),
  .init             = (taskapp_init_fn_t) synthesising_init,
  .handle           = synthesising_handle,
  .save             = synthesising_save,
  .bitmap           = synthesising_bitmap,
  .data_load_bitmap = taskapp_take_bitmap,
  .take_image       = (taskapp_take_image_fn_t) synthesising_take,
  .edits            = taskapp_image_types
};

result_t synthesising_app_create(wuss_t *wuss)
{
  return taskapp_install(wuss, &synthesising_desc);
}

#endif /* WUSS_APP */
