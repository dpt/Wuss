/* wuss/tasks/common/taskapp.c -- icon bar app wrapper for the tasks */

#ifdef WUSS_APP

#include <ctype.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef FORTIFY
#include "fortify/fortify.h"
#endif

#include "base/debug.h"
#include "base/utils.h"
#include "framebuf/bitmap.h"
#include "io/filetype.h"
#include "io/path.h"
#include "wuss/component/error.h"
#include "wuss/component/proginfo.h"
#include "wuss/iconbar.h"
#include "wuss/menu.h"
#include "wuss/message.h"
#include "wuss/task.h"
#include "wuss/window.h"

#include "common.h"
#include "snapshot.h"
#include "taskapp.h"

/* ----- app-to-app transfer ----------------------------------------------
 *
 * A Save As icon dropped on an instance window or an app's icon gets a
 * DataSaveAck naming a scrap file with the saver's leafname, so the loader
 * titles it sensibly, marked unsafe so the saver keeps its own name. The
 * DataLoad that follows loads the file and app_load deletes it. */

#define SCRAP_APP "Wuss"

/* Answers a DataSave for an app that loads files, and so takes the type */
static result_t app_data_save(wuss_t               *wuss,
                              wuss_task_t          *task,
                              const taskapp_desc_t *desc,
                              const wuss_message_t *msg)
{
  const wuss_data_save_t *payload;
  const unsigned short   *type;
  wuss_data_save_ack_t    ack;

  if (msg->action != wuss_MESSAGE_DATA_SAVE || desc->data_load == NULL ||
      msg->size < sizeof(*payload))
    return result_OK;

  payload = (const wuss_data_save_t *) msg->data;
  if (desc->opens != NULL)
  {
    for (type = desc->opens; *type != 0; type++)
      if (*type == payload->filetype.riscos)
        break;
    if (*type == 0)
      return result_OK; /* not a type we load: let it bounce */
  }

  /* take a bitmap straight from the saver when both sides can */
  if (payload->ram && desc->data_load_bitmap != NULL)
    return wuss_send(task, payload->reply_window,
                     wuss_MESSAGE_RAM_FETCH, NULL, 0, msg->my_ref);

  if (!path_leaf_valid(payload->leafname) ||
      !path_scrap(SCRAP_APP, payload->leafname, ack.path, sizeof(ack.path)))
    return result_OK;

  ack.unsafe = 1;
  return wuss_send(task, payload->reply_window,
                   wuss_MESSAGE_DATA_SAVE_ACK, &ack, sizeof(ack),
                   msg->my_ref);
}

/* Loading a file can take a while: show the hourglass meanwhile. A scrap
 * file from app_data_save is deleted afterwards, loaded or not. */
static result_t app_load(wuss_t                *wuss,
                         taskapp_data_load_fn_t load,
                         void                  *instance,
                         const char            *path)
{
  result_t rc;
  char     scrap[DPTLIB_MAXPATH];

  wuss_hourglass_on(wuss);
  rc = load(instance, path);
  wuss_hourglass_off(wuss);

  if (path_scrap(SCRAP_APP, path_leaf(path), scrap, sizeof(scrap)) &&
      strcmp(scrap, path) == 0)
    (void) remove(path);

  return rc;
}

/* A RamTransmit: hand its bitmap to instance's loader and acknowledge it.
 * Unacknowledged, it bounces and the saver frees the bitmap. */
static void app_load_bitmap(wuss_t               *wuss,
                            wuss_task_t          *delegate,
                            void                 *instance,
                            const wuss_message_t *msg)
{
  result_t                      rc;
  taskapp_data_load_bitmap_fn_t load;
  const wuss_ram_transmit_t    *payload;

  load = ((taskapp_instance_t *) instance)->desc->data_load_bitmap;
  if (load == NULL || msg->size < sizeof(*payload))
    return;

  payload = (const wuss_ram_transmit_t *) msg->data;
  wuss_hourglass_on(wuss);
  rc = load(instance, payload->bitmap, payload->leafname);
  wuss_hourglass_off(wuss);

  if (rc == result_OK)
    (void) wuss_acknowledge(delegate, msg);
}

result_t taskapp_take_bitmap(void       *instance,
                             bitmap_t   *bm,
                             const char *leafname)
{
  char name[TASKAPP_IMAGE_NAME_MAX];

  if (!task_image_name(leafname, name, sizeof(name)))
    return result_BAD_ARG;

  (void) ((taskapp_instance_t *) instance)->desc->take_image(instance, bm,
                                                             leafname, name);
  free(bm); /* its pixels are taken */
  return result_OK;
}

result_t taskapp_window_data_load(wuss_t                *wuss,
                                  wuss_task_t           *delegate,
                                  void                  *instance,
                                  taskapp_data_load_fn_t load,
                                  const wuss_message_t  *msg)
{
  char   path[DPTLIB_MAXPATH];
  size_t len;

  if (msg->action == wuss_MESSAGE_RAM_TRANSMIT)
    app_load_bitmap(wuss, delegate, instance, msg);
  if (msg->action != wuss_MESSAGE_DATA_LOAD)
    return result_OK;

  len = MIN(msg->size, sizeof(path) - 1);
  memcpy(path, msg->data, len);
  path[len] = '\0';

  /* as RISC OS apps, decline a directory: the message bounces */
  if (path_is_dir(path))
    return result_OK;

  if (app_load(wuss, load, instance, path) == result_OK)
    (void) wuss_acknowledge(delegate, msg);

  return result_OK;
}

/* ----- unsaved changes --------------------------------------------------
 *
 * An instance whose desc has modified asks Discard, Cancel or Save before
 * its main window closes. Its app asks once for all its instances before
 * quitting, and objects to a PreQuit while any is modified. */

