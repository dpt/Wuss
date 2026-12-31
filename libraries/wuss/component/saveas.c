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
#include "../menu.h"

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

/* saveas_box_t::flags bits */
enum
{
  saveas_FLAG_TRANSFER_ACTIVE = 1u << 0,
  saveas_FLAG_KEEP_OPEN       = 1u << 1, /* set from the drag's button: an
                                          * ADJUST drag-save leaves the
                                          * dialogue open for a repeat save, a
                                          * SELECT one closes it once the
                                          * transfer completes */
  saveas_FLAG_UNSAFE          = 1u << 2  /* sender's save_fn is writing a
                                          * scrap file */
};

/* The one dialogue a wuss_t shows for every wuss_saveas_t (wuss_t::saveas):
 * made with the first handle, freed with the last. It shows one handle, its
 * "current", at a time; switching copies the writable and option back into
 * the handle it leaves. */
typedef struct wuss__saveas
{
  alloc_t                  alloc;   /* copied hooks; wuss_t itself not retained */
  wuss_t                  *wuss;
  wuss_task_t             *task;
  wuss_dialogue_t         *dialogue;
  wuss_icon_t             *drag_icon;
  wuss_icon_t             *leaf_icon;
  wuss_icon_t             *cancel_icon;
  wuss_icon_t             *save_icon;
  wuss_icon_t             *option_icon; /* NULL while current has none */

  wuss_saveas_t           *handles; /* every handle, linked by next */
  wuss_saveas_t           *current; /* the one shown; NULL for none */

  /* Transfer state; saveas_FLAG_TRANSFER_ACTIVE gates a fresh drag from
   * starting a second one and gates a stray reply after a bounce. sender is
   * the handle whose document is going, which need not stay current.
   * save_target is the window, and icon if any (an icon bar icon), the
   * DataSave was addressed to -- the DataLoad that follows must go back to
   * the same place, since a wuss_task_t has no single "the" window to derive
   * it from. */
  unsigned int             flags; /* saveas_FLAG_* */
  wuss_saveas_t           *sender;
  wuss_msg_target_t        save_target;
  unsigned int             save_ref;
  unsigned int             load_ref;
}
saveas_box_t;

/* The struct is opaque outside this file, unlike wuss_dialogue/wuss_info --
 * no other component composes with it, so nothing needs its layout. One
 * caller's document: what the shared dialogue shows and does while it is
 * the box's current. */
struct wuss_saveas
{
  saveas_box_t            *box;
  wuss_saveas_t           *next;
  const wuss_menu_item_t  *item;    /* see wuss_saveas_attach; NULL for none */
  filetype_t               filetype;
  wuss_saveas_save_fn_t   *save_fn;
  wuss_saveas_bitmap_fn_t *bitmap_fn; /* NULL: files only */
  void                    *opaque;
  char                     dir[DPTLIB_MAXPATH]; /* Save puts a bare leaf here;
                                                 * "" for none */
  char                     leafname[SAVEAS_LEAF_SIZE]; /* the writable, while
                                                 * not current */
  char                     title[32];
  char                     save_text[16];
  char                     option[32]; /* "" for none */
  int                      option_on;  /* while not current */
  int                      option_disabled;
};

/* ----------------------------------------------------------------------- */

/* Dismiss the dialogue: shown as a menu leaf, close the whole chain (as a
 * RISC OS save box does on completion); standalone, just hide it. */
static void saveas_dismiss(saveas_box_t *box)
{
  if (wuss__menu_contains(box->wuss, wuss_dialogue_window(box->dialogue)))
    wuss__menu_abandon(box->wuss);
  else
    (void) wuss_dialogue_hide(box->dialogue);
}

/* Writing a file can take a while: show the hourglass meanwhile. */
static result_t saveas_call_save(wuss_saveas_t *sa, const char *path)
{
  result_t rc;

  wuss_hourglass_on(sa->box->wuss);
  rc = sa->save_fn(path, sa->opaque);
  wuss_hourglass_off(sa->box->wuss);

  return rc;
}

/* Set sa's leafname: in the writable if sa is shown, else kept for when it
 * is. */
