/* wuss/component/saveas.c -- RISC OS-style drag-and-drop Save As dialogue */

#include <stddef.h>
#include <stdio.h>
#include <string.h>

#ifdef FORTIFY
#include "fortify/fortify.h"
#endif

#include "base/result.h"
#include "base/utils.h"
#include "geom/box.h"
#include "geom/stack.h"
#include "io/filetype.h"
#include "io/path.h"

#include "wuss/icon.h"
#include "wuss/icon-spec.h"
#include "wuss/menu.h"
#include "wuss/message.h"
#include "wuss/task.h"
#include "wuss/window.h"

#include "wuss/component/dialogue.h"
#include "wuss/component/error.h"
#include "wuss/component/saveas.h"

#include "../core/types.h"
#include "../font/font.h"
#include "../icon.h"

/* ----------------------------------------------------------------------- */

#define SAVEAS_ICON_W    34
#define SAVEAS_ICON_H    34
#define SAVEAS_BUTTON_W  64 /* least button width, so the writable is usable */
#define SAVEAS_GAP       wuss_STD_INSET

#define SAVEAS_LEAF_SIZE DPTLIB_MAXPATH

/* stack items for the dialogue: a VBOX of the file icon, centred, above the
 * writable, above any option, centred, above the row of buttons, Cancel
 * centred against the taller Save. The writable and option share a VBOX
 * whose gap is zero without the option, so that it takes no room. Heights
 * and widths come from the system font: see saveas_solve. */
enum
{
  SA_ROOT,
  SA_FILE,
  SA_FIELDS,
  SA_LEAF,
  SA_OPTION,
  SA_BUTTONS,
  SA_CANCEL,
  SA_SAVE,
  SA__LIMIT
};

static const stack_item_t saveas_layout[SA__LIMIT] =
{
  [SA_ROOT]    = { .kind = stack_KIND_VBOX, .parent = -1,
                   .gap = SAVEAS_GAP, .pad = wuss_STD_INSETS },
  [SA_FILE]    = STACK_LEAF(SA_ROOT, SAVEAS_ICON_H, SAVEAS_ICON_W,
                            stack_ALIGN_CENTRE),
  [SA_FIELDS]  = STACK_VBOX(SA_ROOT, STACK_HUG, 0),
  [SA_LEAF]    = STACK_LEAF(SA_FIELDS, 0, 0, stack_ALIGN_FILL),
  [SA_OPTION]  = STACK_LEAF(SA_FIELDS, 0, 0, stack_ALIGN_CENTRE),
  [SA_BUTTONS] = STACK_HBOX(SA_ROOT, 0, SAVEAS_GAP, stack_ALIGN_FILL),
  [SA_CANCEL]  = STACK_LEAF(SA_BUTTONS, 0, 0, stack_ALIGN_CENTRE),
  [SA_SAVE]    = STACK_LEAF(SA_BUTTONS, 0, 0, stack_ALIGN_FILL)
};

/* wuss_saveas::flags bits */
enum
{
  saveas_FLAG_TRANSFER_ACTIVE = 1u << 0,
  saveas_FLAG_KEEP_OPEN       = 1u << 1  /* set from the drag's button: an
                                          * ADJUST drag-save leaves the
                                          * dialogue open for a repeat save, a
                                          * SELECT one closes it once the
                                          * transfer completes */
};

/* The struct is opaque outside this file, unlike wuss_dialogue/wuss_info --
 * no other component composes with it, so nothing needs its layout. */
struct wuss_saveas
{
  alloc_t                  alloc;   /* copied hooks; wuss_t itself not retained */
  wuss_t                  *wuss;
  wuss_task_t             *task;
  wuss_dialogue_t         *dialogue;
  wuss_icon_t             *drag_icon;
  wuss_icon_t             *leaf_icon;
  wuss_icon_t             *cancel_icon;
  wuss_icon_t             *save_icon;
  wuss_icon_t             *option_icon; /* NULL until set_option */
  filetype_t               filetype;
  wuss_saveas_save_fn_t   *save_fn;
  wuss_saveas_bitmap_fn_t *bitmap_fn; /* NULL: files only */
  void                    *opaque;
  char                     dir[DPTLIB_MAXPATH]; /* Save puts a bare leaf here;
                                                 * "" for none */