static taskapp_instance_t   *g_instances; /* every live instance */

static wuss_saveas_save_fn_t instance_save;
static wuss_task_fn_t        instance_handle;

static bool instance_modified(taskapp_instance_t *instance)
{
  return instance->desc->modified != NULL &&
         instance->desc->modified(instance);
}

/* close the main window once the prompt allows it. An ADJUST close goes
 * through the task's ADJUST close again, so the directory opens */
static void instance_close(taskapp_instance_t *instance)
{
  wuss_event_t event;

  if ((instance->flags & taskapp_instance_FLAG_ADJUST_CLOSE) == 0)
  {
    (void) wuss_window_try_close(instance->window); /* frees instance */
    return;
  }

  instance->flags &= ~taskapp_instance_FLAG_ADJUST_CLOSE;

  memset(&event, 0, sizeof(event));
  event.kind = wuss_EVENT_CLOSE_ADJUST;
  /* frees instance */
  (void) instance_handle(instance->window, &event, instance);
}

/* wuss_dcs_choice_fn_t: opaque is the taskapp_instance_t */
static result_t instance_chosen(wuss_dcs_choice_t choice, void *opaque)
{
  taskapp_instance_t *instance;

  instance = opaque;

  instance->flags &= ~taskapp_instance_FLAG_CLOSE_AFTER_SAVE;
  if (choice == wuss_DCS_DISCARD)
  {
    instance->flags |= taskapp_instance_FLAG_DISCARD;
    instance_close(instance); /* frees instance */
  }
  else if (choice == wuss_DCS_SAVE)
  {
    instance->flags |= taskapp_instance_FLAG_CLOSE_AFTER_SAVE;
    /* save over the document's file, if it has one; else, or if that
     * fails, ask where */
    if (instance->path[0] == '\0' ||
        instance_save(instance->path, instance) != result_OK)
      return wuss_saveas_open(instance->saveas);
  }
  else
  {
    instance->flags &= ~taskapp_instance_FLAG_ADJUST_CLOSE;
  }

  return result_OK;
}

/* ask before closing a modified instance, vetoing the close meanwhile */
static result_t instance_ask(taskapp_instance_t *instance)
{
  result_t rc;

  if (instance->dcs == NULL)
  {
    wuss_set_task_parent(instance->wuss,
                         wuss_task_get_root(instance->delegate));
    rc = wuss_dcs_create(instance->wuss, wuss_DCS_KIND_DCS,
                         instance->desc->name,
                         "This document has unsaved changes",
                         instance_chosen, instance, &instance->dcs);
    wuss_set_task_parent(instance->wuss, NULL);
    if (rc != result_OK)
      return rc;
  }

  rc = wuss_dcs_open(instance->dcs);
  return rc != result_OK ? rc : result_STOP_WALK;
}

/* ----------------------------------------------------------------------- */

static result_t instance_handle(wuss_window_t      *window,
                                const wuss_event_t *event,
                                void               *task_data)
{
  result_t             rc;
  taskapp_instance_t  *instance;
  taskapp_instance_t **link;

  instance = task_data;

  if ((instance->desc->flags & taskapp_desc_FLAG_ALL_WINDOWS) == 0 &&
      window != instance->window)
  {
    if (event->kind == wuss_EVENT_MOUSE || event->kind == wuss_EVENT_SCROLL)
      return result_OK;
    if (event->kind == wuss_EVENT_KEY)
      return result_WUSS_KEY_UNCLAIMED;
  }

  if (event->kind == wuss_EVENT_PRE_CLOSE && window == instance->window &&
      (instance->flags & taskapp_instance_FLAG_DISCARD) == 0 &&
      instance_modified(instance))
    return instance_ask(instance);

  /* saved from the close prompt: close now, outside the Save As's handler */
  if (event->kind == wuss_EVENT_IDLE &&
      (instance->flags & taskapp_instance_FLAG_CLOSE_NOW))
  {
    instance->flags &= ~taskapp_instance_FLAG_CLOSE_NOW;
    instance_close(instance); /* frees instance */
    return result_OK;
  }

  /* back to work on the document: a later save no longer closes it */
  if ((event->kind == wuss_EVENT_MOUSE || event->kind == wuss_EVENT_KEY) &&
      window == instance->window)
  {
    instance->flags &= ~taskapp_instance_FLAG_CLOSE_AFTER_SAVE;
    /* a move over the window while the prompt is open is not work */
    if (event->kind == wuss_EVENT_KEY ||
        event->data.mouse.action == wuss_MOUSE_DOWN)
      instance->flags &= ~taskapp_instance_FLAG_ADJUST_CLOSE;
  }

  /* an ADJUST close that the prompt will stop: once the prompt lets the
   * close go ahead, close by ADJUST again */
  if (event->kind == wuss_EVENT_CLOSE_ADJUST && window == instance->window &&
      (event->data.close_adjust.modifiers & wuss_KEY_MOD_SHIFT) == 0 &&
      (instance->flags & taskapp_instance_FLAG_DISCARD) == 0 &&
      instance_modified(instance))
    instance->flags |= taskapp_instance_FLAG_ADJUST_CLOSE;

  if (event->kind == wuss_EVENT_MENU_CLOSED)
    instance->menu_handle = NULL;

  if (wuss_menu_select_is(event, &instance->menu, instance->save_row))
    return wuss_saveas_open(instance->saveas);

  /* a document with a file: ADJUST on close opens the file's directory.
   * Tasks that keep their path elsewhere handle this themselves */
  if (event->kind == wuss_EVENT_CLOSE_ADJUST &&
      window == instance->window && instance->path[0] != '\0')
    return task_close_adjust(instance->wuss, instance->delegate, window,
                             instance->path, event);

  /* a Save As dropped on the window; the task's own handler takes the
   * DataLoad that follows, through taskapp_window_data_load */
  if (event->kind == wuss_EVENT_MESSAGE && window != NULL &&
      window == instance->window &&
      event->data.message->action == wuss_MESSAGE_DATA_SAVE)
    return app_data_save(instance->wuss, instance->delegate, instance->desc,
                         event->data.message);

  rc = instance->desc->handle(window, event, task_data);

  if (event->kind == wuss_EVENT_CLOSE && window == instance->window)
  {
    instance->window = NULL;
  }
  else if (event->kind == wuss_EVENT_QUIT)
  {
    for (link = &g_instances; *link != NULL; link = &(*link)->next)
      if (*link == instance)
      {
        *link = instance->next;
        break;
      }
    wuss_dcs_destroy(instance->dcs);
    wuss_saveas_destroy(instance->saveas);
    free(instance);
  }

  return rc;
}

