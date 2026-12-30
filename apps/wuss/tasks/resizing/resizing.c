/* wuss/tasks/resizing/resizing.c -- image resizing task */

#ifdef WUSS_APP

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef FORTIFY
#include "fortify/fortify.h"
#endif

#include "base/debug.h"
#include "base/utils.h"
#include "framebuf/bitmap.h"
#include "io/path.h"
#include "wuss/component/saveas.h"
#include "wuss/component/scaleview.h"
#include "wuss/menu.h"
#include "wuss/window.h"

#include "../common/common.h"
#include "../common/displaymenu.h"

#include "../apps.h"
#include "../common/taskapp.h"

#define RESIZING_MAX_NAME_LEN TASKAPP_IMAGE_NAME_MAX
#define RESIZING_NSCALES      8  /* preset rows in the Scale submenu */
#define RESIZING_MAX_SIDE     16384 /* longest side to enlarge to: keeps the
                                     * result within 1GB */

/* Main menu rows */
enum
{
  RESIZING_MENU_DISPLAY,
  RESIZING_MENU_SAVE,
  RESIZING_MENU_METHOD,
  RESIZING_MENU_SCALE,
  RESIZING_MENU_LINEAR,
  RESIZING_MENU__LIMIT
};

/* Scale submenu rows after the presets */
enum
{
  RESIZING_SCALE_OTHER = RESIZING_NSCALES,
  RESIZING_SCALE_FIT_SCREEN,
  RESIZING_SCALE_FIT_WINDOW,
  RESIZING_SCALE__LIMIT
};

/* window's task: a PNG or JPEG dropped on its icon or window (DataLoad)
 * resampled by
 * bitmap_resize to the chosen scale. MENU picks the method and scale, and
 * every change resamples at once. Save writes the resized result as a
 * PNG. */
typedef struct resizing_task
{
  taskapp_instance_t base;
  bitmap_t           source;  /* owned base: rgbx8888 or rgba8888; NULL
                               * base until the first DataLoad */
  int                alpha;   /* nonzero: source has transparent pixels, so
                               * needs a checkerboard behind it */
  bitmap_t          *resized; /* owned; NULL if the last resize failed */

  bitmap_resample_t  method;
  int                scale;   /* percent the image is resized to */
  int                view;    /* percent the resized image is shown at */
  int                linear;  /* blend in linear light */
  screen_dither_t    dithering; /* how the image is blitted to the screen */

  char               path[DPTLIB_MAXPATH]; /* file shown; "" until the first
                               * DataLoad */
  char               name[RESIZING_MAX_NAME_LEN]; /* leafname of the shown
                               * image, less ".png" */

  wuss_menu_item_t   method_items[bitmap_resample__LIMIT];
  wuss_menu_t        method_menu;
  wuss_menu_item_t   scale_items[RESIZING_SCALE__LIMIT];
  wuss_menu_t        scale_menu;
  wuss_scaleview_t  *scaleview; /* borrowed: resizing_scaleview, the Scale
                                 * submenu's "Other" leaf */
  wuss_scaleview_t  *viewscale; /* borrowed: resizing_viewscale, "Display"'s
                                 * "Scale view" leaf */
  displaymenu_t       display; /* "Display" submenu */
  wuss_menu_item_t   menu_items[RESIZING_MENU__LIMIT];
}
resizing_task_t;

/* ----------------------------------------------------------------------- */

/* indexed by bitmap_resample_t */
static const char *const resizing_method_names[bitmap_resample__LIMIT] =
{
  "Nearest",
  "Bilinear",
  "Box",
  "B-spline",
  "Gaussian",
  "Hermite",
  "Mitchell",
  "Catmull-Rom",
  "Lanczos2",
  "Lanczos3"
};

static const int resizing_scales[RESIZING_NSCALES] =
{
  25, 50, 75, 100, 150, 200, 300, 400
};
static const char *const resizing_scale_names[RESIZING_NSCALES] =
{
  "25%", "50%", "75%", "100%", "150%", "200%", "300%", "400%"
};

/* ----------------------------------------------------------------------- */

static void resizing_free_resized(resizing_task_t *rt)
{
  bitmap_destroy(NULL, rt->resized);
  rt->resized = NULL;
}