  /* Transfer state; saveas_FLAG_TRANSFER_ACTIVE gates a fresh drag from
   * starting a second one and gates a stray reply after a bounce.
   * save_target is the window, and icon if any (an icon bar icon), the
   * DataSave was addressed to -- the DataLoad that follows must go back to
   * the same place, since a wuss_task_t has no single "the" window to derive
   * it from. */
  unsigned int             flags; /* saveas_FLAG_* */
  wuss_msg_target_t       save_target;
  unsigned int             save_ref;
  unsigned int             load_ref;
};

/* ----------------------------------------------------------------------- */

/* Dismiss the dialogue: shown as a menu leaf, close the whole chain (as a
 * RISC OS save box does on completion); standalone, just hide it. */
static void saveas_dismiss(wuss_saveas_t *sa)
{
  if (wuss__menu_contains(sa->wuss, wuss_dialogue_window(sa->dialogue)))
    wuss__menu_abandon(sa->wuss);
  else
    (void) wuss_dialogue_hide(sa->dialogue);
}

/* Writing a file can take a while: show the hourglass meanwhile. */
static result_t saveas_call_save(wuss_saveas_t *sa, const char *path)
{
  result_t rc;

  wuss_hourglass_on(sa->wuss);
  rc = sa->save_fn(path, sa->opaque);
  wuss_hourglass_off(sa->wuss);

  return rc;
}

static result_t saveas_action_cancel(wuss_button_t button, void *opaque)
{
  wuss_saveas_t *sa;

  sa = opaque;
  sa->flags &= ~saveas_FLAG_TRANSFER_ACTIVE;

  /* ADJUST cancels any transfer but leaves the dialogue open, as on RISC OS */
  if (!(button & wuss_BUTTON_ADJUST))
    saveas_dismiss(sa);

  return result_OK;
}

static result_t saveas_action_save(wuss_button_t button, void *opaque)
{
  result_t       rc;
  wuss_saveas_t *sa;
  const char    *path;
  char           joined[DPTLIB_MAXPATH];

  sa = opaque;

  /* A bare leaf goes in the directory set by wuss_saveas_set_dir. With none
   * set it has nowhere to go: the user must drag the icon to a directory
   * instead, so say so and leave the dialogue open. */
  path = wuss_icon_get_text(sa->leaf_icon);
  if (!path_is_full(path))
  {
    if (sa->dir[0] == '\0' || !path_leaf_valid(path))
      return wuss_error_report(sa->wuss, NULL, "Save As",
                               "To save, drag the icon to a directory "
                               "display.",
                               wuss_ERROR_KIND_INFO, wuss_ERROR_BUTTONS_OK,
                               NULL, NULL);
    /* the host separator, not pathf, which damages a leaf holding a '.' */
#ifdef __riscos
    if (snprintf(joined, sizeof(joined), "%s.%s", sa->dir, path) >=
        (int) sizeof(joined))
#else
    if (snprintf(joined, sizeof(joined), "%s/%s", sa->dir, path) >=
        (int) sizeof(joined))
#endif
      return result_BAD_ARG;
    path = joined;
  }

  rc = saveas_call_save(sa, path);

  /* ADJUST keeps the dialogue (and any menu chain holding it) open, as does
   * a failed save */
  if (rc == result_OK && !(button & wuss_BUTTON_ADJUST))
    saveas_dismiss(sa);

  return rc;
}

static void saveas_set_actions(wuss_saveas_t *sa)
{
  wuss_dialogue_action_t actions[2];

  actions[0].icon = sa->cancel_icon;
  actions[0].fn   = saveas_action_cancel;
  actions[1].icon = sa->save_icon;
  actions[1].fn   = saveas_action_save;

  (void) wuss_dialogue_set_actions(sa->dialogue, actions, 2);
  wuss_dialogue_set_cancel(sa->dialogue, sa->cancel_icon);
}

/* ----------------------------------------------------------------------- */