/* wuss_saveas_save_fn_t: opaque is the taskapp_instance_t. Saves through
 * desc->save, else as a snapshot of the main window, then closes the window
 * if the close prompt asked for the save. A scrap file for another task does
 * not count as that save. */
static result_t instance_save(const char *path, void *opaque)
{
  result_t            rc;
  taskapp_instance_t *instance;

  instance = opaque;

  if (instance->desc->save != NULL)
    rc = instance->desc->save(path, instance);
  else
    rc = snapshot_save_png(instance->window, instance->desc->handle, instance,
                           path);
  if (rc == result_OK &&
      (instance->flags & taskapp_instance_FLAG_CLOSE_AFTER_SAVE) &&
      !wuss_saveas_is_unsafe(instance->saveas))
    instance->flags |= taskapp_instance_FLAG_CLOSE_NOW;

  return rc;
}

/* wuss_saveas_bitmap_fn_t: opaque is the taskapp_instance_t. Copies
 * desc->bitmap's bitmap, else a snapshot of the main window. */
static result_t instance_bitmap(bitmap_t **out, void *opaque)
{
  taskapp_instance_t *instance;
  const bitmap_t     *bm;

  instance = opaque;

  if (instance->desc->bitmap != NULL)
  {
    bm = instance->desc->bitmap(instance);
    if (bm == NULL)
      return result_BAD_ARG;

    return bitmap_convert(NULL, bm, pixelfmt_rgba8888, out);
  }

  return snapshot_bitmap(instance->window, instance->desc->handle, instance,
                         out);
}

void taskapp_save_row(taskapp_instance_t    *instance,
                      wuss_menu_item_t      *items,
                      int                    row,
                      wuss_menu_item_flags_t flags)
{
  WUSS_MENU_ITEM_SHORTCUT(items, row, "Save", flags, "F3");
  wuss_saveas_attach(instance->saveas, &items[row]);

  instance->save_row = row;
}

void taskapp_set_path(taskapp_instance_t *instance, const char *path)
{
  /* the close prompt's Save passes instance->path itself */
  if (path != instance->path)
    snprintf(instance->path, sizeof(instance->path), "%s", path);
  if (instance->saveas != NULL)
    wuss_saveas_set_leafname(instance->saveas, instance->path);
}

result_t taskapp_instance_create(wuss_t               *wuss,
                                 const taskapp_desc_t *desc,
                                 void                **out)
{
  result_t            rc;
  taskapp_instance_t *instance;
  wuss_task_desc_t    task_desc;

  instance = calloc(1, desc->instance_size);
  if (instance == NULL)
    return result_OOM;

  instance->wuss = wuss;
  instance->desc = desc;
  instance->save_row = -1;

  task_desc.handle    = instance_handle;
  task_desc.task_data = instance;
  task_desc.name      = desc->name;
  rc = wuss_task_create(wuss, &task_desc, &instance->delegate);
  if (rc != result_OK)
  {
    free(instance); /* nothing registered yet, so no wuss_EVENT_QUIT comes */
    return rc;
  }

  instance->next = g_instances;
  g_instances    = instance;

  wuss_task_set_autoclose(instance->delegate, 1);

  if (desc->window_size.w > 0)
  {
    rc = task_window_create(instance->delegate, desc->window_size,
                            desc->window_title != NULL ? desc->window_title
                                                       : desc->name,
                            &instance->window);
    if (rc != result_OK)
      goto failure;
  }

  if (desc->save_name != NULL || desc->save != NULL)
  {
    rc = snapshot_saveas_create(wuss, desc->save_name, instance_save, instance,
                                &instance->saveas);
    if (rc != result_OK)
      goto failure;
    wuss_saveas_set_bitmap_fn(instance->saveas,
                              desc->save != NULL && desc->bitmap == NULL
                                ? desc->save_bitmap
                                : instance_bitmap);
  }

  if (desc->init != NULL)
  {
    rc = desc->init(instance);
    if (rc != result_OK)
      goto failure;
  }

  if (out)
    *out = instance;

  return result_OK;

failure:
  /* its wuss_EVENT_QUIT frees the block */
  wuss_task_destroy(instance->delegate);
  return rc;
}

/* desc->create, or taskapp's own if the task leaves that to it */
static result_t app_create(wuss_t               *wuss,
                           const taskapp_desc_t *desc,
                           void                **out)
{
  if (desc->create != NULL)
    return desc->create(wuss, out);

  return taskapp_instance_create(wuss, desc, out);
}

void taskapp_glyph_name(const char *name, char leaf[TASKAPP_GLYPH_NAME_MAX])
{
  size_t n;

  memcpy(leaf, "app_", 4);
  n = 4;
  for (; *name != '\0' && n < TASKAPP_GLYPH_NAME_MAX - 1; name++)
    if (isalnum((unsigned char) *name))
      leaf[n++] = (char) tolower((unsigned char) *name);
  leaf[n] = '\0';
}