/* one of each scale dialogue for every instance: "Scale image" resizes the
 * image, "Scale view" zooms the window's view of it */
static displaymenu_scale_t resizing_scaleview;
static displaymenu_scale_t resizing_viewscale;

/* Tick the current settings, whether or not the menu is open, and put the
 * scales in the dialogues if they act on rt. */
static void resizing_menu_update(resizing_task_t *rt)
{
  wuss_menu_handle_t handle;
  int                i;

  handle = rt->base.menu_handle;

  for (i = 0; i < RESIZING_NSCALES; i++)
    if (resizing_scales[i] == rt->scale)
      break;

  /* no preset matches: i is RESIZING_SCALE_OTHER */
  wuss_menu_tick_exclusive_live(handle, &rt->scale_menu, i);
  wuss_menu_tick_exclusive_live(handle, &rt->method_menu, (int) rt->method);
  wuss_menu_tick_item_live(handle, &rt->base.menu, RESIZING_MENU_LINEAR,
                           rt->linear);

  if (resizing_scaleview.owner == rt)
    (void) wuss_scaleview_set_percent(rt->scaleview, rt->scale);
  if (resizing_viewscale.owner == rt)
    (void) wuss_scaleview_set_percent(rt->viewscale, rt->view);
}

static void resizing_retitle(resizing_task_t *rt)
{
  task_set_doc_title(rt->base.window, path_leaf(rt->path), "Resizing", 0,
                     rt->view);
}

/* the image shown: the original if the last resize failed */
static const bitmap_t *resizing_shown(const resizing_task_t *rt)
{
  return rt->resized != NULL ? rt->resized : &rt->source;
}

/* Fit the window to the image shown at the view's scale. The window opens
 * with the first image, sized and placed for it. */
static result_t resizing_fit_window(resizing_task_t *rt)
{
  return task_window_fit(rt->base.delegate, &rt->base.window, "Resizing",
                         wuss_WINDOW_DEFAULT | wuss_WINDOW_FOCUSABLE |
                         wuss_WINDOW_GRAB_SCROLL,
                         wuss_NO_BACKDROP, /* the image covers it all */
                         displaymenu_scaled_size(resizing_shown(rt)->size,
                                                 rt->view),
                         SIZE2D(0, 0));
}

/* Resample the source to the chosen scale, first reducing the scale if the
 * result would be too big, and fit the window to it. On failure the window
 * shows the original instead. */
static result_t resizing_apply(resizing_task_t *rt)
{
  result_t  rc;
  int       limit;
  size2d_t  size;
  bitmap_t *out;

  if (rt->source.base == NULL)
    return result_OK;

  /* never forces a source that is itself over the limit below 100% */
  limit     = RESIZING_MAX_SIDE * 100 /
              MAX(rt->source.size.w, rt->source.size.h);
  limit     = MAX(limit, 100);
  rt->scale = MIN(rt->scale, limit);
  resizing_menu_update(rt);

  size.w = MAX(1, rt->source.size.w * rt->scale / 100);
  size.h = MAX(1, rt->source.size.h * rt->scale / 100);

  wuss_hourglass_on(rt->base.wuss);
  rc = bitmap_resize(NULL, &rt->source, size, rt->method, rt->linear, &out);
  wuss_hourglass_off(rt->base.wuss);

  resizing_free_resized(rt);
  if (rc == result_OK)
    rt->resized = out;
  else
    logf_warning("resizing: resize failed (rc=0x%X)", rc);

  rc = resizing_fit_window(rt);
  if (rc != result_OK)
    return rc;

  wuss_window_invalidate_visible(rt->base.window);

  return result_OK;
}

/* Resize the image to fit the screen (to_screen non-zero) or the window as
 * it is now, showing it at 100% so that it does fit. */
static result_t resizing_fit(resizing_task_t *rt, int to_screen)
{
  result_t rc;

  rt->scale = displaymenu_fit_percent(rt->base.window, to_screen,
                                      rt->source.size);
  rt->view  = 100;
  resizing_retitle(rt);
  rc = resizing_apply(rt);
  if (rc == result_OK && to_screen)
    (void) wuss_window_place(rt->base.window, &displaymenu_fit_place);

  return rc;
}

