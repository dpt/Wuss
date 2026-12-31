/* wuss/tasks/effecting/effecting.c -- bitmap effects task */

#ifdef WUSS_APP

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef FORTIFY
#include "fortify/fortify.h"
#endif

#include "base/debug.h"
#include "base/utils.h"
#include "io/path.h"
#include "wuss/menu.h"

#include "effecting.h"
#include "../common/taskapp.h"
#include "../common/common.h"

/* ----------------------------------------------------------------------- */

static void effecting_update(effecting_task_t *ec, int rechain)
{
  result_t rc;

  if (ec->source.base == NULL)
    return;

  rc = effectstack_run(&ec->stack, &ec->source, maskedit_mask(&ec->mask),
                       rechain);
  if (rc != result_OK)
    logf_warning("effecting: cannot apply effects (rc=0x%X)", rc);

  ec->flags &= ~effecting_FLAG_SHOW_ORIGINAL;
  wuss_window_invalidate_visible(ec->base.window);
  histview_update(&ec->histogram, &ec->stack.result);
}

static void effecting_menu_update(effecting_task_t *ec)
{
  wuss_menu_handle_t h;

  h = ec->base.menu_handle;
  wuss_menu_tick_item_live(h, &ec->mask_menu, EFFECTING_MASK_EDIT,
                           maskedit_editing(&ec->mask));
  wuss_menu_disable_item_live(h, &ec->mask_menu, EFFECTING_MASK_SAVE,
                              maskedit_mask(&ec->mask) == NULL);
  wuss_menu_disable_item_live(h, &ec->mask_menu, EFFECTING_MASK_CLEAR,
                              maskedit_mask(&ec->mask) == NULL);
  wuss_menu_disable_item_live(h, &ec->base.menu, EFFECTING_MENU_UNDO,
                              !effectstack_can_undo(&ec->stack));
  wuss_menu_disable_item_live(h, &ec->base.menu, EFFECTING_MENU_MUTATE,
                              !effectstack_can_mutate(&ec->stack));
  wuss_menu_disable_item_live(h, &ec->base.menu, EFFECTING_MENU_RESET,
                              ec->stack.nelements == 0);
}

/* set or clear an effecting_FLAG_* */
static void effecting_set_flag(effecting_task_t *ec,
                               unsigned int      flag,
                               bool              on)
{
  if (on)
    ec->flags |= flag;
  else
    ec->flags &= ~flag;
}

/* taskapp_desc_t::modified: instance is the effecting_task_t */
static bool effecting_modified(void *instance)
{
  return (((effecting_task_t *) instance)->flags &
          effecting_FLAG_MODIFIED) != 0;
}

/* title the image window for its document, starred while modified */
static void effecting_title(effecting_task_t *ec)
{
  const char *path;

  if (ec->base.window == NULL)
    return;

  path = ec->base.path[0] != '\0' ? ec->base.path : ec->path;
  task_set_doc_title(ec->base.window, path_leaf(path), "Effecting",
                     effecting_modified(ec), ec->scale);
}

/* The stack or mask changed: the result has unsaved changes, unless the stack
 * is empty and so gives back the image as loaded or saved. */
static void effecting_touch(effecting_task_t *ec)
{
  bool modified;

  modified = ec->stack.nelements > 0 ||
             !(ec->flags & effecting_FLAG_EMPTY_CLEAN);
  if (modified == effecting_modified(ec))
    return;

  effecting_set_flag(ec, effecting_FLAG_MODIFIED, modified);
  effecting_title(ec);
}

/* maskedit_changed_fn_t: re-apply through the new mask. opaque is the
 * effecting_task_t */
static void effecting_mask_changed(void *opaque)
{
  effecting_task_t *ec;
  bool              editing;

  ec = opaque;

  effecting_update(ec, 0);
  effecting_menu_update(ec);

  /* showing or hiding the toolbars changes no mask */
  editing = maskedit_editing(&ec->mask);
  if (editing == ((ec->flags & effecting_FLAG_MASK_EDITING) != 0))
    effecting_touch(ec);
  effecting_set_flag(ec, effecting_FLAG_MASK_EDITING, editing);
}

/* effectstack_changed_fn_t: opaque is the effecting_task_t */
static void effecting_changed(void *opaque, int rechain)
{
  effecting_task_t *ec;

  ec = opaque;

  effecting_update(ec, rechain);
  effecting_menu_update(ec);
  effecting_touch(ec);
}