/* ----- Open with ------------------------------------------------------- */

const unsigned short taskapp_image_types[] =
{
  filetype_RISCOS_PNG, filetype_RISCOS_JPEG, filetype_RISCOS_GIF, 0
};

const unsigned short taskapp_image_zx_types[] =
{
  filetype_RISCOS_PNG, filetype_RISCOS_JPEG, filetype_RISCOS_GIF,
#ifdef WUSS_ZXGAME
  filetype_RISCOS_ZXSCREEN,
#endif
  0
};

/* whether type is in the 0-terminated list types, which may be NULL */
static bool app_type_listed(const unsigned short *types, unsigned short type)
{
  if (types == NULL)
    return false;

  for (; *types != 0; types++)
    if (*types == type)
      return true;

  return false;
}

bool taskapp_edits(const taskapp_desc_t *desc, unsigned short type)
{
  if (desc->data_load == NULL)
    return false;

  return (desc->flags & taskapp_desc_FLAG_EDITS_ANY) ||
         app_type_listed(desc->opens, type) ||
         app_type_listed(desc->edits, type);
}

/* the instance whose main window is window, or NULL */
static const taskapp_instance_t *instance_of_window(const wuss_window_t *window)
{
  const taskapp_instance_t *instance;

  for (instance = g_instances; instance != NULL; instance = instance->next)
    if (instance->window == window)
      break;

  return instance;
}

#ifdef WUSS_ICONBAR
static const taskapp_desc_t *desc_under_pointer(void);
#endif

/* what desc's app does with a file of the given type */
static wuss_pointer_shape_t app_drop_shape(const taskapp_desc_t *desc,
                                           filetype_t            type)
{
  if (desc->data_load == NULL)
    return wuss_POINTER_SHAPE_NO_ENTRY;

  /* an unlisted type may still load, as loaders go by content */
  return taskapp_edits(desc, type.riscos) ? wuss_POINTER_SHAPE_COPY
                                          : wuss_POINTER_SHAPE_ARROW;
}

/* what desc's app does with a Save As of the given type */
static wuss_pointer_shape_t app_save_shape(const taskapp_desc_t *desc,
                                           filetype_t            type)
{
  /* app_data_save refuses a type that opens leaves out */
  if (desc->opens != NULL && !app_type_listed(desc->opens, type.riscos))
    return wuss_POINTER_SHAPE_NO_ENTRY;

  return app_drop_shape(desc, type);
}

wuss_pointer_shape_t taskapp_save_shape(const wuss_window_t *window,
                                        filetype_t           type)
{
  const taskapp_instance_t *instance;

  instance = instance_of_window(window);

  return instance != NULL ? app_save_shape(instance->desc, type)
                          : wuss_POINTER_SHAPE_ARROW;
}

wuss_pointer_shape_t taskapp_drop_shape(const wuss_window_t *window,
                                        filetype_t           type,
                                        int                  is_dir)
{
  const taskapp_instance_t *instance;
  const taskapp_desc_t     *desc;

#ifdef WUSS_ICONBAR
  if (wuss_iconbar_is_window(window))
  {
    desc = desc_under_pointer();
    if (desc == NULL)
      return wuss_POINTER_SHAPE_NO_ENTRY;
  }
  else
#endif
  {
    instance = instance_of_window(window);
    if (instance == NULL)
      return wuss_POINTER_SHAPE_ARROW;
    desc = instance->desc;
  }

  /* taskapp_window_data_load and app_data_load decline directories */
  return is_dir ? wuss_POINTER_SHAPE_NO_ENTRY : app_drop_shape(desc, type);
}

#ifdef WUSS_ICONBAR

/* ----- icon bar apps ----------------------------------------------------
 *
 * SELECT or ADJUST on a hidden app's icon shows it again and does nothing
 * else. Otherwise SELECT brings every window of the app to the front, or,
 * when it has none, opens and focuses an instance of the task's main
 * window by calling its X_create (or its new-instance dialogue, if it has
 * one); ADJUST does nothing. MENU opens the app menu, whose "Info" row
 * shows the program information dialogue, whose "New" row (an app that
 * allows more than one instance only; "New..." when it opens the dialogue)
 * opens and focuses another instance, whose "Hide" row hides every window
 * of the app until it is "Show"n again and whose "Quit" row removes the
 * icon and shuts down every instance. Each instance is a task of its own,
 * parented to the app task (wuss_set_task_parent) so Quit can find it. */

/* "New" is present only for an app that allows more than one instance, so
 * Quit's row index varies: see app_t::new_row and quit_row. Info is always
 * first */
enum
{
  APP_MENU_INFO,
  APP_MENU_MAX = 7
};

typedef struct app app_t;

/* app::flags bits */
enum
{
  app_FLAG_HIDDEN   = 1u << 0, /* every window hidden by wuss_task_set_hidden */
  app_FLAG_QUIT     = 1u << 1, /* Quit picked; taskapp_reap destroys the task */
  app_FLAG_SHUTDOWN = 1u << 2  /* the prompt answers a PreQuit */
};

struct app
{
  app_t                *next; /* g.apps */
  wuss_t               *wuss;
  const taskapp_desc_t *desc;
  wuss_task_t          *task;
  wuss_iconbar_icon_t  *icon;
  wuss_menu_handle_t    menu_handle;
  wuss_menu_item_t      menu_items[APP_MENU_MAX];
  wuss_menu_t           menu;
  int                   new_row;  /* menu row of "New", or -1 */
  int                   open_row; /* menu row of desc->open_label, or -1 */
  int                   create_row; /* menu rows of the create and adjust */
  int                   adjust_row; /* entries, or -1 when no adjust */
  int                   hide_row; /* menu row of "Hide" / "Show" */
  int                   quit_row; /* menu row of "Quit", or -1 */
  unsigned int          flags; /* app_FLAG_* */
  wuss_dcs_t           *dcs;  /* the Quit prompt, made when first needed */
};

