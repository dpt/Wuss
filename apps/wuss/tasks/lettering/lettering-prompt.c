/* wuss/tasks/lettering/lettering-prompt.c -- Lettering's one-field boxes */

#ifdef WUSS_APP

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef FORTIFY
#include "fortify/fortify.h"
#endif

#include "base/utils.h"
#include "geom/box.h"
#include "geom/stack.h"
#include "wuss/component/dialogue.h"
#include "wuss/icon.h"
#include "wuss/icon-spec.h"
#include "wuss/menu.h"
#include "wuss/task.h"
#include "wuss/window.h"

#include "../common/common.h"
#include "lettering-prompt.h"

/* ----------------------------------------------------------------------- */

#define LP_SHOW 40 /* the field is this many "n"s wide */

/* icons, in creation order */
enum
{
  LP_ICON_FIELD,
  LP_ICON_CANCEL,
  LP_ICON_OK,
  LP_ICON__COUNT
};

/* layout items, in creation order. See docs/windowing/wuss-layout.md */
enum
{
  LP_ST_ROOT,
  LP_ST_FIELD_ROW,
  LP_ST_FIELD,
  LP_ST_BUTTONS,
  LP_ST_SPACER,
  LP_ST_CANCEL,
  LP_ST_OK,
  LP_ST__LIMIT
};

/* sizes are zero here: letteringprompt_layout sets them from the font */
static const stack_item_t g_letteringprompt_stack[LP_ST__LIMIT] =
{
  [LP_ST_ROOT]      = { .kind = stack_KIND_VBOX, .parent = -1,
                        .gap = wuss_STD_GAP, .pad = wuss_STD_INSETS },

  [LP_ST_FIELD_ROW] = STACK_HBOX(LP_ST_ROOT, 0, wuss_STD_GAP, stack_ALIGN_START),
  [LP_ST_FIELD]     = STACK_LEAF(LP_ST_FIELD_ROW, 0, 0, stack_ALIGN_CENTRE),

  [LP_ST_BUTTONS]   = STACK_HBOX(LP_ST_ROOT, 0, wuss_STD_GAP, stack_ALIGN_END),
  [LP_ST_SPACER]    = STACK_SPACER(LP_ST_BUTTONS, 1), /* push the buttons right */
  [LP_ST_CANCEL]    = STACK_LEAF(LP_ST_BUTTONS, 0, 0, stack_ALIGN_CENTRE),
  [LP_ST_OK]        = STACK_LEAF(LP_ST_BUTTONS, 0, 0, stack_ALIGN_CENTRE),
};

static const int g_letteringprompt_item[LP_ICON__COUNT] =
{
  [LP_ICON_FIELD]  = LP_ST_FIELD,
  [LP_ICON_CANCEL] = LP_ST_CANCEL,
  [LP_ICON_OK]     = LP_ST_OK
};

struct letteringprompt
{
  wuss_t                      *wuss;
  wuss_task_t                 *task;
  wuss_dialogue_t             *dialogue;
  const char                  *verb;
  letteringprompt_fill_fn_t   *fill;
  letteringprompt_accept_fn_t *accept;
  void                        *opaque;
  wuss_menu_handle_t           menu_handle; /* live only while shown on its
                                             * own */
  wuss_menu_handle_t           leaf_handle; /* level showing it as a menu leaf;
                                             * live only while so shown */
  wuss_icon_t                 *icons[LP_ICON__COUNT];
};

/* ----------------------------------------------------------------------- */

/* close whichever chain shows the box: its own, or the one it is a leaf of */
static void letteringprompt_dismiss(letteringprompt_t *lp)
{
  if (lp->menu_handle != NULL)
    wuss_menu_close(lp->menu_handle);
  else
    wuss_menu_dismiss(lp->leaf_handle);
  lp->menu_handle = NULL;
  lp->leaf_handle = NULL;
}

/* fill the field from the fill callback */
static result_t letteringprompt_fill(letteringprompt_t *lp)
{
  char text[LETTERINGPROMPT_LEN + 1];

  text[0] = '\0';
  lp->fill(text, sizeof(text), lp->opaque);
  return wuss_icon_set_text(wuss_dialogue_window(lp->dialogue),
                            lp->icons[LP_ICON_FIELD], text);
}

static result_t letteringprompt_cancel(wuss_button_t button, void *opaque)
{
  letteringprompt_t *lp;

  lp = opaque;

  /* ADJUST leaves the box open, as on RISC OS */
  if (!(button & wuss_BUTTON_ADJUST))
    letteringprompt_dismiss(lp);

  return result_OK;
}