/* effectstack_apply_fn_t: makes the result the new source and empties the
 * stack. opaque is the effecting_task_t */
static void effecting_apply(void *opaque)
{
  effecting_task_t *ec;

  ec = opaque;

  if (ec->source.base == NULL || ec->stack.result.base == NULL)
    return;

  memcpy(ec->source.base, ec->stack.result.base,
         (size_t) ec->source.rowbytes * ec->source.size.h);

  /* the result stays the same, so it is as saved, or not, as before */
  effecting_set_flag(ec, effecting_FLAG_EMPTY_CLEAN, !effecting_modified(ec));
  effectstack_reset(&ec->stack);

  /* undo would run the old stack over its own result */
  effectstack_forget(&ec->stack);
  effecting_menu_update(ec);
}

/* ----- files ----- */

/* wuss_saveas_save_fn_t: opaque is the effecting_task_t */
static result_t effecting_saveas_save(const char *path, void *opaque)
{
  result_t          rc;
  effecting_task_t *ec;

  ec = opaque;
  if (ec->stack.result.base == NULL)
    return result_BAD_ARG; /* nothing loaded yet; nothing to save */

  rc = bitmap_save_png(NULL, &ec->stack.result, path);
  if (rc != result_OK || wuss_saveas_is_unsafe(ec->base.saveas))
    return rc;

  taskapp_set_path(&ec->base, path);
  effecting_set_flag(ec, effecting_FLAG_MODIFIED, false);
  effecting_set_flag(ec, effecting_FLAG_EMPTY_CLEAN,
                     ec->stack.nelements == 0);
  effecting_title(ec);

  return result_OK;
}

/* Seed Save As with "<image>-effects.png". */
static void effecting_saveas_name(effecting_task_t *ec)
{
  char leafname[EFFECTING_MAX_NAME_LEN + 16];

  snprintf(leafname, sizeof(leafname), "%s-effects.png", ec->name);
  wuss_saveas_set_leafname(ec->base.saveas, leafname);
}

/* Fit the image window to the image at the current scale, first opening it if
 * it is not open yet. */
static result_t effecting_fit(effecting_task_t *ec)
{
  return task_window_fit(ec->base.delegate, &ec->base.window, "Effecting",
                         wuss_WINDOW_DEFAULT | wuss_WINDOW_FOCUSABLE,
                         wuss_NO_BACKDROP, /* the image covers it all */
                         maskedit_fit(&ec->mask,
                                      displaymenu_scaled_size(ec->source.size,
                                                              ec->scale)),
                         SIZE2D(32, 32));
}

/* one "Scale view" dialogue for every instance */
static displaymenu_scale_t effecting_scaleview;

/* Set the view's scale to percent, clamped, refitting the window. */
static result_t effecting_scale(effecting_task_t *ec, int percent)
{
  result_t             rc;
  displaymenu_anchor_t anchor;

  if (ec->base.window == NULL)
    return result_OK;

  anchor    = displaymenu_anchor_get(ec->base.wuss, ec->base.window,
                                     POINT(0, 0), ec->scale);
  ec->scale = CLAMP(percent, wuss_SCALEVIEW_MIN, wuss_SCALEVIEW_MAX);
  effecting_title(ec);
  if (ec == effecting_scaleview.owner)
    (void) wuss_scaleview_set_percent(ec->scaleview, ec->scale);

  rc = effecting_fit(ec);
  displaymenu_anchor_restore(&anchor, ec->base.window, POINT(0, 0),
                             ec->scale);

  return rc;
}

/* Fit the view to the screen (to_screen non-zero) or to the window. */
static result_t effecting_fit_view(effecting_task_t *ec, int to_screen)
{
  result_t rc;
  int      percent;

  if (ec->base.window == NULL)
    return result_OK;

  percent = displaymenu_fit_percent(ec->base.window, to_screen,
                                    ec->source.size);
  rc = effecting_scale(ec, percent);
  if (rc == result_OK && to_screen)
    (void) wuss_window_place(ec->base.window, &displaymenu_fit_place);

  return rc;
}

/* Re-apply to next, an rgba8888 bitmap whose pixels it takes, named path and
 * name, resizing the window to fit. The image and list windows open with the
 * first image, sized and placed for it. */