static struct
{
  app_t *apps; /* every installed app */
}
g;

/* the app whose icon bar icon is icon, or NULL */
static const taskapp_desc_t *desc_of_icon(const wuss_iconbar_icon_t *icon)
{
  const app_t *app;

  for (app = g.apps; app != NULL; app = app->next)
    if (app->icon == icon)
      return app->desc;

  return NULL;
}

/* the app whose icon bar icon is under the pointer, or NULL */
static const taskapp_desc_t *desc_under_pointer(void)
{
  const wuss_iconbar_icon_t *icon;

  if (g.apps == NULL)
    return NULL;

  icon = wuss_get_pointer_iconbar_icon(g.apps->wuss);

  return icon != NULL ? desc_of_icon(icon) : NULL;
}

wuss_pointer_shape_t taskapp_save_icon_shape(const wuss_iconbar_icon_t *icon,
                                             filetype_t                 type)
{
  const taskapp_desc_t *desc;

  desc = desc_of_icon(icon);

  return desc != NULL ? app_save_shape(desc, type)
                      : wuss_POINTER_SHAPE_NO_ENTRY;
}

static void app_label_hide(app_t *app, bool hidden)
{
  if (hidden)
    app->flags |= app_FLAG_HIDDEN;
  else
    app->flags &= ~app_FLAG_HIDDEN;

  app->menu_items[app->hide_row].text = hidden ? "Show" : "Hide";
  wuss_menu_set_item_text_live(app->menu_handle, &app->menu, app->hide_row,
                               app->menu_items[app->hide_row].text);
}

/* whether the app is hidden, resynchronising the flag and the menu row with
 * the window manager: the hide keys hide an app without telling us */
static bool app_hidden(app_t *app)
{
  bool hidden;

  hidden = wuss_task_is_hidden(app->task) != 0;
  if (hidden != ((app->flags & app_FLAG_HIDDEN) != 0))
    app_label_hide(app, hidden);

  return hidden;
}

static result_t app_set_hidden(app_t *app, bool hidden)
{
  app_label_hide(app, hidden);

  return wuss_task_set_hidden(app->task, hidden);
}

static result_t app_spawn(app_t             *app,
                          taskapp_spawn_fn_t fn,
                          void              *param,
                          void             **out)
{
  result_t rc;

  if (app_hidden(app))
    (void) app_set_hidden(app, false);

  wuss_set_task_parent(app->wuss, app->task);
  rc = fn(app->wuss, param, out);
  wuss_set_task_parent(app->wuss, NULL);

  if (rc == result_OK) /* focus the new instance; it opened in front */
    (void) wuss_task_focus_front(app->task);
  else
    logf_error("wuss: %s create failed, rc=0x%X (%s)", app->desc->name, rc,
               wuss_result_string(rc));
  return rc;
}

/* adapts desc->create to taskapp_spawn_fn_t; param is the app */
static result_t app_create_adapter(wuss_t *wuss, void *param, void **out)
{
  const app_t *app;

  app = param;

  return app_create(wuss, app->desc, out);
}

static result_t app_spawn_instance(app_t *app, void **out)
{
  return app_spawn(app, app_create_adapter, app, out);
}

static result_t app_adjust_adapter(wuss_t *wuss, void *param, void **out)
{
  const app_t *app;

  app = param;

  return app->desc->adjust(wuss, out);
}

/* what the "New" row, and SELECT on the icon of an app with no windows, do */
static result_t app_new(app_t *app)
{
  result_t       rc;
  wuss_window_t *focus;

  if (app_hidden(app))
    (void) app_set_hidden(app, false);

  if (app->desc->new_dialogue == NULL)
    return app_spawn_instance(app, NULL);

  /* a task the dialogue makes belongs to the app too, and goes with it */
  focus = wuss_get_focus(app->wuss);
  wuss_set_task_parent(app->wuss, app->task);
  rc = app->desc->new_dialogue(app->wuss);
  wuss_set_task_parent(app->wuss, NULL);

  /* focus the dialogue, unless it took the focus itself (one opened as a
   * menu sits above the regular windows, out of wuss_task_focus_front's
   * reach) */
  if (rc == result_OK && wuss_get_focus(app->wuss) == focus)
    (void) wuss_task_focus_front(app->task);

  return rc;
}

/* what SELECT on the icon does: reveal a hidden app, else bring its windows
 * to the front, else open a new instance. fresh opens a new instance anyway,
 * if the app can have more than one */
static result_t app_reopen(app_t *app, bool fresh)
{
  fresh = fresh && (app->desc->flags & taskapp_desc_FLAG_SINGLETON) == 0;
  if (!fresh && app_hidden(app)) /* only reveals; opens nothing new */
    return app_set_hidden(app, false);
  if ((app->desc->flags & taskapp_desc_FLAG_DROP_ONLY) ||
      (!fresh && wuss_task_front(app->task)))
    return result_OK;
  return app_new(app);
}

result_t taskapp_spawn(wuss_t               *wuss,
                       const taskapp_desc_t *desc,
                       taskapp_spawn_fn_t    fn,
                       void                 *param,
                       void                **out)
{
  app_t *app;

  for (app = g.apps; app != NULL; app = app->next)
    if (app->desc == desc)
      return app_spawn(app, fn, param, out);

  NOT_USED(wuss);

  return result_NOT_FOUND;
}