static result_t letteringprompt_ok(wuss_button_t button, void *opaque)
{
  letteringprompt_t *lp;
  char               text[LETTERINGPROMPT_LEN + 1];

  lp = opaque;

  /* accept runs after the dismiss, so it gets a copy */
  snprintf(text, sizeof(text), "%s",
           wuss_icon_get_text(lp->icons[LP_ICON_FIELD]));

  if (!(button & wuss_BUTTON_ADJUST))
    letteringprompt_dismiss(lp);

  return lp->accept(text, lp->opaque);
}

/* ----------------------------------------------------------------------- */

/* solve the layout: the window size, and a box for every item */
static result_t letteringprompt_layout(const letteringprompt_t *lp,
                                       size2d_t                *size,
                                       box_t                    boxes[LP_ST__LIMIT])
{
  result_t     rc;
  stack_item_t items[LP_ST__LIMIT];
  int          field_h;
  int          primary_h;
  int          secondary_h;
  box_t        root;

  memcpy(items, g_letteringprompt_stack, sizeof(items));

  field_h     = wuss_std_height(lp->wuss, wuss_STD_FIELD);
  primary_h   = wuss_std_height(lp->wuss, wuss_STD_PRIMARY_BUTTON);
  secondary_h = wuss_std_height(lp->wuss, wuss_STD_SECONDARY_BUTTON);

  items[LP_ST_FIELD_ROW].axis_size = field_h;
  items[LP_ST_FIELD].axis_size     = LP_SHOW * task_text_width(lp->wuss, "n");
  items[LP_ST_FIELD].cross_size    = field_h;
  items[LP_ST_BUTTONS].axis_size   = primary_h;
  items[LP_ST_CANCEL].axis_size    =
    task_button_width(lp->wuss, "Cancel", wuss_STD_SECONDARY_BUTTON_BORDER);
  items[LP_ST_CANCEL].cross_size   = secondary_h;
  items[LP_ST_OK].axis_size        =
    task_button_width(lp->wuss, lp->verb, wuss_STD_PRIMARY_BUTTON_BORDER);
  items[LP_ST_OK].cross_size       = primary_h;

  rc = stack_smallest(items, NELEMS(items), size);
  if (rc != result_OK)
    return rc;

  root = (box_t) BOX_POS_SIZE(0, 0, size->w, size->h);

  return stack_solve(items, NELEMS(items), &root, boxes);
}

static result_t letteringprompt_relayout(letteringprompt_t *lp)
{
  result_t       rc;
  size2d_t       size;
  box_t          boxes[LP_ST__LIMIT];
  wuss_window_t *window;
  int            i;

  rc = letteringprompt_layout(lp, &size, boxes);
  if (rc != result_OK)
    return rc;

  window = wuss_dialogue_window(lp->dialogue);

  rc = task_fit_window(window, size);
  if (rc != result_OK)
    return rc;

  for (i = 0; i < LP_ICON__COUNT; i++)
    wuss_icon_set_bbox(window, lp->icons[i],
                       &boxes[g_letteringprompt_item[i]]);

  return result_OK;
}

/* the box's own task: not autoclose, so it survives its window being
 * dismissed and shown again. Its QUIT frees everything */
static result_t letteringprompt_handle(wuss_window_t      *window,
                                       const wuss_event_t *event,
                                       void               *task_data)
{
  result_t           rc;
  letteringprompt_t *lp;

  lp = task_data;

  switch (event->kind)
  {
  case wuss_EVENT_ICON:
    rc = result_OK;
    (void) wuss_dialogue_handle_icon(lp->dialogue, event, &rc);
    return rc;

  case wuss_EVENT_KEY:
    rc = result_WUSS_KEY_UNCLAIMED;
    (void) wuss_dialogue_handle_key(lp->dialogue, event, &rc);
    return rc;

  case wuss_EVENT_CLOSE:
    wuss_dialogue_handle_close(lp->dialogue, window);
    return result_OK;

  case wuss_EVENT_MENU_CLOSED:
    lp->menu_handle = NULL; /* wuss closed the chain under us */
    return result_OK;

  case wuss_EVENT_PRE_SHOW:
    if (event->data.pre_show.handle == NULL)
      return result_OK; /* shown by letteringprompt_open */
    lp->leaf_handle = event->data.pre_show.handle;
    rc = letteringprompt_fill(lp);
    if (rc != result_OK)
      return rc;
    return wuss_menu_open_window_now(event->data.pre_show.handle,
                                     event->data.pre_show.index);

  case wuss_EVENT_SHOW:
    /* not on PRE_SHOW: a still-hidden window cannot take the focus */
    (void) wuss_icon_set_caret(window, lp->icons[LP_ICON_FIELD], -1);
    return result_OK;

  case wuss_EVENT_RELAYOUT:
    return letteringprompt_relayout(lp);

  case wuss_EVENT_QUIT:
    wuss_dialogue_destroy(lp->dialogue);
    free(lp);
    return result_OK;

  default:
    return result_OK;
  }
}