/* Icon-set entry for the file icon: "file_<type>" (RISC OS sprite naming,
 * three lowercase hex digits), else the generic "file_xxx". Returns a
 * wuss_ICONPOOL_SET-encoded value, or 0 if neither is loaded. */
static int saveas_file_icon(const wuss_t *wuss, filetype_t filetype)
{
  char name[16];
  int  idx;

  snprintf(name, sizeof(name), "file_%03x", filetype.riscos & 0xFFFu);
  idx = wuss_iconpool_lookup(wuss, name);
  if (idx < 0)
    idx = wuss_iconpool_lookup(wuss, "file_xxx");

  return idx >= 0 ? wuss_ICONPOOL_SET(idx) : 0;
}

/* solve the layout for the current system font, with the option labelled
 * option, or none for NULL: the window size and a box for every item */
static result_t saveas_solve(const wuss_t *wuss,
                             const char   *option,
                             size2d_t     *size,
                             box_t         boxes[SA__LIMIT])
{
  result_t     rc;
  stack_item_t items[SA__LIMIT];
  int          primary;
  box_t        root;

  memcpy(items, saveas_layout, sizeof(items));

  primary = wuss_std_height(wuss, wuss_STD_PRIMARY_BUTTON);

  items[SA_LEAF].axis_size    = wuss_std_height(wuss, wuss_STD_FIELD);
  if (option != NULL)
  {
    items[SA_FIELDS].gap        = SAVEAS_GAP;
    items[SA_OPTION].axis_size  = wuss_STD_GLYPH_SIZE;
    items[SA_OPTION].cross_size =
      wuss_STD_GLYPH_SIZE + wuss_STD_GAP +
      (int) wuss__text_width(wuss_get_font(wuss), option);
  }
  items[SA_BUTTONS].axis_size = primary;
  items[SA_CANCEL].axis_size  =
    MAX(SAVEAS_BUTTON_W, wuss__button_width(wuss, "Cancel",
                                            wuss_STD_SECONDARY_BUTTON_BORDER));
  items[SA_CANCEL].cross_size =
    wuss_std_height(wuss, wuss_STD_SECONDARY_BUTTON);
  items[SA_SAVE].axis_size    =
    MAX(SAVEAS_BUTTON_W, wuss__button_width(wuss, "Save",
                                            wuss_STD_PRIMARY_BUTTON_BORDER));
  items[SA_SAVE].cross_size   = primary;

  rc = stack_smallest(items, SA__LIMIT, size);
  if (rc != result_OK)
    return rc;

  root = (box_t) BOX_POS_SIZE(0, 0, size->w, size->h);
  return stack_solve(items, SA__LIMIT, &root, boxes);
}

/* re-solve for a new system font, then move the icons and refit the window */
static result_t saveas_relayout(wuss_saveas_t *sa)
{
  result_t       rc;
  size2d_t       size;
  box_t          boxes[SA__LIMIT];
  wuss_window_t *window;

  rc = saveas_solve(sa->wuss,
                    sa->option_icon != NULL ?
                    wuss_icon_get_text(sa->option_icon) : NULL,
                    &size, boxes);
  if (rc != result_OK)
    return rc;

  window = wuss_dialogue_window(sa->dialogue);

  rc = wuss_window_resize(window, size);
  if (rc != result_OK)
    return rc;

  rc = wuss_window_set_doc(window, size);
  if (rc != result_OK)
    return rc;

  wuss_icon_set_bbox(window, sa->drag_icon, &boxes[SA_FILE]);
  wuss_icon_set_bbox(window, sa->leaf_icon, &boxes[SA_LEAF]);
  wuss_icon_set_bbox(window, sa->cancel_icon, &boxes[SA_CANCEL]);
  wuss_icon_set_bbox(window, sa->save_icon, &boxes[SA_SAVE]);
  if (sa->option_icon != NULL)
    wuss_icon_set_bbox(window, sa->option_icon, &boxes[SA_OPTION]);

  return result_OK;
}

