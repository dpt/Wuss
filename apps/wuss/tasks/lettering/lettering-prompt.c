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

/* one use of the box: a menu row, its title, verb and callbacks */
struct letteringprompt
{
  letteringprompt_t              *next;   /* every client of the box */
  const wuss_menu_item_t         *row;
  const char                     *title;
  const char                     *verb;
  letteringprompt_fill_fn_t      *fill;
  letteringprompt_accept_fn_t    *accept;
  void                           *opaque;
};

/* the one box every client shares: only one can show at a time */
typedef struct letteringprompt_box
{
  wuss_t                         *wuss;
  wuss_task_t                    *task;
  wuss_dialogue_t                *dialogue;
  letteringprompt_t              *clients;
  letteringprompt_t              *active;      /* the client last shown, or
                                                * NULL */
  wuss_menu_handle_t              menu_handle; /* live only while shown on its
                                                * own */
  wuss_menu_handle_t              leaf_handle; /* level showing it as a menu
                                                * leaf; live only while so
                                                * shown */
  wuss_icon_t                    *icons[LP_ICON__COUNT];
}
letteringprompt_box_t;

/* ponytail: one box per process, so it assumes one wuss_t; key it by wuss if
 * the app ever runs two */
static letteringprompt_box_t *g_box;

/* ----------------------------------------------------------------------- */

/* close whichever chain shows the box: its own, or the one it is a leaf of */
static void letteringprompt_dismiss(letteringprompt_box_t *box)
{
  if (box->menu_handle != NULL)
    wuss_menu_close(box->menu_handle);
  else
    wuss_menu_dismiss(box->leaf_handle);
  box->menu_handle = NULL;
  box->leaf_handle = NULL;
}

static result_t letteringprompt_cancel(wuss_button_t button, void *opaque)
{
  letteringprompt_box_t *box;

  box = opaque;

  /* ADJUST leaves the box open, as on RISC OS */
  if (!(button & wuss_BUTTON_ADJUST))
    letteringprompt_dismiss(box);

  return result_OK;
}

static result_t letteringprompt_ok(wuss_button_t button, void *opaque)
{
  letteringprompt_box_t *box;
  letteringprompt_t     *lp;
  char                   text[LETTERINGPROMPT_LEN + 1];

  box = opaque;
  lp  = box->active;

  /* accept runs after the dismiss, so it gets a copy */
  snprintf(text, sizeof(text), "%s",
           wuss_icon_get_text(box->icons[LP_ICON_FIELD]));

  if (!(button & wuss_BUTTON_ADJUST))
    letteringprompt_dismiss(box);

  if (lp == NULL)
    return result_OK; /* its client has gone */

  return lp->accept(text, lp->opaque);
}

/* ----------------------------------------------------------------------- */

/* solve the layout for an action button labelled verb: the window size, and
 * a box for every item */
static result_t letteringprompt_layout(wuss_t     *wuss,
                                       const char *verb,
                                       size2d_t   *size,
                                       box_t       boxes[LP_ST__LIMIT])
{
  result_t     rc;
  stack_item_t items[LP_ST__LIMIT];
  int          field_h;
  int          primary_h;
  int          secondary_h;
  box_t        root;

  memcpy(items, g_letteringprompt_stack, sizeof(items));

  field_h     = wuss_std_height(wuss, wuss_STD_FIELD);
  primary_h   = wuss_std_height(wuss, wuss_STD_PRIMARY_BUTTON);
  secondary_h = wuss_std_height(wuss, wuss_STD_SECONDARY_BUTTON);

  items[LP_ST_FIELD_ROW].axis_size = field_h;
  items[LP_ST_FIELD].axis_size     = LP_SHOW * task_text_width(wuss, "n");
  items[LP_ST_FIELD].cross_size    = field_h;
  items[LP_ST_BUTTONS].axis_size   = primary_h;
  items[LP_ST_CANCEL].axis_size    =
    task_button_width(wuss, "Cancel", wuss_STD_SECONDARY_BUTTON_BORDER);
  items[LP_ST_CANCEL].cross_size   = secondary_h;
  items[LP_ST_OK].axis_size        =
    task_button_width(wuss, verb, wuss_STD_PRIMARY_BUTTON_BORDER);
  items[LP_ST_OK].cross_size       = primary_h;

  rc = stack_smallest(items, NELEMS(items), size);
  if (rc != result_OK)
    return rc;

  root = (box_t) BOX_POS_SIZE(0, 0, size->w, size->h);

  return stack_solve(items, NELEMS(items), &root, boxes);
}