result_t taskapp_reopen(const char *name, bool fresh)
{
  app_t *app;

  for (app = g.apps; app != NULL; app = app->next)
    if (strcmp(app->desc->name, name) == 0)
      return app_reopen(app, fresh);

  return result_NOT_FOUND;
}

result_t taskapp_open(const char *name, const char *path)
{
  result_t rc;
  app_t   *app;
  void    *instance;

  for (app = g.apps; app != NULL; app = app->next)
    if (strcmp(app->desc->name, name) == 0)
      break;
  if (app == NULL || app->desc->data_load == NULL)
    return result_NOT_FOUND;

  rc = app_spawn_instance(app, &instance);
  if (rc != result_OK)
    return rc;

  /* the app reports a load that fails itself */
  (void) app_load(app->wuss, app->desc->data_load, instance, path);

  return result_OK;
}

/* A file dropped on the icon: open an instance and load it. An instance that
 * will not load the file stays open, empty, and the message bounces. A
 * directory is declined before any instance opens, and bounces too. */
static result_t app_data_load(app_t *app, const wuss_message_t *msg)
{
  result_t rc;
  void    *instance;
  char     path[DPTLIB_MAXPATH];
  size_t   len;

  if (msg->action == wuss_MESSAGE_RAM_TRANSMIT &&
      app->desc->data_load_bitmap != NULL)
  {
    if (app_spawn_instance(app, &instance) == result_OK)
      app_load_bitmap(app->wuss, app->task, instance, msg);
    return result_OK;
  }

  if (msg->action != wuss_MESSAGE_DATA_LOAD || app->desc->data_load == NULL)
    return result_OK;

  len = MIN(msg->size, sizeof(path) - 1);
  memcpy(path, msg->data, len);
  path[len] = '\0';

  if (path_is_dir(path))
    return result_OK;

  rc = app_spawn_instance(app, &instance);
  if (rc != result_OK)
    return result_OK;

  if (app_load(app->wuss, app->desc->data_load, instance, path) == result_OK)
    (void) wuss_acknowledge(app->task, msg);

  return result_OK;
}

/* A file double-clicked in a Filer: claim it if its type is in desc->opens,
 * then open an instance and load it. Claimed even if the load fails: the app
 * reports its own load errors, so the Filer must not report another. A file
 * that no longer exists (a stale pin, say) is claimed too, but opens nothing:
 * the app reports it, and no other app is started for it. */
static result_t app_data_open(app_t *app, const wuss_message_t *msg)
{
  const wuss_data_open_t *open;
  const unsigned short   *type;
  char                    message[DPTLIB_MAXPATH + 32];
  void                   *instance;

  if (app->desc->opens == NULL || app->desc->data_load == NULL ||
      msg->size < sizeof(*open))
    return result_OK;

  open = (const wuss_data_open_t *) msg->data;
  for (type = app->desc->opens; *type != 0; type++)
    if (*type == open->filetype.riscos)
      break;
  if (*type == 0 ||
      (app->desc->claims != NULL && !app->desc->claims(open->path)))
    return result_OK;

  (void) wuss_acknowledge(app->task, msg);

  if (!path_exists(open->path))
  {
    snprintf(message, sizeof(message), "File '%s' not found",
             path_leaf(open->path));
    (void) wuss_error_report(app->wuss, NULL, app->desc->name, message,
                             wuss_ERROR_KIND_ERROR, wuss_ERROR_BUTTONS_OK,
                             NULL, NULL);
    return result_OK;
  }

  if (app_spawn_instance(app, &instance) == result_OK)
    (void) app_load(app->wuss, app->desc->data_load, instance, open->path);

  return result_OK;
}

/* the number of the app's instances with unsaved changes */
static int app_modified(const app_t *app)
{
  int                 n;
  taskapp_instance_t *instance;

  n = 0;
  for (instance = g_instances; instance != NULL; instance = instance->next)
    if (instance->desc == app->desc && instance_modified(instance))
      n++;

  return n;
}

/* wuss_dcs_choice_fn_t: opaque is the app_t. Discard quits; when a PreQuit
 * asked, the shutdown then starts again, past this app. */
static result_t app_quit_chosen(wuss_dcs_choice_t choice, void *opaque)
{
  app_t *app;

  app = opaque;

  if (choice != wuss_DCS_DISCARD)
    return result_OK;

  app->flags |= app_FLAG_QUIT;
  if (app->flags & app_FLAG_SHUTDOWN)
    return wuss_send(app->task, NULL, wuss_MESSAGE_SHUTDOWN, NULL, 0, 0);

  return result_OK;
}

/* ask whether to quit with n modified documents */
static result_t app_ask_quit(app_t *app, int n, bool shutdown)
{
  result_t rc;
  char     message[64];

  if (n == 1)
    snprintf(message, sizeof(message), "1 document has unsaved changes");
  else
    snprintf(message, sizeof(message), "%d documents have unsaved changes",
             n);

  if (app->dcs == NULL)
  {
    wuss_set_task_parent(app->wuss, app->task);
    rc = wuss_dcs_create(app->wuss, wuss_DCS_KIND_QUIT, app->desc->name,
                         message, app_quit_chosen, app, &app->dcs);
    wuss_set_task_parent(app->wuss, NULL);
  }
  else
  {
    rc = wuss_dcs_set_message(app->dcs, message);
  }
  if (rc != result_OK)
    return rc;

  if (shutdown)
    app->flags |= app_FLAG_SHUTDOWN;
  else
    app->flags &= ~app_FLAG_SHUTDOWN;
  return wuss_dcs_open(app->dcs);
}

/* what the Quit row does: quit, asking first if anything is unsaved */
static result_t app_quit(app_t *app)
{
  int n;

  n = app_modified(app);
  if (n > 0)
    return app_ask_quit(app, n, false);

  app->flags |= app_FLAG_QUIT;
  return result_OK;
}