static void saveas_put_leafname(wuss_saveas_t *sa, const char *leafname)
{
  saveas_box_t *box;

  box = sa->box;
  if (box->current == sa)
    (void) wuss_icon_set_text(wuss_dialogue_window(box->dialogue),
                              box->leaf_icon, leafname);
  else
    snprintf(sa->leafname, sizeof(sa->leafname), "%s",
             leafname != NULL ? leafname : "");
}

static result_t saveas_action_cancel(wuss_button_t button, void *opaque)
{
  saveas_box_t *box;

  box = opaque;
  box->flags &= ~saveas_FLAG_TRANSFER_ACTIVE;

  /* ADJUST cancels any transfer but leaves the dialogue open, as on RISC OS */
  if (!(button & wuss_BUTTON_ADJUST))
    saveas_dismiss(box);

  return result_OK;
}

static result_t saveas_action_save(wuss_button_t button, void *opaque)
{
  result_t       rc;
  saveas_box_t  *box;
  wuss_saveas_t *sa;
  const char    *path;
  char           joined[DPTLIB_MAXPATH];

  box = opaque;
  sa  = box->current;
  if (sa == NULL)
    return result_OK;

  /* A bare leaf goes in the directory set by wuss_saveas_set_dir. With none
   * set it has nowhere to go: the user must drag the icon to a directory
   * instead, so say so and leave the dialogue open. */
  path = wuss_icon_get_text(box->leaf_icon);
  if (!path_is_full(path))
  {
    if (sa->dir[0] == '\0' || !path_leaf_valid(path))
      return wuss_error_report(box->wuss, NULL, "Save As",
                               "To save, drag the icon to a directory "
                               "display.",
                               wuss_ERROR_KIND_INFO, wuss_ERROR_BUTTONS_OK,
                               NULL, NULL);
    if (!path_join(sa->dir, path, joined, sizeof(joined)))
      return result_BAD_ARG;
    path = joined;
  }

  rc = saveas_call_save(sa, path);

  /* ADJUST keeps the dialogue (and any menu chain holding it) open, as does
   * a failed save */
  if (rc == result_OK && !(button & wuss_BUTTON_ADJUST))
    saveas_dismiss(box);

  return rc;
}