static result_t letteringprompt_relayout(letteringprompt_box_t *box)
{
  result_t       rc;
  size2d_t       size;
  box_t          boxes[LP_ST__LIMIT];
  wuss_window_t *window;
  int            i;

  rc = letteringprompt_layout(box->wuss,
                              wuss_icon_get_text(box->icons[LP_ICON_OK]),
                              &size, boxes);
  if (rc != result_OK)
    return rc;

  window = wuss_dialogue_window(box->dialogue);

  rc = task_fit_window(window, size);
  if (rc != result_OK)
    return rc;

  for (i = 0; i < LP_ICON__COUNT; i++)
    wuss_icon_set_bbox(window, box->icons[i],
                       &boxes[g_letteringprompt_item[i]]);

  return result_OK;
}

/* make lp the box's client: its title, verb and field */
static result_t letteringprompt_activate(letteringprompt_box_t *box,
                                         letteringprompt_t     *lp)
{
  result_t       rc;
  wuss_window_t *window;
  char           text[LETTERINGPROMPT_LEN + 1];

  window = wuss_dialogue_window(box->dialogue);

  if (box->active != lp)
  {
    box->active = lp;
    wuss_window_set_title(window, lp->title);
    rc = wuss_icon_set_text(window, box->icons[LP_ICON_OK], lp->verb);
    if (rc != result_OK)
      return rc;
    rc = letteringprompt_relayout(box); /* the verb sizes its button */
    if (rc != result_OK)
      return rc;
  }

  text[0] = '\0';
  lp->fill(text, sizeof(text), lp->opaque);
  return wuss_icon_set_text(window, box->icons[LP_ICON_FIELD], text);
}

/* the client whose row is index in the level handle shows, or NULL */
static letteringprompt_t *letteringprompt_find(letteringprompt_box_t *box,
                                               wuss_menu_handle_t     handle,
                                               int                    index)
{
  const wuss_menu_item_t *row;
  letteringprompt_t      *lp;

  row = &wuss_menu_handle_menu(handle)->items[index];
  for (lp = box->clients; lp != NULL; lp = lp->next)
    if (lp->row == row)
      return lp;

  return NULL;
}

/* the box's own task: not autoclose, so it survives its window being
 * dismissed and shown again. Its QUIT frees the box, not its clients */
static result_t letteringprompt_handle(wuss_window_t      *window,
                                       const wuss_event_t *event,
                                       void               *task_data)
{
  result_t               rc;
  letteringprompt_box_t *box;
  letteringprompt_t     *lp;

  box = task_data;

  switch (event->kind)
  {
  case wuss_EVENT_ICON:
    rc = result_OK;
    (void) wuss_dialogue_handle_icon(box->dialogue, event, &rc);
    return rc;

  case wuss_EVENT_KEY:
    rc = result_WUSS_KEY_UNCLAIMED;
    (void) wuss_dialogue_handle_key(box->dialogue, event, &rc);
    return rc;

  case wuss_EVENT_CLOSE:
    wuss_dialogue_handle_close(box->dialogue, window);
    return result_OK;

  case wuss_EVENT_MENU_CLOSED:
    box->menu_handle = NULL; /* wuss closed the chain under us */
    return result_OK;

  case wuss_EVENT_PRE_SHOW:
    if (event->data.pre_show.handle == NULL)
      return result_OK; /* shown by letteringprompt_open */
    lp = letteringprompt_find(box, event->data.pre_show.handle,
                              event->data.pre_show.index);
    if (lp == NULL)
      return result_OK; /* not a row of ours: leave it inert */
    box->leaf_handle = event->data.pre_show.handle;
    rc = letteringprompt_activate(box, lp);
    if (rc != result_OK)
      return rc;
    return wuss_menu_open_window_now(event->data.pre_show.handle,
                                     event->data.pre_show.index);

  case wuss_EVENT_SHOW:
    /* not on PRE_SHOW: a still-hidden window cannot take the focus */
    (void) wuss_icon_set_caret(window, box->icons[LP_ICON_FIELD], -1);
    return result_OK;

  case wuss_EVENT_RELAYOUT:
    return letteringprompt_relayout(box);

  case wuss_EVENT_QUIT:
    wuss_dialogue_destroy(box->dialogue);
    free(box);
    g_box = NULL;
    return result_OK;

  default:
    return result_OK;
  }
}