/* A PreQuit: object, and ask, if anything is unsaved */
static result_t app_pre_quit(app_t *app, const wuss_message_t *msg)
{
  int n;

  n = (app->flags & app_FLAG_QUIT) ? 0 : app_modified(app);
  if (n == 0)
    return result_OK;

  (void) wuss_acknowledge(app->task, msg);
  return app_ask_quit(app, n, true);
}

/* Set the icon bar menu's Hide label and shading from the windows, for the
 * next open and in place on any level now open, as an ADJUST pick leaves the
 * menu open. Hide has nothing to do with no windows. */
static void app_menu_update(app_t *app)
{
  (void) app_hidden(app);
  wuss_menu_disable_item_live(app->menu_handle, &app->menu, app->hide_row,
                              !wuss_task_has_windows(app->task));
}

static result_t app_menu_open(app_t *app)
{
  wuss_proginfo_desc_t desc =
    TASK_PROGINFO_DESC(app->desc->name, app->desc->purpose,
                       taskapp_glyph(app->task, app->desc->name));

  if (app->desc->author != NULL)
    desc.author = app->desc->author;

  app->menu_items[APP_MENU_INFO].window = wuss_proginfo_window(app->task,
                                                               &desc);
  app_menu_update(app);

  return wuss_iconbar_open_menu(app->task, &app->menu, &app->menu_handle);
}

/* a pick that opens a window unshades Hide */
static result_t app_menu_select(app_t *app, const wuss_event_t *event)
{
  result_t rc;
  int      index;

  index = event->data.menu_select.index;
  if (event->data.menu_select.menu != &app->menu)
    rc = app->desc->open_select != NULL ?
         app->desc->open_select(app->wuss, event) : result_OK;
  else if (index == app->quit_row)
    return app_quit(app); /* app may be gone */
  else if (index == app->hide_row)
    rc = app_set_hidden(app, !app_hidden(app));
  else if (index == app->new_row)
    rc = app_new(app);
  else if (index == app->create_row)
    rc = app_spawn_instance(app, NULL);
  else if (index == app->adjust_row)
    rc = app_spawn(app, app_adjust_adapter, app, NULL);
  else
    return result_OK;

  app_menu_update(app);

  return rc;
}

static result_t app_handle(wuss_window_t      *window,
                           const wuss_event_t *event,
                           void               *task_data)
{
  app_t  *app;
  app_t **link;

  app = task_data;

  switch (event->kind)
  {
  case wuss_EVENT_ICON:
    if (window != NULL)
      return result_OK;
    if (event->data.iconbar_icon.button & wuss_BUTTON_MENU) /* opens on press */
      return event->data.iconbar_icon.action == wuss_MOUSE_DOWN ?
             app_menu_open(app) : result_OK;
    if (event->data.iconbar_icon.action != wuss_MOUSE_UP)
      return result_OK;
    if (app_hidden(app)) /* the click only reveals; it opens nothing new */
      return app_set_hidden(app, false);
    if ((event->data.iconbar_icon.button & wuss_BUTTON_SELECT) == 0)
      return result_OK;
    return app_reopen(app, false);

  case wuss_EVENT_MESSAGE:
    if (window != NULL)
      return result_OK;
    if (event->data.message->action == wuss_MESSAGE_PRE_QUIT)
      return app_pre_quit(app, event->data.message);
    if (event->data.message->action == wuss_MESSAGE_DATA_OPEN)
      return app_data_open(app, event->data.message);
    if (event->data.message->action == wuss_MESSAGE_DATA_SAVE)
      return app_data_save(app->wuss, app->task, app->desc,
                           event->data.message);
    return app_data_load(app, event->data.message);

  case wuss_EVENT_MENU_SELECT:
    return app_menu_select(app, event);

  case wuss_EVENT_MENU_CLOSED:
    app->menu_handle = NULL;
    return result_OK;

  case wuss_EVENT_PRE_SUBMENU_OPEN:
    if (event->data.pre_submenu_open.index != app->open_row ||
        app->open_row < 0)
      return result_OK;
    /* fetched each time: the submenu may have been rebuilt elsewhere */
    return wuss_menu_open_submenu_now(event->data.pre_submenu_open.handle,
                                      app->open_row,
                                      app->desc->open_menu(app->wuss));

  case wuss_EVENT_PRE_SHOW:
  {
    result_t rc;

    if (window == app->menu_items[APP_MENU_INFO].window)
      rc = wuss_proginfo_handle_pre_show(app->task);
    else
      rc = result_OK;
    if (rc != result_OK || event->data.pre_show.handle == NULL)
      return rc;

    return wuss_menu_open_window_now(event->data.pre_show.handle,
                                     event->data.pre_show.index);
  }

  case wuss_EVENT_QUIT:
    wuss_dcs_destroy(app->dcs);
    wuss_proginfo_destroy(app->task);
    for (link = &g.apps; *link != app; link = &(*link)->next)
      ;
    *link = app->next;
    free(app);
    return result_OK;

  default:
    return result_OK;
  }
}

const bitmap_t *taskapp_glyph(const wuss_task_t *task, const char *name)
{
  char            leaf[TASKAPP_GLYPH_NAME_MAX];
  const bitmap_t *bm;

  taskapp_glyph_name(name, leaf);
  bm = wuss_task_iconpool_find(task, leaf);
  if (bm == NULL)
    bm = wuss_task_iconpool_find(task, "file_app");
  return bm;
}

void taskapp_report(wuss_t *wuss, const char *name, const char *message)
{
  char glyph[TASKAPP_GLYPH_NAME_MAX];

  taskapp_glyph_name(name, glyph);
  (void) wuss_error_report(wuss, glyph, name, message, wuss_ERROR_KIND_ERROR,
                           wuss_ERROR_BUTTONS_OK, NULL, NULL);
}