/* The "Scale image" dialogue's choice. Resizes the image itself, where
 * resizing_zoom scales only the view of it. */
static result_t resizing_scale(resizing_task_t *rt, int percent)
{
  rt->scale = percent;

  return resizing_apply(rt);
}

/* Set the view's scale to percent, clamped, refitting the window. The resized
 * image is unchanged. */
static result_t resizing_zoom(resizing_task_t *rt, int percent)
{
  result_t             rc;
  displaymenu_anchor_t anchor;

  if (rt->base.window == NULL)
    return result_OK;

  anchor   = displaymenu_anchor_get(rt->base.wuss, rt->base.window,
                                    POINT(0, 0), rt->view);
  rt->view = CLAMP(percent, wuss_SCALEVIEW_MIN, wuss_SCALEVIEW_MAX);
  resizing_retitle(rt);
  resizing_menu_update(rt);

  rc = resizing_fit_window(rt);
  displaymenu_anchor_restore(&anchor, rt->base.window, POINT(0, 0), rt->view);

  return rc;
}

/* Fit the view to the screen (to_screen non-zero) or to the window. */
static result_t resizing_fit_view(resizing_task_t *rt, int to_screen)
{
  result_t rc;
  int      percent;

  percent = displaymenu_fit_percent(rt->base.window, to_screen,
                                    resizing_shown(rt)->size);
  rc = resizing_zoom(rt, percent);
  if (rc == result_OK && to_screen)
    (void) wuss_window_place(rt->base.window, &displaymenu_fit_place);

  return rc;
}

/* wuss_saveas_save_fn_t: opaque is the resizing_task_t */
static result_t resizing_saveas_save(const char *path, void *opaque)
{
  resizing_task_t *rt;

  rt = opaque;
  if (rt->resized == NULL)
    return result_BAD_ARG; /* the last resize failed; nothing to save */

  return bitmap_save_png(NULL, rt->resized, path);
}

/* Seed Save As with "<image>-resized.png". */
static void resizing_saveas_name(resizing_task_t *rt)
{
  char leafname[RESIZING_MAX_NAME_LEN + 16];

  snprintf(leafname, sizeof(leafname), "%s-resized.png", rt->name);
  wuss_saveas_set_leafname(rt->base.saveas, leafname);
}

/* Resize next, an rgba8888 bitmap whose pixels it takes, named path and
 * name */
static result_t resizing_take(resizing_task_t *rt,
                              const bitmap_t  *next,
                              const char      *path,
                              const char      *name)
{
  result_t rc;

  free(rt->source.base);
  rt->source = *next;
  rt->alpha  = bitmap_has_transparency(&rt->source);
  strcpy(rt->name, name);
  resizing_saveas_name(rt);

  rc = resizing_apply(rt);
  if (rc != result_OK)
    return rc;

  snprintf(rt->path, sizeof(rt->path), "%s", path);
  resizing_retitle(rt);
  return result_OK;
}

/* Load the PNG or JPEG at path and resize it. A load failure keeps the
 * current image and is returned. */
static result_t resizing_show(resizing_task_t *rt, const char *path)
{
  result_t rc;
  char     name[RESIZING_MAX_NAME_LEN];
  bitmap_t next;

  rc = task_image_load(path, name, sizeof(name), &next, "resizing");
  if (rc != result_OK)
    return rc;

  return resizing_take(rt, &next, path, name);
}

/* taskapp_desc_t::bitmap: instance is the resizing_task_t */
static const bitmap_t *resizing_bitmap(void *instance)
{
  return ((resizing_task_t *) instance)->resized;
}

/* ----------------------------------------------------------------------- */