static result_t saveas_build_icons(wuss_saveas_t *sa,
                                   const char    *leafname,
                                   const box_t    boxes[SA__LIMIT])
{
  result_t         rc;
  wuss_window_t   *window;
  wuss_icon_spec_t specs[4];
  wuss_icon_t     *icons[4];

  window = wuss_dialogue_window(sa->dialogue);
  memset(specs, 0, sizeof(specs));

  specs[0].bbox         = boxes[SA_FILE];
  specs[0].type         = wuss_ICON_TYPE_DRAGGABLE;
  specs[0].u.bitmap.set = saveas_file_icon(sa->wuss, sa->filetype);

  wuss_icon_spec_writable(&specs[1], boxes[SA_LEAF], leafname,
                          SAVEAS_LEAF_SIZE, wuss_ICON_FLAGS_JUSTIFY_CENTRE);
  wuss_icon_spec_action(&specs[2], boxes[SA_CANCEL], "Cancel", 0);
  wuss_icon_spec_action(&specs[3], boxes[SA_SAVE], "Save", 1);

  rc = wuss_icon_create_array(window, specs, 4, icons);
  if (rc != result_OK)
    return rc;

  sa->drag_icon   = icons[0];
  sa->leaf_icon   = icons[1];
  sa->cancel_icon = icons[2];
  sa->save_icon   = icons[3];

  return result_OK;
}

/* The dialogue's own task: forwards every event on its window into
 * wuss_saveas_handle_event. Not autoclose, so it survives the window being
 * closed and reopened as a menu leaf; wuss_saveas_destroy frees it. */
static result_t saveas_task_handle(wuss_window_t      *window,
                                   const wuss_event_t *event,
                                   void               *task_data)
{
  result_t       rc;
  wuss_saveas_t *saveas;

  saveas = task_data;

  if (event->kind == wuss_EVENT_QUIT)
    return result_OK;
  if (event->kind == wuss_EVENT_PRE_CLOSE)
    return wuss_dialogue_handle_pre_close(saveas->dialogue);
  if (event->kind == wuss_EVENT_RELAYOUT)
    return saveas_relayout(saveas);

  /* the owner never sees these events, so report a failed save here */
  if (wuss_saveas_handle_event(saveas, window, event, &rc) &&
      rc != result_OK && rc != result_OOM)
    return wuss_error_report(saveas->wuss, NULL, "Save As",
                             wuss_result_string(rc), wuss_ERROR_KIND_ERROR,
                             wuss_ERROR_BUTTONS_OK, NULL, NULL);

  return rc;
}

result_t wuss_saveas_create(wuss_t                *wuss,
                            const filetype_t      *filetype,
                            const char            *leafname,
                            wuss_saveas_save_fn_t *save_fn,
                            void                  *opaque,
                            wuss_saveas_t        **out)
{
  result_t         rc;
  wuss_saveas_t   *sa;
  size2d_t         size;
  box_t            boxes[SA__LIMIT];
  wuss_task_desc_t desc;

  if (out == NULL || wuss == NULL || save_fn == NULL)
    return result_NULL_ARG;

  sa = wuss->alloc.malloc(sizeof(*sa));
  if (sa == NULL)
    return result_OOM;

  sa->alloc           = wuss->alloc;
  sa->wuss            = wuss;
  sa->task            = NULL;
  sa->dialogue        = NULL;
  sa->filetype        = filetype != NULL ? *filetype : filetype_DATA;
  sa->save_fn         = save_fn;
  sa->bitmap_fn       = NULL;
  sa->option_icon     = NULL;
  sa->opaque          = opaque;
  sa->dir[0]          = '\0';
  sa->flags           = 0;
  sa->save_target.window = NULL;
  sa->save_target.icon   = NULL;

  rc = saveas_solve(wuss, NULL, &size, boxes);
  if (rc != result_OK)
    goto failure;

  desc.handle    = saveas_task_handle;
  desc.task_data = sa;
  desc.name      = "SaveAs";
  rc = wuss_task_create(wuss, &desc, &sa->task);
  if (rc != result_OK)
    goto failure;

  rc = wuss_dialogue_create(sa->task, size, "Save As", NULL, sa,
                            &sa->dialogue);
  if (rc != result_OK)
    goto failure;

  rc = saveas_build_icons(sa, leafname, boxes);
  if (rc != result_OK)
    goto failure;

  saveas_set_actions(sa);

  *out = sa;
  return result_OK;

failure:
  wuss_saveas_destroy(sa);
  return rc;
}