result_t letteringprompt_create(wuss_t                      *wuss,
                                const char                  *title,
                                const char                  *verb,
                                letteringprompt_fill_fn_t   *fill,
                                letteringprompt_accept_fn_t *accept,
                                void                        *opaque,
                                letteringprompt_t          **out)
{
  result_t               rc;
  letteringprompt_t     *lp;
  wuss_task_desc_t       desc;
  size2d_t               size;
  box_t                  boxes[LP_ST__LIMIT];
  wuss_icon_spec_t       specs[LP_ICON__COUNT];
  wuss_dialogue_action_t actions[2];

  lp = calloc(1, sizeof(*lp));
  if (lp == NULL)
    return result_OOM;

  lp->wuss   = wuss;
  lp->verb   = verb;
  lp->fill   = fill;
  lp->accept = accept;
  lp->opaque = opaque;

  desc.handle    = letteringprompt_handle;
  desc.task_data = lp;
  desc.name      = "Lettering-Prompt";
  rc = wuss_task_create(wuss, &desc, &lp->task);
  if (rc != result_OK)
  {
    free(lp); /* nothing registered yet */
    return rc;
  }

  rc = letteringprompt_layout(lp, &size, boxes);
  if (rc != result_OK)
    goto failure;

  rc = wuss_dialogue_create(lp->task, size, title, NULL, lp, &lp->dialogue);
  if (rc != result_OK)
    goto failure;

  wuss_icon_spec_writable(&specs[LP_ICON_FIELD], boxes[LP_ST_FIELD], "",
                          LETTERINGPROMPT_LEN, wuss_ICON_FLAGS_JUSTIFY_LEFT);
  wuss_icon_spec_action(&specs[LP_ICON_CANCEL], boxes[LP_ST_CANCEL],
                        "Cancel", 0);
  wuss_icon_spec_action(&specs[LP_ICON_OK], boxes[LP_ST_OK], verb, 1);
  rc = wuss_icon_create_array(wuss_dialogue_window(lp->dialogue), specs,
                              LP_ICON__COUNT, lp->icons);
  if (rc != result_OK)
    goto failure;

  actions[0].icon = lp->icons[LP_ICON_CANCEL];
  actions[0].fn   = letteringprompt_cancel;
  actions[1].icon = lp->icons[LP_ICON_OK];
  actions[1].fn   = letteringprompt_ok;
  wuss_dialogue_set_cancel(lp->dialogue, lp->icons[LP_ICON_CANCEL]);

  rc = wuss_dialogue_set_actions(lp->dialogue, actions, 2);
  if (rc != result_OK)
    goto failure;

  *out = lp;

  return result_OK;

failure:
  wuss_task_destroy(lp->task); /* its QUIT frees lp */
  return rc;
}

void letteringprompt_destroy(letteringprompt_t *doomed)
{
  if (doomed == NULL)
    return;

  wuss_task_destroy(doomed->task); /* its QUIT frees doomed */
}

result_t letteringprompt_open(letteringprompt_t *lp)
{
  result_t       rc;
  wuss_window_t *win;
  point_t        at;

  rc = letteringprompt_fill(lp);
  if (rc != result_OK)
    return rc;

  win = wuss_dialogue_window(lp->dialogue);
  wuss_get_pointer(lp->wuss, &at);
  rc = wuss_menu_open_window(lp->task, win, at, &lp->menu_handle);
  if (rc != result_OK)
    return rc;

  (void) wuss_icon_set_caret(win, lp->icons[LP_ICON_FIELD], -1);

  return result_OK;
}

wuss_window_t *letteringprompt_window(const letteringprompt_t *lp)
{
  return wuss_dialogue_window(lp->dialogue);
}

#endif /* WUSS_APP */