/* The window opens with the first image. */
static result_t resizing_init(resizing_task_t *task)
{
  result_t       rc;
  wuss_window_t *dialogue;
  int            i;

  task->method    = bitmap_resample_LANCZOS3;
  task->scale     = 100;
  task->view      = 100;
  task->linear    = 1;
  task->dithering = screen_DITHER_BLUE_NOISE;

  rc = displaymenu_scale_get(&resizing_scaleview, task->base.wuss,
                             (displaymenu_scale_fn_t) resizing_scale,
                             &task->scaleview);
  if (rc != result_OK)
    return rc;

  rc = displaymenu_scale_get(&resizing_viewscale, task->base.wuss,
                             (displaymenu_scale_fn_t) resizing_zoom,
                             &task->viewscale);
  if (rc != result_OK)
    return rc;

  dialogue = wuss_scaleview_window(task->scaleview);
  wuss_window_set_title(dialogue, "Scale image");

  for (i = 0; i < bitmap_resample__LIMIT; i++)
    WUSS_MENU_ITEM(task->method_items, i, resizing_method_names[i],
                   wuss_MENU_ITEM_NONE);
  WUSS_MENU_TITLE(task->method_menu, "Method", task->method_items,
                  bitmap_resample__LIMIT);

  for (i = 0; i < RESIZING_NSCALES; i++)
    WUSS_MENU_ITEM(task->scale_items, i, resizing_scale_names[i],
                   wuss_MENU_ITEM_NONE);
  WUSS_MENU_ITEM_WINDOW(task->scale_items, RESIZING_SCALE_OTHER, "Other",
                        wuss_MENU_ITEM_DASHED | wuss_MENU_ITEM_PRE_OPEN,
                        dialogue);
  WUSS_MENU_ITEM(task->scale_items, RESIZING_SCALE_FIT_SCREEN,
                 "Fit to screen", wuss_MENU_ITEM_DASHED);
  WUSS_MENU_ITEM(task->scale_items, RESIZING_SCALE_FIT_WINDOW,
                 "Fit to window", wuss_MENU_ITEM_NONE);
  WUSS_MENU_TITLE(task->scale_menu, "Scale", task->scale_items,
                  NELEMS(task->scale_items));

  displaymenu_init(&task->display, task->dithering);
  displaymenu_add_scale(&task->display,
                        wuss_scaleview_window(task->viewscale));
  WUSS_MENU_ITEM_MENU(task->menu_items, RESIZING_MENU_DISPLAY, "Display",
                      wuss_MENU_ITEM_NONE, &task->display.menu);
  taskapp_save_row(&task->base, task->menu_items, RESIZING_MENU_SAVE,
                   wuss_MENU_ITEM_DASHED);
  WUSS_MENU_ITEM_MENU(task->menu_items, RESIZING_MENU_METHOD, "Method",
                      wuss_MENU_ITEM_DASHED, &task->method_menu);
  WUSS_MENU_ITEM_MENU(task->menu_items, RESIZING_MENU_SCALE, "Scale",
                      wuss_MENU_ITEM_NONE, &task->scale_menu);
  WUSS_MENU_ITEM(task->menu_items, RESIZING_MENU_LINEAR, "Linear light",
                 wuss_MENU_ITEM_NONE);
  WUSS_MENU_TITLE(task->base.menu, "Resizing", task->menu_items,
                  RESIZING_MENU__LIMIT);

  return result_OK;
}

/* ----------------------------------------------------------------------- */

static result_t resizing_redraw(resizing_task_t    *rt,
                                const wuss_event_t *event)
{
  const box_t *bounds;
  point_t      origin;

  bounds = event->data.redraw.bounds;
  if (rt->source.base == NULL)
    return result_OK; /* unreachable: the window opens with the first image */

  origin = POINT(bounds->x0 - event->data.redraw.scroll.x,
                 bounds->y0 - event->data.redraw.scroll.y);
  if (rt->alpha)
    task_draw_checks(event->data.redraw.scr, bounds, origin);

  return displaymenu_draw(event->data.redraw.scr, origin.x, origin.y,
                          resizing_shown(rt), rt->view, rt->dithering);
}

static result_t resizing_menu_open(resizing_task_t *rt)
{
  resizing_scaleview.owner = rt;
  resizing_viewscale.owner = rt;
  resizing_menu_update(rt);

  return wuss_menu_open_at_pointer(rt->base.delegate, &rt->base.menu,
                                   &rt->base.menu_handle);
}