void wuss_saveas_destroy(wuss_saveas_t *doomed)
{
  alloc_t alloc;

  if (doomed == NULL)
    return;

  alloc = doomed->alloc;
  wuss_dialogue_destroy(doomed->dialogue); /* frees the window and its icons */
  wuss_task_destroy(doomed->task);
  alloc.free(doomed);
}

/* ----------------------------------------------------------------------- */

void wuss_saveas_set_leafname(wuss_saveas_t *saveas, const char *leafname)
{
  if (saveas->flags & saveas_FLAG_TRANSFER_ACTIVE)
    return;

  (void) wuss_icon_set_text(wuss_dialogue_window(saveas->dialogue),
                            saveas->leaf_icon, leafname);
}

/* ponytail: the layout keeps its width for "Save"; re-solve it for the label
 * if a longer one is ever wanted */
result_t wuss_saveas_set_save_text(wuss_saveas_t *saveas, const char *text)
{
  return wuss_icon_set_text(wuss_dialogue_window(saveas->dialogue),
                            saveas->save_icon, text != NULL ? text : "Save");
}

void wuss_saveas_set_dir(wuss_saveas_t *saveas, const char *dir)
{
  snprintf(saveas->dir, sizeof(saveas->dir), "%s", dir != NULL ? dir : "");
}

void wuss_saveas_set_filetype(wuss_saveas_t    *saveas,
                              const filetype_t *filetype)
{
  wuss_icon_t *icon;
  int          set;

  saveas->filetype = filetype != NULL ? *filetype : filetype_DATA;

  icon = saveas->drag_icon;
  set  = saveas_file_icon(saveas->wuss, saveas->filetype);
  if (set == icon->spec.u.bitmap.set)
    return;

  icon->spec.u.bitmap.set   = set;
  icon->spec.u.bitmap.image = wuss_iconpool_bitmap(saveas->wuss, set - 1);
  wuss__icon_invalidate(wuss_dialogue_window(saveas->dialogue), icon);
}

void wuss_saveas_set_bitmap_fn(wuss_saveas_t           *saveas,
                               wuss_saveas_bitmap_fn_t *bitmap_fn)
{
  saveas->bitmap_fn = bitmap_fn;
}

result_t wuss_saveas_set_option(wuss_saveas_t *saveas, const char *label)
{
  result_t         rc;
  wuss_window_t   *window;
  wuss_icon_spec_t spec;

  window = wuss_dialogue_window(saveas->dialogue);

  if (saveas->option_icon != NULL)
  {
    rc = wuss_icon_set_text(window, saveas->option_icon, label);
  }
  else
  {
    /* placed by the relayout below */
    wuss_icon_spec_option(&spec, (box_t) BOX_POS_SIZE(0, 0, 0, 0), label);
    rc = wuss_icon_create(window, &spec, &saveas->option_icon);
  }
  if (rc != result_OK)
    return rc;

  return saveas_relayout(saveas);
}

int wuss_saveas_get_option(const wuss_saveas_t *saveas)
{
  return saveas->option_icon != NULL &&
         wuss_icon_get_selected(saveas->option_icon);
}

const char *wuss_saveas_get_path(const wuss_saveas_t *saveas)
{
  return wuss_icon_get_text(saveas->leaf_icon);
}

wuss_window_t *wuss_saveas_window(const wuss_saveas_t *saveas)
{
  return saveas ? wuss_dialogue_window(saveas->dialogue) : NULL;
}

result_t wuss_saveas_open(wuss_saveas_t *saveas)
{
  wuss_window_t *win;
  box_t          content;
  point_t        at;

  win = wuss_dialogue_window(saveas->dialogue);
  wuss_window_get_content_bounds(win, &content);

  /* centred on the pointer, as a RISC OS Save As opened from a key press */
  wuss_get_pointer(saveas->wuss, &at);
  at.x -= (content.x1 - content.x0) / 2;
  at.y -= (content.y1 - content.y0) / 2;

  return wuss_menu_open_window(saveas->task, win, at, NULL);
}