static result_t effecting_take(effecting_task_t *ec,
                               const bitmap_t   *next,
                               const char       *path,
                               const char       *name)
{
  result_t rc;
  int      opening;

  free(ec->source.base);
  ec->source = *next;
  strcpy(ec->name, name);
  snprintf(ec->path, sizeof(ec->path), "%s", path);
  ec->base.path[0] = '\0'; /* the result has no file yet */
  effecting_set_flag(ec, effecting_FLAG_EMPTY_CLEAN, true);
  effecting_set_flag(ec, effecting_FLAG_MODIFIED,
                     ec->stack.nelements > 0); /* the stack stays */
  effecting_saveas_name(ec);
  maskedit_reset(&ec->mask, ec->source.size); /* a mask is for one image */
  effecting_menu_update(ec);

  rc = effectstack_run(&ec->stack, &ec->source, NULL, 1);
  if (rc != result_OK)
    return rc;

  histview_update(&ec->histogram, &ec->stack.result);

  opening = ec->base.window == NULL;
  rc = effecting_fit(ec);
  if (rc != result_OK)
    return rc;

  effecting_title(ec);
  wuss_window_invalidate_visible(ec->base.window);
  if (opening)
    return effectstack_open(&ec->stack, ec->base.window);

  return result_OK;
}

/* Load the PNG or JPEG at path and re-apply, as effecting_take. A load
 * failure keeps the current image and is returned. */
static result_t effecting_show(effecting_task_t *ec, const char *path)
{
  result_t rc;
  char     name[EFFECTING_MAX_NAME_LEN];
  bitmap_t next;

  rc = task_image_load(path, name, sizeof(name), &next, "effecting");
  if (rc != result_OK)
    return rc;

  return effecting_take(ec, &next, path, name);
}

/* taskapp_desc_t::bitmap: instance is the effecting_task_t */
static const bitmap_t *effecting_bitmap(void *instance)
{
  effecting_task_t *ec;

  ec = instance;

  return ec->stack.result.base != NULL ? &ec->stack.result : NULL;
}

/* ----------------------------------------------------------------------- */

/* Builds the static menus; the flags are set per open. */
static void effecting_build_menus(effecting_task_t *task)
{
  displaymenu_init(&task->display, task->dithering);
  displaymenu_add_scale(&task->display,
                        wuss_scaleview_window(task->scaleview));

  taskapp_save_row(&task->base, task->menu_items, EFFECTING_MENU_SAVE, 0);
  WUSS_MENU_ITEM_SHORTCUT(task->menu_items, EFFECTING_MENU_UNDO, "Undo",
                          wuss_MENU_ITEM_DASHED, "F8");
  WUSS_MENU_ITEM(task->menu_items, EFFECTING_MENU_HISTOGRAM, "Histogram",
                 wuss_MENU_ITEM_DASHED);
  WUSS_MENU_ITEM_MENU(task->menu_items, EFFECTING_MENU_DISPLAY, "Display",
                      wuss_MENU_ITEM_BORROWED_SUBMENU, &task->display.menu);

  WUSS_MENU_ITEM_SHORTCUT(task->mask_items, EFFECTING_MASK_EDIT, "Edit mask",
                          0, "T");
  WUSS_MENU_ITEM(task->mask_items, EFFECTING_MASK_SAVE, "Save mask", 0);
  wuss_saveas_attach(maskedit_saveas(&task->mask),
                     &task->mask_items[EFFECTING_MASK_SAVE]);
  WUSS_MENU_ITEM(task->mask_items, EFFECTING_MASK_CLEAR, "Clear mask", 0);
  WUSS_MENU_TITLE(task->mask_menu, "Mask", task->mask_items,
                  NELEMS(task->mask_items));
  WUSS_MENU_ITEM_MENU(task->menu_items, EFFECTING_MENU_MASK, "Mask", 0,
                      &task->mask_menu);

  WUSS_MENU_ITEM_SHORTCUT(task->menu_items, EFFECTING_MENU_MUTATE, "Mutate",
                          wuss_MENU_ITEM_DASHED, "M");
  WUSS_MENU_ITEM_SHORTCUT(task->menu_items, EFFECTING_MENU_RANDOMISE,
                          "Randomise", 0, "^R");
  WUSS_MENU_ITEM_SHORTCUT(task->menu_items, EFFECTING_MENU_RESET, "Reset", 0,
                          "R");

  WUSS_MENU_TITLE(task->base.menu, "Effecting", task->menu_items,
                  NELEMS(task->menu_items));
}