result_t taskapp_install(wuss_t *wuss, const taskapp_desc_t *desc)
{
  result_t                 rc;
  app_t                   *app;
  wuss_task_desc_t         task_desc;
  wuss_iconbar_icon_spec_t spec;
  int                      n;

  for (app = g.apps; app != NULL; app = app->next)
    if (app->desc == desc)
      return result_OK;

  app = calloc(1, sizeof(*app));
  if (app == NULL)
    return result_OOM;

  app->wuss = wuss;
  app->desc = desc;

  WUSS_MENU_ITEM_WINDOW(app->menu_items, APP_MENU_INFO, "Info",
                        wuss_MENU_ITEM_BORROWED_SUBMENU | wuss_MENU_ITEM_PRE_OPEN,
                        NULL); /* retargeted at the shared proginfo
                                * singleton in app_menu_open */
  n = APP_MENU_INFO + 1;
  app->new_row = -1;
  if ((desc->flags & (taskapp_desc_FLAG_SINGLETON |
                      taskapp_desc_FLAG_DROP_ONLY)) == 0)
  {
    app->new_row = n;
    WUSS_MENU_ITEM(app->menu_items, n,
                   desc->new_dialogue != NULL ? "New..." : "New",
                   wuss_MENU_ITEM_NONE);
    n++;
  }
  app->open_row = -1;
  if (desc->open_label != NULL)
  {
    app->open_row = n;
    WUSS_MENU_ITEM_MENU(app->menu_items, n, desc->open_label,
                        wuss_MENU_ITEM_BORROWED_SUBMENU |
                        wuss_MENU_ITEM_PRE_OPEN, desc->open_menu(wuss));
    n++;
  }
  app->create_row = -1;
  app->adjust_row = -1;
  if (desc->adjust != NULL)
  {
    app->create_row = n;
    WUSS_MENU_ITEM(app->menu_items, n, desc->create_label,
                   wuss_MENU_ITEM_NONE);
    n++;
    app->adjust_row = n;
    WUSS_MENU_ITEM(app->menu_items, n, desc->adjust_label,
                   wuss_MENU_ITEM_NONE);
    n++;
  }
  app->hide_row = n;
  WUSS_MENU_ITEM_SHORTCUT(app->menu_items, n, "Hide", wuss_MENU_ITEM_NONE,
                          "^H");
  n++;
  app->quit_row = -1;
  if ((desc->flags & taskapp_desc_FLAG_NO_QUIT) == 0)
  {
    app->quit_row = n;
    WUSS_MENU_ITEM_SHORTCUT(app->menu_items, n, "Quit", 0, NULL);
    n++;
  }
  WUSS_MENU_TITLE(app->menu, desc->name, app->menu_items, n);

  task_desc.handle    = app_handle;
  task_desc.task_data = app;
  task_desc.name      = desc->name;
  rc = wuss_task_create(wuss, &task_desc, &app->task);
  if (rc != result_OK)
  {
    free(app);
    return rc;
  }
  app->next = g.apps;
  g.apps    = app;

  memset(&spec, 0, sizeof(spec));
  spec.image = taskapp_glyph(app->task, desc->name);
  spec.text  = desc->name;
  if (spec.image == NULL)
    logf_warning("%s",
                 "taskapp: icon 'file_app' unavailable; icons show label only");
  else
    spec.text = "";
  spec.side     = wuss_ICONBAR_RIGHT;
  spec.priority = desc->iconbar_priority;
  rc = wuss_iconbar_icon_create(app->task, &spec, &app->icon);
  if (rc != result_OK)
  {
    wuss_task_destroy(app->task); /* its QUIT unlinks and frees app */
    logf_error("wuss: %s install failed, rc=0x%X (%s)", desc->name, rc,
               wuss_result_string(rc));
  }

  return rc;
}

result_t taskapp_quit(wuss_t *wuss, wuss_task_t *task)
{
  wuss_task_t *root;
  app_t       *app;

  root = wuss_task_get_root(task);
  for (app = g.apps; app != NULL; app = app->next)
    if (app->task == root &&
        (app->desc->flags & taskapp_desc_FLAG_NO_QUIT) == 0)
      return app_quit(app);

  return wuss_task_close_windows(task);
}

void taskapp_reap(void)
{
  app_t *app, *next;

  for (app = g.apps; app != NULL; app = next)
  {
    next = app->next;
    if (app->flags & app_FLAG_QUIT)
      wuss_task_destroy(app->task); /* its QUIT frees app */
  }
}

#else /* !WUSS_ICONBAR */

result_t taskapp_install(wuss_t *wuss, const taskapp_desc_t *desc)
{
  return app_create(wuss, desc, NULL);
}

result_t taskapp_spawn(wuss_t               *wuss,
                       const taskapp_desc_t *desc,
                       taskapp_spawn_fn_t    fn,
                       void                 *param,
                       void                **out)
{
  NOT_USED(desc);

  return fn(wuss, param, out);
}

result_t taskapp_reopen(const char *name, bool fresh)
{
  NOT_USED(name);
  NOT_USED(fresh);

  return result_NOT_FOUND;
}

result_t taskapp_open(const char *name, const char *path)
{
  NOT_USED(name);
  NOT_USED(path);

  return result_NOT_FOUND;
}

result_t taskapp_quit(wuss_t *wuss, wuss_task_t *task)
{
  NOT_USED(wuss);

  return wuss_task_close_windows(task);
}

void taskapp_reap(void)
{
}

#endif /* WUSS_ICONBAR */

#endif /* WUSS_APP */