/* ----------------------------------------------------------------------- */

static int saveas_handle_drag_end(wuss_saveas_t      *sa,
                                  const wuss_event_t *event,
                                  result_t           *out_result)
{
  const char       *leafname;
  wuss_data_save_t  payload;
  wuss_msg_target_t target;

  if (sa->flags & saveas_FLAG_TRANSFER_ACTIVE)
    return 1; /* a transfer is already running: ignore this drag */
  if (event->data.drag_end.cancelled || event->data.drag_end.drop == NULL)
    return 1;

  /* the writable holds a full path after a save; send only its leaf */
  leafname = path_leaf(wuss_icon_get_text(sa->leaf_icon));
  memset(&payload, 0, sizeof(payload));
  payload.filetype     = sa->filetype;
  payload.reply_window = wuss_dialogue_window(sa->dialogue);
  payload.ram          = sa->bitmap_fn != NULL;
  strncpy(payload.leafname, leafname, sizeof(payload.leafname) - 1);

  /* over an icon bar icon, the icon's own task is the target */
  target.window = event->data.drag_end.drop;
  target.icon   = event->data.drag_end.drop_icon;

  *out_result = wuss_send_recorded_to(sa->task, &target,
                                      wuss_MESSAGE_DATA_SAVE, &payload,
                                      sizeof(payload), 0, &sa->save_ref);
  if (*out_result == result_OK)
  {
    sa->save_target = target;
    sa->flags      |= saveas_FLAG_TRANSFER_ACTIVE;
    if (event->data.drag_end.button & wuss_BUTTON_ADJUST)
      sa->flags |= saveas_FLAG_KEEP_OPEN;
    else
      sa->flags &= ~saveas_FLAG_KEEP_OPEN;
  }

  return 1;
}

/* A RamFetch: send the target the document as a bitmap. The target owns it
 * once it acknowledges; saveas_handle_bounced frees it otherwise. Any
 * failure ends the transfer. */
static result_t saveas_ram_transmit(wuss_saveas_t *sa)
{
  result_t            rc;
  wuss_ram_transmit_t payload;

  memset(&payload, 0, sizeof(payload));
  strncpy(payload.leafname,
          path_leaf(wuss_icon_get_text(sa->leaf_icon)),
          sizeof(payload.leafname) - 1);

  wuss_hourglass_on(sa->wuss);
  rc = sa->bitmap_fn(&payload.bitmap, sa->opaque);
  wuss_hourglass_off(sa->wuss);
  if (rc != result_OK)
  {
    sa->flags &= ~saveas_FLAG_TRANSFER_ACTIVE;
    return rc;
  }

  rc = wuss_send_recorded_to(sa->task, &sa->save_target,
                             wuss_MESSAGE_RAM_TRANSMIT, &payload,
                             sizeof(payload), 0, &sa->load_ref);
  if (rc != result_OK)
  {
    bitmap_destroy(NULL, payload.bitmap);
    sa->flags &= ~saveas_FLAG_TRANSFER_ACTIVE;
  }

  return rc;
}

/* wuss_EVENT_MESSAGE: a DataSaveAck (path to write to), RamFetch (send a
 * bitmap) or DataLoadAck (transfer complete), or a broadcast this dialogue
 * has no interest in. */