static result_t effecting_init(effecting_task_t *task)
{
  result_t rc;
  wuss_t  *wuss;

  wuss = task->base.wuss;

  task->dithering = screen_DITHER_BLUE_NOISE;
  task->scale     = 100;

  rc = effectstack_init(&task->stack, &task->base, effecting_changed,
                        effecting_apply, task);
  if (rc != result_OK)
    return rc;

  histview_init(&task->histogram, &task->base);

  rc = maskedit_init(&task->mask, &task->base, effecting_mask_changed, task);
  if (rc != result_OK)
    return rc;

  rc = displaymenu_scale_get(&effecting_scaleview, wuss,
                             (displaymenu_scale_fn_t) effecting_scale,
                             &task->scaleview);
  if (rc != result_OK)
    return rc;

  effecting_build_menus(task);

  return result_OK;
}

static void effecting_quit(effecting_task_t *task)
{
  effectstack_destroy(&task->stack);
  maskedit_destroy(&task->mask);
  displaymenu_scale_put(&effecting_scaleview, task, &task->scaleview);
  free(task->source.base);
}

/* ----------------------------------------------------------------------- */

static result_t effecting_redraw(const wuss_event_t *event, void *task_data)
{
  result_t          rc;
  effecting_task_t *ec;
  screen_t         *scr;
  const box_t      *bounds;
  const bitmap_t   *bm;
  int               x, y;

  ec = task_data;

  scr    = event->data.redraw.scr;
  bounds = event->data.redraw.bounds;
  if (ec->source.base == NULL)
    return result_OK; /* unreachable: the window opens with the first image */

  bm = (ec->flags & effecting_FLAG_SHOW_ORIGINAL) ? &ec->source :
                                                    &ec->stack.result;
  x  = bounds->x0 - event->data.redraw.scroll.x;
  y  = bounds->y0 - event->data.redraw.scroll.y;

  rc = displaymenu_draw(scr, x, y, bm, ec->scale, ec->dithering);
  if (rc != result_OK || !maskedit_editing(&ec->mask))
    return rc;

  return maskedit_draw(&ec->mask, scr, x, y, ec->scale);
}

static result_t effecting_open_menu(effecting_task_t *ec)
{
  result_t rc;

  rc = wuss_scaleview_set_percent(ec->scaleview, ec->scale);
  if (rc != result_OK)
    return rc;
  effecting_scaleview.owner = ec;
  effecting_menu_update(ec);

  return wuss_menu_open_at_pointer(ec->base.delegate, &ec->base.menu,
                                   &ec->base.menu_handle);
}

static result_t effecting_menu_select(effecting_task_t   *ec,
                                      const wuss_event_t *event)
{
  const wuss_menu_t *menu;
  int                index;

  menu  = event->data.menu_select.menu;
  index = event->data.menu_select.index;

  if (menu == &ec->display.dithering)
  {
    ec->dithering = displaymenu_select(&ec->display, ec->base.menu_handle,
                                       index);
    wuss_window_invalidate_visible(ec->base.window);
    return result_OK;
  }

  if (menu == &ec->display.menu)
  {
    if (index == DISPLAYMENU_FIT_SCREEN)
      return effecting_fit_view(ec, 1);
    if (index == DISPLAYMENU_FIT_WINDOW)
      return effecting_fit_view(ec, 0);
    return result_OK;
  }

  if (menu == &ec->base.menu)
  {
    if (ec->base.window == NULL)
      return result_OK;

    switch (index)
    {
    case EFFECTING_MENU_UNDO:
      effectstack_undo(&ec->stack);
      return result_OK;

    case EFFECTING_MENU_HISTOGRAM:
      return histview_open(&ec->histogram, ec->base.window,
                           &ec->stack.result);

    case EFFECTING_MENU_MUTATE:
      effectstack_mutate(&ec->stack);
      return result_OK;

    case EFFECTING_MENU_RANDOMISE:
      return effectstack_randomise(&ec->stack);

    case EFFECTING_MENU_RESET:
      effectstack_reset(&ec->stack);
      return result_OK;

    default:
      return result_OK;
    }
  }

  if (menu == &ec->mask_menu && index == EFFECTING_MASK_EDIT &&
      ec->base.window != NULL)
    return maskedit_toggle(&ec->mask, ec->base.window); /* updates the menu */

  if (menu == &ec->mask_menu && index == EFFECTING_MASK_CLEAR)
  {
    maskedit_reset(&ec->mask, ec->source.size);
    effecting_update(ec, 0);
    effecting_menu_update(ec);
    effecting_touch(ec);
  }

  return result_OK;
}