/* make the shared box, titled and labelled for lp */
static result_t letteringprompt_box_create(wuss_t                  *wuss,
                                           const letteringprompt_t *lp)
{
  result_t               rc;
  letteringprompt_box_t *box;
  wuss_task_desc_t       desc;
  size2d_t               size;
  box_t                  boxes[LP_ST__LIMIT];
  wuss_icon_spec_t       specs[LP_ICON__COUNT];
  wuss_dialogue_action_t actions[2];

  box = calloc(1, sizeof(*box));
  if (box == NULL)
    return result_OOM;

  box->wuss = wuss;

  desc.handle    = letteringprompt_handle;
  desc.task_data = box;
  desc.name      = "Lettering-Prompt";
  rc = wuss_task_create(wuss, &desc, &box->task);
  if (rc != result_OK)
  {
    free(box); /* nothing registered yet */
    return rc;
  }
  g_box = box;

  rc = letteringprompt_layout(wuss, lp->verb, &size, boxes);
  if (rc != result_OK)
    goto failure;

  rc = wuss_dialogue_create(box->task, size, lp->title, NULL, box,
                            &box->dialogue);
  if (rc != result_OK)
    goto failure;

  wuss_icon_spec_writable(&specs[LP_ICON_FIELD], boxes[LP_ST_FIELD], "",
                          LETTERINGPROMPT_LEN, wuss_ICON_FLAGS_JUSTIFY_LEFT);
  wuss_icon_spec_action(&specs[LP_ICON_CANCEL], boxes[LP_ST_CANCEL],
                        "Cancel", 0);
  wuss_icon_spec_action(&specs[LP_ICON_OK], boxes[LP_ST_OK], lp->verb, 1);
  rc = wuss_icon_create_array(wuss_dialogue_window(box->dialogue), specs,
                              LP_ICON__COUNT, box->icons);
  if (rc != result_OK)
    goto failure;

  actions[0].icon = box->icons[LP_ICON_CANCEL];
  actions[0].fn   = letteringprompt_cancel;
  actions[1].icon = box->icons[LP_ICON_OK];
  actions[1].fn   = letteringprompt_ok;
  wuss_dialogue_set_cancel(box->dialogue, box->icons[LP_ICON_CANCEL]);

  rc = wuss_dialogue_set_actions(box->dialogue, actions, 2);
  if (rc != result_OK)
    goto failure;

  return result_OK;

failure:
  wuss_task_destroy(box->task); /* its QUIT frees box */
  return rc;
}

result_t letteringprompt_create(wuss_t                      *wuss,
                                const wuss_menu_item_t      *row,
                                const char                  *title,
                                const char                  *verb,
                                letteringprompt_fill_fn_t   *fill,
                                letteringprompt_accept_fn_t *accept,
                                void                        *opaque,
                                letteringprompt_t          **out)
{
  result_t           rc;
  letteringprompt_t *lp;

  lp = calloc(1, sizeof(*lp));
  if (lp == NULL)
    return result_OOM;

  lp->row    = row;
  lp->title  = title;
  lp->verb   = verb;
  lp->fill   = fill;
  lp->accept = accept;
  lp->opaque = opaque;

  if (g_box == NULL)
  {
    rc = letteringprompt_box_create(wuss, lp);
    if (rc != result_OK)
    {
      free(lp);
      return rc;
    }
    g_box->active = lp; /* the box is already titled for it */
  }

  lp->next       = g_box->clients;
  g_box->clients = lp;

  *out = lp;

  return result_OK;
}

void letteringprompt_destroy(letteringprompt_t *doomed)
{
  letteringprompt_t **pp;

  if (doomed == NULL)
    return;

  /* the box can quit first, as wuss shuts down */
  if (g_box != NULL)
  {
    for (pp = &g_box->clients; *pp != NULL; pp = &(*pp)->next)
      if (*pp == doomed)
      {
        *pp = doomed->next;
        break;
      }

    if (g_box->active == doomed)
    {
      /* a leaf closes with its owner's chain; a box on its own must go */
      if (g_box->menu_handle != NULL)
        letteringprompt_dismiss(g_box);
      g_box->active = NULL;
    }

    if (g_box->clients == NULL)
      wuss_task_destroy(g_box->task); /* its QUIT frees the box */
  }

  free(doomed);
}

result_t letteringprompt_open(letteringprompt_t *lp)
{
  result_t       rc;
  wuss_window_t *win;
  point_t        at;

  rc = letteringprompt_activate(g_box, lp);
  if (rc != result_OK)
    return rc;

  win = wuss_dialogue_window(g_box->dialogue);
  wuss_get_pointer(g_box->wuss, &at);
  rc = wuss_menu_open_window(g_box->task, win, at, &g_box->menu_handle);
  if (rc != result_OK)
    return rc;

  (void) wuss_icon_set_caret(win, g_box->icons[LP_ICON_FIELD], -1);

  return result_OK;
}

wuss_window_t *letteringprompt_window(const letteringprompt_t *lp)
{
  NOT_USED(lp);

  return wuss_dialogue_window(g_box->dialogue);
}

#endif /* WUSS_APP */