static int saveas_handle_message(wuss_saveas_t      *sa,
                                 const wuss_event_t *event,
                                 result_t           *out_result)
{
  const wuss_message_t *msg;

  msg = event->data.message;

  if ((sa->flags & saveas_FLAG_TRANSFER_ACTIVE) == 0)
    return 0;

  if (msg->action == wuss_MESSAGE_RAM_FETCH && msg->your_ref == sa->save_ref)
  {
    if (sa->bitmap_fn != NULL)
      *out_result = saveas_ram_transmit(sa);
    else
      sa->flags &= ~saveas_FLAG_TRANSFER_ACTIVE;

    return 1;
  }

  if (msg->action == wuss_MESSAGE_DATA_SAVE_ACK &&
     msg->your_ref == sa->save_ref)
  {
    wuss_data_save_ack_t ack;

    if (msg->size < sizeof(ack))
    {
      sa->flags &= ~saveas_FLAG_TRANSFER_ACTIVE;
      return 1;
    }
    memcpy(&ack, msg->data, sizeof(ack));
    ack.path[sizeof(ack.path) - 1] = '\0';

    *out_result = saveas_call_save(sa, ack.path);
    if (*out_result != result_OK)
    {
      sa->flags &= ~saveas_FLAG_TRANSFER_ACTIVE;
      return 1;
    }

    /* a scrap file is not the document's new home: keep the name */
    if (!ack.unsafe)
      (void) wuss_icon_set_text(wuss_dialogue_window(sa->dialogue),
                                sa->leaf_icon, ack.path);
    *out_result = wuss_send_recorded_to(sa->task, &sa->save_target,
                                        wuss_MESSAGE_DATA_LOAD, ack.path,
                                        strlen(ack.path) + 1, 0,
                                        &sa->load_ref);
    if (*out_result != result_OK)
      sa->flags &= ~saveas_FLAG_TRANSFER_ACTIVE;

    return 1;
  }

  /* wuss_acknowledge of our DataLoad: the transfer is complete */
  if (msg->action == wuss_MESSAGE_DATA_LOAD_ACK &&
     msg->your_ref == sa->load_ref)
  {
    sa->flags &= ~saveas_FLAG_TRANSFER_ACTIVE;
    if ((sa->flags & saveas_FLAG_KEEP_OPEN) == 0)
      saveas_dismiss(sa);

    return 1;
  }

  return 0;
}

/* wuss_EVENT_MESSAGE_BOUNCED: silently abandon whichever half of the
 * transfer failed to reach its target. */
static int saveas_handle_bounced(wuss_saveas_t      *sa,
                                 const wuss_event_t *event)
{
  const wuss_message_t *msg;

  msg = event->data.message;

  if ((sa->flags & saveas_FLAG_TRANSFER_ACTIVE) == 0)
    return 0;
  if (msg->my_ref != sa->save_ref && msg->my_ref != sa->load_ref)
    return 0;

  /* a refused bitmap is still ours. ponytail: a bounce to a destroyed
   * dialogue is dropped, leaking it; free it in the queue purge if seen */
  if (msg->action == wuss_MESSAGE_RAM_TRANSMIT &&
      msg->size >= sizeof(wuss_ram_transmit_t))
    bitmap_destroy(NULL, ((const wuss_ram_transmit_t *) msg->data)->bitmap);

  sa->flags &= ~saveas_FLAG_TRANSFER_ACTIVE;

  return 1;
}

int wuss_saveas_handle_event(wuss_saveas_t      *saveas,
                             wuss_window_t      *window,
                             const wuss_event_t *event,
                             result_t           *out_result)
{
  if (out_result != NULL)
    *out_result = result_OK;

  if (saveas == NULL || event == NULL || out_result == NULL)
    return 0;

  /* wuss_EVENT_MESSAGE_BOUNCED and the DataLoadAck are task-view (window ==
   * NULL); every other kind this component handles is delivered to its own
   * window. */
  if (event->kind != wuss_EVENT_MESSAGE_BOUNCED &&
     window != wuss_dialogue_window(saveas->dialogue) &&
     !(event->kind == wuss_EVENT_MESSAGE && window == NULL))
    return 0;

  switch (event->kind)
  {
  case wuss_EVENT_ICON:
    return wuss_dialogue_handle_icon(saveas->dialogue, event, out_result);

  case wuss_EVENT_KEY:
    return wuss_dialogue_handle_key(saveas->dialogue, event, out_result);

  case wuss_EVENT_DRAG_END:
    return saveas_handle_drag_end(saveas, event, out_result);

  case wuss_EVENT_MESSAGE:
    return saveas_handle_message(saveas, event, out_result);

  case wuss_EVENT_MESSAGE_BOUNCED:
    return saveas_handle_bounced(saveas, event);

  default:
    return 0;
  }
}