static result_t effecting_handle(wuss_window_t      *window,
                                 const wuss_event_t *event,
                                 void               *task_data)
{
  result_t          rc;
  effecting_task_t *ec;

  ec = task_data;

  if (event->kind == wuss_EVENT_QUIT)
  {
    effecting_quit(ec);
    return result_OK;
  }

  /* the stack and histogram are meaningless without their image. The
   * stack's hidden edit dialogues are more windows on this autoclose task:
   * destroy them too, so that autoclose frees the instance and its image. */
  if (event->kind == wuss_EVENT_CLOSE && window == ec->base.window)
  {
    effectstack_close(&ec->stack);
    effectstack_destroy(&ec->stack);
    histview_close(&ec->histogram);
    maskedit_destroy(&ec->mask);
  }

  if (effectstack_event(&ec->stack, window, event, &rc))
    return rc;

  if (maskedit_event(&ec->mask, window, event, &rc))
    return rc;

  if (histview_event(&ec->histogram, window, event, &rc))
    return rc;

  switch (event->kind)
  {
  case wuss_EVENT_REDRAW:
    if (window != ec->base.window)
      return result_OK;
    return effecting_redraw(event, task_data);

  case wuss_EVENT_MOUSE:
    if (event->data.mouse.action == wuss_MOUSE_DOWN &&
        (event->data.mouse.button & wuss_BUTTON_MENU))
      return effecting_open_menu(ec);
    if (window == ec->base.window && maskedit_editing(&ec->mask))
      return maskedit_mouse(&ec->mask, event, ec->scale);
    if (event->data.mouse.action != wuss_MOUSE_DOWN)
      return result_OK;
    if (window == ec->base.window &&
        (event->data.mouse.button & wuss_BUTTON_SELECT))
    {
      ec->flags ^= effecting_FLAG_SHOW_ORIGINAL;
      wuss_window_invalidate_visible(ec->base.window);
    }
    return result_OK;

  case wuss_EVENT_MENU_SELECT:
    return effecting_menu_select(ec, event);

  case wuss_EVENT_MESSAGE:
    if (ec->base.window == NULL || window != ec->base.window)
      return result_OK;
    return taskapp_window_data_load(ec->base.wuss, ec->base.delegate, ec,
                                    (taskapp_data_load_fn_t) effecting_show,
                                    event->data.message);

  case wuss_EVENT_CLOSE_ADJUST:
    if (window != ec->base.window)
      return result_OK;
    return task_close_adjust(ec->base.wuss, ec->base.delegate, window, ec->path,
                             event);

  case wuss_EVENT_SCROLL:
  {
    int percent;

    if (window != ec->base.window)
      return result_OK;

    percent = displaymenu_zoom_wheel(event, ec->scale);
    return percent > 0 ? effecting_scale(ec, percent) : result_OK;
  }

  case wuss_EVENT_KEY:
  {
    int percent;

    percent = displaymenu_zoom_key(event->data.key.code,
                                   event->data.key.modifiers, ec->scale);
    if (percent > 0)
      return effecting_scale(ec, percent);

    return wuss_menu_dispatch_shortcut(ec->base.delegate, &ec->base.menu,
                                       event);
  }

  default:
    return result_OK;
  }
}

const taskapp_desc_t effecting_desc =
{
  .name          = "Effecting",
  .purpose       = "Apply effects to images",
  .data_load     = (taskapp_data_load_fn_t) effecting_show,
  .flags         = taskapp_desc_FLAG_DROP_ONLY |
                   taskapp_desc_FLAG_ALL_WINDOWS, /* the list window takes
                                                   * clicks and keys too */
  .instance_size = sizeof(effecting_task_t),
  .init          = (taskapp_init_fn_t) effecting_init,
  .handle        = effecting_handle,
  .save          = effecting_saveas_save,
  .bitmap        = effecting_bitmap,
  .data_load_bitmap = taskapp_take_bitmap,
  .take_image    = (taskapp_take_image_fn_t) effecting_take,
  .modified      = effecting_modified,
  .edits         = taskapp_image_types
};

result_t effecting_app_create(wuss_t *wuss)
{
  return taskapp_install(wuss, &effecting_desc);
}

#endif /* WUSS_APP */