static void saveas_set_actions(saveas_box_t *box)
{
  wuss_dialogue_action_t actions[2];

  actions[0].icon = box->cancel_icon;
  actions[0].fn   = saveas_action_cancel;
  actions[1].icon = box->save_icon;
  actions[1].fn   = saveas_action_save;

  (void) wuss_dialogue_set_actions(box->dialogue, actions, 2);
  wuss_dialogue_set_cancel(box->dialogue, box->cancel_icon);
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
static result_t saveas_relayout(saveas_box_t *box)
{
  result_t       rc;
  size2d_t       size;
  box_t          boxes[SA__LIMIT];
  wuss_window_t *window;

  rc = saveas_solve(box->wuss,
                    box->option_icon != NULL ?
                    wuss_icon_get_text(box->option_icon) : NULL,
                    &size, boxes);
  if (rc != result_OK)
    return rc;

  window = wuss_dialogue_window(box->dialogue);

  rc = wuss_window_resize(window, size);
  if (rc != result_OK)
    return rc;

  rc = wuss_window_set_doc(window, size);
  if (rc != result_OK)
    return rc;

  wuss_icon_set_bbox(window, box->drag_icon, &boxes[SA_FILE]);
  wuss_icon_set_bbox(window, box->leaf_icon, &boxes[SA_LEAF]);
  wuss_icon_set_bbox(window, box->cancel_icon, &boxes[SA_CANCEL]);
  wuss_icon_set_bbox(window, box->save_icon, &boxes[SA_SAVE]);
  if (box->option_icon != NULL)
    wuss_icon_set_bbox(window, box->option_icon, &boxes[SA_OPTION]);

  return result_OK;
}

static result_t saveas_build_icons(saveas_box_t *box,
                                   const box_t   boxes[SA__LIMIT])
{
  result_t         rc;
  wuss_window_t   *window;
  wuss_icon_spec_t specs[4];
  wuss_icon_t     *icons[4];

  window = wuss_dialogue_window(box->dialogue);
  memset(specs, 0, sizeof(specs));

  specs[0].bbox         = boxes[SA_FILE];
  specs[0].type         = wuss_ICON_TYPE_DRAGGABLE;
  specs[0].u.bitmap.set = 0; /* set as a handle is shown */

  wuss_icon_spec_writable(&specs[1], boxes[SA_LEAF], "",
                          SAVEAS_LEAF_SIZE, wuss_ICON_FLAGS_JUSTIFY_CENTRE);
  wuss_icon_spec_action(&specs[2], boxes[SA_CANCEL], "Cancel", 0);
  wuss_icon_spec_action(&specs[3], boxes[SA_SAVE], "Save", 1);

  rc = wuss_icon_create_array(window, specs, 4, icons);
  if (rc != result_OK)
    return rc;

  box->drag_icon   = icons[0];
  box->leaf_icon   = icons[1];
  box->cancel_icon = icons[2];
  box->save_icon   = icons[3];

  return result_OK;
}

/* Redraw the file icon for filetype. */
static void saveas_show_filetype(saveas_box_t *box, filetype_t filetype)
{
  wuss_icon_t *icon;
  int          set;

  icon = box->drag_icon;
  set  = saveas_file_icon(box->wuss, filetype);
  if (set == icon->spec.u.bitmap.set)
    return;

  icon->spec.u.bitmap.set   = set;
  icon->spec.u.bitmap.image = set != 0 ?
                              wuss_iconpool_bitmap(box->wuss, set - 1) : NULL;
  wuss__icon_invalidate(wuss_dialogue_window(box->dialogue), icon);
}

/* Give the dialogue the option of sa, the current handle: add, relabel or
 * remove the option button, then refit. */
static result_t saveas_show_option(saveas_box_t *box, wuss_saveas_t *sa)
{
  result_t         rc;
  wuss_window_t   *window;
  wuss_icon_spec_t spec;

  window = wuss_dialogue_window(box->dialogue);

  if (sa->option[0] == '\0')
  {
    if (box->option_icon == NULL)
      return result_OK;
    wuss_icon_destroy(window, box->option_icon);
    box->option_icon = NULL;
  }
  else
  {
    if (box->option_icon != NULL)
    {
      rc = wuss_icon_set_text(window, box->option_icon, sa->option);
    }
    else
    {
      /* placed by the relayout below */
      wuss_icon_spec_option(&spec, (box_t) BOX_POS_SIZE(0, 0, 0, 0),
                            sa->option);
      rc = wuss_icon_create(window, &spec, &box->option_icon);
    }
    if (rc != result_OK)
      return rc;
    wuss_icon_set_selected(window, box->option_icon, sa->option_on);
    wuss_icon_set_disabled(window, box->option_icon, sa->option_disabled);
  }

  return saveas_relayout(box);
}

/* Make sa the handle the dialogue shows, keeping the writable and option of
 * the one it leaves. */
static result_t saveas_show(saveas_box_t *box, wuss_saveas_t *sa)
{
  wuss_window_t *window;
  wuss_saveas_t *was;

  if (box->current == sa)
    return result_OK;

  was = box->current;
  if (was != NULL)
  {
    snprintf(was->leafname, sizeof(was->leafname), "%s",
             wuss_icon_get_text(box->leaf_icon));
    was->option_on = box->option_icon != NULL &&
                     wuss_icon_get_selected(box->option_icon);
  }

  box->current = sa;

  window = wuss_dialogue_window(box->dialogue);
  wuss_window_set_title(window, sa->title);
  (void) wuss_icon_set_text(window, box->leaf_icon, sa->leafname);
  (void) wuss_icon_set_text(window, box->save_icon, sa->save_text);
  saveas_show_filetype(box, sa->filetype);

  return saveas_show_option(box, sa);
}

/* wuss_EVENT_PRE_SHOW: a menu row is about to show the dialogue. Show the
 * handle attached to that row, then let the row open. */
static result_t saveas_pre_show(saveas_box_t *box, const wuss_event_t *event)
{
  result_t                rc;
  struct wuss__menu      *handle;
  const wuss_menu_item_t *item;
  wuss_saveas_t          *sa;

  handle = event->data.pre_show.handle;
  if (handle == NULL)
    return result_OK; /* not a flagged row: it shows anyway */

  item = &handle->menu->items[event->data.pre_show.index];
  for (sa = box->handles; sa != NULL; sa = sa->next)
    if (sa->item == item)
    {
      rc = saveas_show(box, sa);
      if (rc != result_OK)
        return rc;
      break;
    }

  return wuss_menu_open_window_now(handle, event->data.pre_show.index);
}

/* The dialogue's own task: forwards every event on its window into
 * saveas_event. Not autoclose, so it survives the window being closed and
 * reopened as a menu leaf; the last wuss_saveas_destroy frees it. */
static int saveas_event(saveas_box_t       *box,
                        wuss_window_t      *window,
                        const wuss_event_t *event,
                        result_t           *out_result);

static void saveas_drag_tick(saveas_box_t *box);

static result_t saveas_task_handle(wuss_window_t      *window,
                                   const wuss_event_t *event,
                                   void               *task_data)
{
  result_t      rc;
  saveas_box_t *box;

  box = task_data;

  if (event->kind == wuss_EVENT_QUIT)
    return result_OK;
  if (event->kind == wuss_EVENT_PRE_CLOSE)
    return wuss_dialogue_handle_pre_close(box->dialogue);
  if (event->kind == wuss_EVENT_RELAYOUT)
    return saveas_relayout(box);
  if (event->kind == wuss_EVENT_PRE_SHOW)
    return saveas_pre_show(box, event);
  if (event->kind == wuss_EVENT_IDLE)
  {
    saveas_drag_tick(box);
    return result_OK;
  }

  /* the owner never sees these events, so report a failed save here */
  rc = result_OK;
  if (saveas_event(box, window, event, &rc) &&
      rc != result_OK && rc != result_OOM)
    return wuss_error_report(box->wuss, NULL, "Save As",
                             wuss_result_string(rc), wuss_ERROR_KIND_ERROR,
                             wuss_ERROR_BUTTONS_OK, NULL, NULL);

  return rc;
}

static void saveas_box_destroy(saveas_box_t *doomed)
{
  alloc_t alloc;

  if (doomed == NULL)
    return;

  alloc = doomed->alloc;
  wuss_dialogue_destroy(doomed->dialogue); /* frees the window and its icons */
  wuss_task_destroy(doomed->task);
  alloc.free(doomed);
}

/* The wuss_t's dialogue, made if it has none. */
static result_t saveas_box_get(wuss_t *wuss, saveas_box_t **out)
{
  result_t         rc;
  saveas_box_t    *box;
  size2d_t         size;
  box_t            boxes[SA__LIMIT];
  wuss_task_desc_t desc;
  wuss_task_t     *parent;

  if (wuss->saveas != NULL)
  {
    *out = wuss->saveas;
    return result_OK;
  }

  box = wuss->alloc.malloc(sizeof(*box));
  if (box == NULL)
    return result_OOM;

  memset(box, 0, sizeof(*box));
  box->alloc = wuss->alloc;
  box->wuss  = wuss;

  rc = saveas_solve(wuss, NULL, &size, boxes);
  if (rc != result_OK)
    goto failure;

  desc.handle    = saveas_task_handle;
  desc.task_data = box;
  desc.name      = "SaveAs";
  /* The box is shared by every app, so its task has no parent. Parented
   * to the app that made it first, it would be reaped with that app while
   * other apps' handles still point at its window. */
  parent            = wuss->task_parent;
  wuss->task_parent = NULL;
  rc = wuss_task_create(wuss, &desc, &box->task);
  wuss->task_parent = parent;
  if (rc != result_OK)
    goto failure;

  rc = wuss_dialogue_create(box->task, size, "Save As", NULL, box,
                            &box->dialogue);
  if (rc != result_OK)
    goto failure;

  rc = saveas_build_icons(box, boxes);
  if (rc != result_OK)
    goto failure;

  saveas_set_actions(box);

  wuss->saveas = box;
  *out         = box;
  return result_OK;

failure:
  saveas_box_destroy(box);
  return rc;
}

result_t wuss_saveas_create(wuss_t                *wuss,
                            const filetype_t      *filetype,
                            const char            *leafname,
                            wuss_saveas_save_fn_t *save_fn,
                            void                  *opaque,
                            wuss_saveas_t        **out)
{
  result_t       rc;
  saveas_box_t  *box;
  wuss_saveas_t *sa;

  if (out == NULL || wuss == NULL || save_fn == NULL)
    return result_NULL_ARG;

  rc = saveas_box_get(wuss, &box);
  if (rc != result_OK)
    return rc;

  sa = box->alloc.malloc(sizeof(*sa));
  if (sa == NULL)
  {
    if (box->handles == NULL)
    {
      saveas_box_destroy(box);
      wuss->saveas = NULL;
    }
    return result_OOM;
  }

  memset(sa, 0, sizeof(*sa));
  sa->box      = box;
  sa->filetype = filetype != NULL ? *filetype : filetype_DATA;
  sa->save_fn  = save_fn;
  sa->opaque   = opaque;
  snprintf(sa->leafname, sizeof(sa->leafname), "%s",
           leafname != NULL ? leafname : "");
  strcpy(sa->title, "Save As");
  strcpy(sa->save_text, "Save");

  sa->next     = box->handles;
  box->handles = sa;

  /* the first handle shows at once, so a lone one needs no switching */
  if (box->current == NULL)
    (void) saveas_show(box, sa);

  *out = sa;
  return result_OK;
}

void wuss_saveas_destroy(wuss_saveas_t *doomed)
{
  saveas_box_t   *box;
  wuss_saveas_t **link;

  if (doomed == NULL)
    return;

  box = doomed->box;

  for (link = &box->handles; *link != NULL; link = &(*link)->next)
    if (*link == doomed)
    {
      *link = doomed->next;
      break;
    }

  if (box->sender == doomed)
  {
    box->flags  &= ~saveas_FLAG_TRANSFER_ACTIVE;
    box->sender  = NULL;
  }
  if (box->current == doomed)
  {
    if (!(wuss_dialogue_window(box->dialogue)->flags & wuss_WINDOW_HIDDEN))
      saveas_dismiss(box);
    box->current = NULL;
  }

  box->alloc.free(doomed);

  if (box->handles == NULL)
  {
    box->wuss->saveas = NULL;
    saveas_box_destroy(box);
  }
}

/* ----------------------------------------------------------------------- */

void wuss_saveas_set_leafname(wuss_saveas_t *saveas, const char *leafname)
{
  if ((saveas->box->flags & saveas_FLAG_TRANSFER_ACTIVE) &&
      saveas->box->sender == saveas)
    return;

  saveas_put_leafname(saveas, leafname);
}

/* ponytail: the layout keeps its width for "Save"; re-solve it for the label
 * if a longer one is ever wanted */
result_t wuss_saveas_set_save_text(wuss_saveas_t *saveas, const char *text)
{
  saveas_box_t *box;

  box = saveas->box;
  snprintf(saveas->save_text, sizeof(saveas->save_text), "%s",
           text != NULL ? text : "Save");
  if (box->current != saveas)
    return result_OK;

  return wuss_icon_set_text(wuss_dialogue_window(box->dialogue),
                            box->save_icon, saveas->save_text);
}

void wuss_saveas_set_title(wuss_saveas_t *saveas, const char *title)
{
  saveas_box_t *box;

  box = saveas->box;
  snprintf(saveas->title, sizeof(saveas->title), "%s",
           title != NULL ? title : "Save As");
  if (box->current == saveas)
    wuss_window_set_title(wuss_dialogue_window(box->dialogue), saveas->title);
}

void wuss_saveas_set_dir(wuss_saveas_t *saveas, const char *dir)
{
  snprintf(saveas->dir, sizeof(saveas->dir), "%s", dir != NULL ? dir : "");
}

void wuss_saveas_set_filetype(wuss_saveas_t    *saveas,
                              const filetype_t *filetype)
{
  saveas->filetype = filetype != NULL ? *filetype : filetype_DATA;
  if (saveas->box->current == saveas)
    saveas_show_filetype(saveas->box, saveas->filetype);
}

void wuss_saveas_set_bitmap_fn(wuss_saveas_t           *saveas,
                               wuss_saveas_bitmap_fn_t *bitmap_fn)
{
  saveas->bitmap_fn = bitmap_fn;
}

result_t wuss_saveas_set_option(wuss_saveas_t *saveas, const char *label)
{
  saveas_box_t *box;

  box = saveas->box;
  snprintf(saveas->option, sizeof(saveas->option), "%s",
           label != NULL ? label : "");
  if (box->current != saveas)
    return result_OK;

  /* a relabel keeps the button's state */
  saveas->option_on = box->option_icon != NULL &&
                      wuss_icon_get_selected(box->option_icon);
  return saveas_show_option(box, saveas);
}

void wuss_saveas_set_option_disabled(wuss_saveas_t *saveas, int disabled)
{
  saveas_box_t *box;

  box = saveas->box;
  saveas->option_disabled = disabled;
  if (box->current == saveas && box->option_icon != NULL)
    wuss_icon_set_disabled(wuss_dialogue_window(box->dialogue),
                           box->option_icon, disabled);
}

int wuss_saveas_get_option(const wuss_saveas_t *saveas)
{
  const saveas_box_t *box;

  box = saveas->box;
  if (box->current != saveas)
    return saveas->option[0] != '\0' && saveas->option_on;

  return box->option_icon != NULL && wuss_icon_get_selected(box->option_icon);
}

const char *wuss_saveas_get_path(const wuss_saveas_t *saveas)
{
  const saveas_box_t *box;

  box = saveas->box;
  if (box->current != saveas)
    return saveas->leafname;

  return wuss_icon_get_text(box->leaf_icon);
}

int wuss_saveas_is_unsafe(const wuss_saveas_t *saveas)
{
  const saveas_box_t *box;

  box = saveas->box;
  return (box->flags & saveas_FLAG_UNSAFE) != 0 && box->sender == saveas;
}

wuss_window_t *wuss_saveas_window(const wuss_saveas_t *saveas)
{
  return saveas ? wuss_dialogue_window(saveas->box->dialogue) : NULL;
}

void wuss_saveas_attach(wuss_saveas_t *saveas, wuss_menu_item_t *item)
{
  item->window  = wuss_saveas_window(saveas);
  item->flags  |= wuss_MENU_ITEM_PRE_OPEN;
  saveas->item  = item;
}

result_t wuss_saveas_open(wuss_saveas_t *saveas)
{
  result_t       rc;
  saveas_box_t  *box;
  wuss_window_t *win;
  box_t          content;
  point_t        at;

  box = saveas->box;

  rc = saveas_show(box, saveas);
  if (rc != result_OK)
    return rc;

  win = wuss_dialogue_window(box->dialogue);
  wuss_window_get_content_bounds(win, &content);

  /* centred on the pointer, as a RISC OS Save As opened from a key press */
  wuss_get_pointer(box->wuss, &at);
  at.x -= (content.x1 - content.x0) / 2;
  at.y -= (content.y1 - content.y0) / 2;

  return wuss_menu_open_window(box->task, win, at, NULL);
}

/* ----------------------------------------------------------------------- */

void wuss_saveas_set_drop_shape_fn(wuss_t                      *wuss,
                                   wuss_saveas_drop_shape_fn_t *fn)
{
  wuss->saveas_drop_shape = fn;
}

/* Once a frame: during a drag of the file icon, show what a drop here would
 * do. */
static void saveas_drag_tick(saveas_box_t *box)
{
  wuss_window_t             *win;
  const wuss_window_t       *over;
  const wuss_iconbar_icon_t *icon;
  int                        nowhere;
  wuss_pointer_shape_t       shape;

  win = wuss_dialogue_window(box->dialogue);
  if (box->wuss->drag.window != win || box->current == NULL)
    return;

  over    = wuss_get_pointer_window(box->wuss);
  icon    = wuss_get_pointer_iconbar_icon(box->wuss);
  nowhere = over == NULL;
#ifdef WUSS_ICONBAR
  /* only the bar's icons have a task to save to */
  if (over == box->wuss->iconbar.window && icon == NULL)
    nowhere = 1;
#endif

  shape = wuss_POINTER_SHAPE_ARROW; /* the drag's own grab */
  if (nowhere)
    shape = wuss_POINTER_SHAPE_NO_ENTRY;
  else if (over != win && box->wuss->saveas_drop_shape != NULL)
    shape = box->wuss->saveas_drop_shape(over, icon, box->current->filetype);

  wuss_window_set_pointer(win, shape);
}

static int saveas_handle_drag_end(saveas_box_t       *box,
                                  const wuss_event_t *event,
                                  result_t           *out_result)
{
  wuss_saveas_t    *sa;
  const char       *leafname;
  wuss_data_save_t  payload;
  wuss_msg_target_t target;

  wuss_window_set_pointer(wuss_dialogue_window(box->dialogue),
                          wuss_POINTER_SHAPE_ARROW);

  if (box->flags & saveas_FLAG_TRANSFER_ACTIVE)
    return 1; /* a transfer is already running: ignore this drag */
  if (event->data.drag_end.cancelled || event->data.drag_end.drop == NULL)
    return 1;
  sa = box->current;
  if (sa == NULL)
    return 1;

  /* the writable holds a full path after a save; send only its leaf */
  leafname = path_leaf(wuss_icon_get_text(box->leaf_icon));
  memset(&payload, 0, sizeof(payload));
  payload.filetype     = sa->filetype;
  payload.reply_window = wuss_dialogue_window(box->dialogue);
  payload.ram          = sa->bitmap_fn != NULL;
  strncpy(payload.leafname, leafname, sizeof(payload.leafname) - 1);

  /* over an icon bar icon, the icon's own task is the target */
  target.window = event->data.drag_end.drop;
  target.icon   = event->data.drag_end.drop_icon;

  *out_result = wuss_send_recorded_to(box->task, &target,
                                      wuss_MESSAGE_DATA_SAVE, &payload,
                                      sizeof(payload), 0, &box->save_ref);
  if (*out_result == result_OK)
  {
    box->sender      = sa;
    box->save_target = target;
    box->flags      |= saveas_FLAG_TRANSFER_ACTIVE;
    if (event->data.drag_end.button & wuss_BUTTON_ADJUST)
      box->flags |= saveas_FLAG_KEEP_OPEN;
    else
      box->flags &= ~saveas_FLAG_KEEP_OPEN;
  }

  return 1;
}

/* A RamFetch: send the target the document as a bitmap. The target owns it
 * once it acknowledges; saveas_handle_bounced frees it otherwise. Any
 * failure ends the transfer. */
static result_t saveas_ram_transmit(saveas_box_t *box)
{
  result_t            rc;
  wuss_saveas_t      *sa;
  wuss_ram_transmit_t payload;

  sa = box->sender;

  memset(&payload, 0, sizeof(payload));
  strncpy(payload.leafname, path_leaf(wuss_saveas_get_path(sa)),
          sizeof(payload.leafname) - 1);

  wuss_hourglass_on(box->wuss);
  rc = sa->bitmap_fn(&payload.bitmap, sa->opaque);
  wuss_hourglass_off(box->wuss);
  if (rc != result_OK)
  {
    box->flags &= ~saveas_FLAG_TRANSFER_ACTIVE;
    return rc;
  }

  rc = wuss_send_recorded_to(box->task, &box->save_target,
                             wuss_MESSAGE_RAM_TRANSMIT, &payload,
                             sizeof(payload), 0, &box->load_ref);
  if (rc != result_OK)
  {
    bitmap_destroy(NULL, payload.bitmap);
    box->flags &= ~saveas_FLAG_TRANSFER_ACTIVE;
  }

  return rc;
}

/* wuss_EVENT_MESSAGE: a DataSaveAck (path to write to), RamFetch (send a
 * bitmap) or DataLoadAck (transfer complete), or a broadcast this dialogue
 * has no interest in. */
static int saveas_handle_message(saveas_box_t       *box,
                                 const wuss_event_t *event,
                                 result_t           *out_result)
{
  const wuss_message_t *msg;
  wuss_saveas_t        *sa;

  msg = event->data.message;

  if ((box->flags & saveas_FLAG_TRANSFER_ACTIVE) == 0)
    return 0;

  sa = box->sender;

  if (msg->action == wuss_MESSAGE_RAM_FETCH && msg->your_ref == box->save_ref)
  {
    if (sa->bitmap_fn != NULL)
      *out_result = saveas_ram_transmit(box);
    else
      box->flags &= ~saveas_FLAG_TRANSFER_ACTIVE;

    return 1;
  }

  if (msg->action == wuss_MESSAGE_DATA_SAVE_ACK &&
     msg->your_ref == box->save_ref)
  {
    wuss_data_save_ack_t ack;

    if (msg->size < sizeof(ack))
    {
      box->flags &= ~saveas_FLAG_TRANSFER_ACTIVE;
      return 1;
    }
    memcpy(&ack, msg->data, sizeof(ack));
    ack.path[sizeof(ack.path) - 1] = '\0';

    if (ack.unsafe)
      box->flags |= saveas_FLAG_UNSAFE;
    *out_result = saveas_call_save(sa, ack.path);
    box->flags &= ~saveas_FLAG_UNSAFE;
    if (*out_result != result_OK)
    {
      box->flags &= ~saveas_FLAG_TRANSFER_ACTIVE;
      return 1;
    }

    /* a scrap file is not the document's new home: keep the name */
    if (!ack.unsafe)
      saveas_put_leafname(sa, ack.path);
    *out_result = wuss_send_recorded_to(box->task, &box->save_target,
                                        wuss_MESSAGE_DATA_LOAD, ack.path,
                                        strlen(ack.path) + 1, 0,
                                        &box->load_ref);
    if (*out_result != result_OK)
      box->flags &= ~saveas_FLAG_TRANSFER_ACTIVE;

    return 1;
  }

  /* wuss_acknowledge of our DataLoad: the transfer is complete */
  if (msg->action == wuss_MESSAGE_DATA_LOAD_ACK &&
     msg->your_ref == box->load_ref)
  {
    box->flags &= ~saveas_FLAG_TRANSFER_ACTIVE;
    if ((box->flags & saveas_FLAG_KEEP_OPEN) == 0 && box->current == sa)
      saveas_dismiss(box);

    return 1;
  }

  return 0;
}

/* wuss_EVENT_MESSAGE_BOUNCED: silently abandon whichever half of the
 * transfer failed to reach its target. */
static int saveas_handle_bounced(saveas_box_t       *box,
                                 const wuss_event_t *event)
{
  const wuss_message_t *msg;

  msg = event->data.message;

  if ((box->flags & saveas_FLAG_TRANSFER_ACTIVE) == 0)
    return 0;
  if (msg->my_ref != box->save_ref && msg->my_ref != box->load_ref)
    return 0;

  /* a refused bitmap is still ours. ponytail: a bounce to a destroyed
   * dialogue is dropped, leaking it; free it in the queue purge if seen */
  if (msg->action == wuss_MESSAGE_RAM_TRANSMIT &&
      msg->size >= sizeof(wuss_ram_transmit_t))
    bitmap_destroy(NULL, ((const wuss_ram_transmit_t *) msg->data)->bitmap);

  box->flags &= ~saveas_FLAG_TRANSFER_ACTIVE;

  return 1;
}

static int saveas_event(saveas_box_t       *box,
                        wuss_window_t      *window,
                        const wuss_event_t *event,
                        result_t           *out_result)
{
  /* wuss_EVENT_MESSAGE_BOUNCED and the DataLoadAck are task-view (window ==
   * NULL); every other kind this component handles is delivered to its own
   * window. */
  if (event->kind != wuss_EVENT_MESSAGE_BOUNCED &&
     window != wuss_dialogue_window(box->dialogue) &&
     !(event->kind == wuss_EVENT_MESSAGE && window == NULL))
    return 0;

  switch (event->kind)
  {
  case wuss_EVENT_ICON:
    return wuss_dialogue_handle_icon(box->dialogue, event, out_result);

  case wuss_EVENT_KEY:
    return wuss_dialogue_handle_key(box->dialogue, event, out_result);

  case wuss_EVENT_DRAG_END:
    return saveas_handle_drag_end(box, event, out_result);

  case wuss_EVENT_MESSAGE:
    return saveas_handle_message(box, event, out_result);

  case wuss_EVENT_MESSAGE_BOUNCED:
    return saveas_handle_bounced(box, event);

  default:
    return 0;
  }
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

  return saveas_event(saveas->box, window, event, out_result);
}