static result_t resizing_menu_select(resizing_task_t    *rt,
                                     const wuss_event_t *event)
{
  const wuss_menu_t *menu;
  int                index;

  menu  = event->data.menu_select.menu;
  index = event->data.menu_select.index;

  /* display only: the resize itself is unchanged */
  if (menu == &rt->display.dithering)
  {
    rt->dithering = displaymenu_select(&rt->display, rt->base.menu_handle,
                                       index);
    wuss_window_invalidate_visible(rt->base.window);
    return result_OK;
  }

  if (menu == &rt->display.menu)
  {
    if (index == DISPLAYMENU_FIT_SCREEN)
      return resizing_fit_view(rt, 1);
    if (index == DISPLAYMENU_FIT_WINDOW)
      return resizing_fit_view(rt, 0);
    return result_OK;
  }

  if (menu == &rt->method_menu)
    rt->method = (bitmap_resample_t) index;
  else if (menu == &rt->scale_menu && index < RESIZING_NSCALES)
    rt->scale = resizing_scales[index];
  else if (menu == &rt->scale_menu && index == RESIZING_SCALE_FIT_SCREEN)
    return resizing_fit(rt, 1);
  else if (menu == &rt->scale_menu && index == RESIZING_SCALE_FIT_WINDOW)
    return resizing_fit(rt, 0);
  else if (menu == &rt->base.menu && index == RESIZING_MENU_LINEAR)
    rt->linear = !rt->linear;
  else
    return result_OK;

  return resizing_apply(rt); /* updates the ticks */
}

static result_t resizing_handle(wuss_window_t      *window,
                                const wuss_event_t *event,
                                void               *task_data)
{
  result_t         rc;
  resizing_task_t *rt;
  int              percent;

  rt = task_data;

  switch (event->kind)
  {
  case wuss_EVENT_REDRAW:
    return resizing_redraw(rt, event);

  case wuss_EVENT_MOUSE:
    if (event->data.mouse.action != wuss_MOUSE_DOWN)
      return result_OK;

    if (event->data.mouse.button & wuss_BUTTON_MENU)
      return resizing_menu_open(rt);

    return wuss_drag_start_grab(rt->base.window);

  case wuss_EVENT_MENU_SELECT:
    return resizing_menu_select(rt, event);

  case wuss_EVENT_MESSAGE:
    if (rt->base.window == NULL || window != rt->base.window)
      return result_OK;
    return taskapp_window_data_load(rt->base.wuss, rt->base.delegate, rt,
                                    (taskapp_data_load_fn_t) resizing_show,
                                    event->data.message);

  case wuss_EVENT_CLOSE_ADJUST:
    if (window != rt->base.window)
      return result_OK;
    return task_close_adjust(rt->base.wuss, rt->base.delegate, window, rt->path,
                             event);

  case wuss_EVENT_QUIT:
    displaymenu_scale_put(&resizing_scaleview, rt, &rt->scaleview);
    displaymenu_scale_put(&resizing_viewscale, rt, &rt->viewscale);
    resizing_free_resized(rt);
    free(rt->source.base);
    return result_OK;

  case wuss_EVENT_SCROLL:
    if (window != rt->base.window)
      return result_OK;
    percent = displaymenu_zoom_wheel(event, rt->view);
    return percent > 0 ? resizing_zoom(rt, percent) : result_OK;

  case wuss_EVENT_KEY:
    if (!task_key_is_plain(rt->base.delegate, &rt->base.menu, event, &rc))
      return rc;
    percent = displaymenu_zoom_key(event->data.key.code,
                                   event->data.key.modifiers, rt->view);
    if (window != rt->base.window || percent == 0)
      return result_WUSS_KEY_UNCLAIMED;
    return resizing_zoom(rt, percent);

  default:
    return result_OK;
  }
}

const taskapp_desc_t resizing_desc =
{
  .name          = "Resizing",
  .purpose       = "Image resizing",
  .data_load     = (taskapp_data_load_fn_t) resizing_show,
  .flags         = taskapp_desc_FLAG_DROP_ONLY,
  .instance_size = sizeof(resizing_task_t),
  .init          = (taskapp_init_fn_t) resizing_init,
  .handle        = resizing_handle,
  .save          = resizing_saveas_save,
  .bitmap        = resizing_bitmap,
  .data_load_bitmap = taskapp_take_bitmap,
  .take_image    = (taskapp_take_image_fn_t) resizing_take,
  .edits         = taskapp_image_types
};

result_t resizing_app_create(wuss_t *wuss)
{
  return taskapp_install(wuss, &resizing_desc);
}

#endif /* WUSS_APP */
