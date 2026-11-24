/* wuss/tasks/lettering/lettering-new.c -- Lettering's New face dialogue */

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
#include "wuss/iconbar.h"
#include "wuss/menu.h"
#include "wuss/task.h"
#include "wuss/window.h"

#include "../common/common.h"
#include "lettering-new.h"

/* ----------------------------------------------------------------------- */

#define LN_DIGITS  3 /* the largest field value, 95, is two digits */
#define LN_G_LABEL 1 /* label group, see stack_item_t::group */
#define LN_FIELDS  4

/* icons, in creation order: a label and a field per row, then the buttons */
enum
{
  LN_ICON_WIDTH_LABEL,
  LN_ICON_WIDTH,
  LN_ICON_HEIGHT_LABEL,
  LN_ICON_HEIGHT,
  LN_ICON_ASCENT_LABEL,
  LN_ICON_ASCENT,
  LN_ICON_ROWS_LABEL,
  LN_ICON_ROWS,
  LN_ICON_CANCEL,
  LN_ICON_CREATE,
  LN_ICON__COUNT
};

/* layout items, in creation order. See docs/windowing/wuss-layout.md */
enum
{
  LN_ST_ROOT,
  LN_ST_WIDTH_ROW,
  LN_ST_WIDTH_LABEL,
  LN_ST_WIDTH,
  LN_ST_HEIGHT_ROW,
  LN_ST_HEIGHT_LABEL,
  LN_ST_HEIGHT,
  LN_ST_ASCENT_ROW,
  LN_ST_ASCENT_LABEL,
  LN_ST_ASCENT,
  LN_ST_ROWS_ROW,
  LN_ST_ROWS_LABEL,
  LN_ST_ROWS,
  LN_ST_BUTTONS,
  LN_ST_SPACER,
  LN_ST_CANCEL,
  LN_ST_CREATE,
  LN_ST__LIMIT
};

#define LN_ROW \
  STACK_HBOX(LN_ST_ROOT, 0, wuss_STD_GAP, stack_ALIGN_START)
#define LN_LABEL(row) \
  STACK_LEAF_GROUP(row, 0, 0, stack_ALIGN_CENTRE, LN_G_LABEL)
#define LN_FIELD(row) \
  STACK_LEAF(row, 0, 0, stack_ALIGN_CENTRE)

/* sizes are zero here: letteringnew_layout sets them from the font */
static const stack_item_t g_letteringnew_stack[LN_ST__LIMIT] =
{
  [LN_ST_ROOT] = { .kind = stack_KIND_VBOX, .parent = -1,
                   .gap = wuss_STD_GAP, .pad = wuss_STD_INSETS },

  [LN_ST_WIDTH_ROW]    = LN_ROW,
  [LN_ST_WIDTH_LABEL]  = LN_LABEL(LN_ST_WIDTH_ROW),
  [LN_ST_WIDTH]        = LN_FIELD(LN_ST_WIDTH_ROW),
  [LN_ST_HEIGHT_ROW]   = LN_ROW,
  [LN_ST_HEIGHT_LABEL] = LN_LABEL(LN_ST_HEIGHT_ROW),
  [LN_ST_HEIGHT]       = LN_FIELD(LN_ST_HEIGHT_ROW),
  [LN_ST_ASCENT_ROW]   = LN_ROW,
  [LN_ST_ASCENT_LABEL] = LN_LABEL(LN_ST_ASCENT_ROW),
  [LN_ST_ASCENT]       = LN_FIELD(LN_ST_ASCENT_ROW),
  [LN_ST_ROWS_ROW]     = LN_ROW,
  [LN_ST_ROWS_LABEL]   = LN_LABEL(LN_ST_ROWS_ROW),
  [LN_ST_ROWS]         = LN_FIELD(LN_ST_ROWS_ROW),

  [LN_ST_BUTTONS]      = STACK_HBOX(LN_ST_ROOT, 0, wuss_STD_GAP, stack_ALIGN_END),
  [LN_ST_SPACER]       = STACK_SPACER(LN_ST_BUTTONS, 1), /* push the buttons right */
  [LN_ST_CANCEL]       = STACK_LEAF(LN_ST_BUTTONS, 0, 0, stack_ALIGN_CENTRE),
  [LN_ST_CREATE]       = STACK_LEAF(LN_ST_BUTTONS, 0, 0, stack_ALIGN_CENTRE),
};

/* the stack item laying out each icon */
static const int g_letteringnew_item[LN_ICON__COUNT] =
{
  [LN_ICON_WIDTH_LABEL]  = LN_ST_WIDTH_LABEL,
  [LN_ICON_WIDTH]        = LN_ST_WIDTH,
  [LN_ICON_HEIGHT_LABEL] = LN_ST_HEIGHT_LABEL,
  [LN_ICON_HEIGHT]       = LN_ST_HEIGHT,
  [LN_ICON_ASCENT_LABEL] = LN_ST_ASCENT_LABEL,
  [LN_ICON_ASCENT]       = LN_ST_ASCENT,
  [LN_ICON_ROWS_LABEL]   = LN_ST_ROWS_LABEL,
  [LN_ICON_ROWS]         = LN_ST_ROWS,
  [LN_ICON_CANCEL]       = LN_ST_CANCEL,
  [LN_ICON_CREATE]       = LN_ST_CREATE
};

/* each row's label and starting value */
static const struct
{
  const char *label;
  int         value;
}
g_letteringnew_fields[LN_FIELDS] =
{
  { "Cell width",  8  },
  { "Cell height", 10 },
  { "Baseline",    8  },
  { "Rows",        3  }
};

struct letteringnew
{
  letteringnew_t          **slot;        /* cleared on QUIT */
  wuss_t                   *wuss;
  wuss_task_t              *task;
  wuss_window_t            *window;      /* the dialogue's */
  wuss_dialogue_t          *dialogue;
  letteringnew_accept_fn_t *accept;
  void                     *opaque;
  wuss_menu_handle_t        menu_handle; /* live only while shown on its own */
  wuss_menu_handle_t        leaf_handle; /* level showing it as a menu leaf;
                                          * live only while so shown */
  wuss_icon_t              *icons[LN_ICON__COUNT];
};

/* ----------------------------------------------------------------------- */

/* the number in field which, clamped to min..max, with the field rewritten
 * to match. Anything that is not a number reads as the minimum */
static int letteringnew_read(const letteringnew_t *ln,
                             int                   which,
                             int                   min,
                             int                   max)
{
  wuss_icon_t *icon;
  int          value;
  char         text[LN_DIGITS + 1];

  icon  = ln->icons[which];
  value = (int) strtol(wuss_icon_get_text(icon), NULL, 10);
  value = CLAMP(value, min, max);

  snprintf(text, sizeof(text), "%d", value);
  (void) wuss_icon_set_text(wuss_dialogue_window(ln->dialogue), icon, text);

  return value;
}

/* close whichever chain shows the dialogue: its own, or the one it is a leaf
 * of */
static void letteringnew_dismiss(letteringnew_t *ln)
{
  if (ln->menu_handle != NULL)
    wuss_menu_close(ln->menu_handle);
  else
    wuss_menu_dismiss(ln->leaf_handle);
  ln->menu_handle = NULL;
  ln->leaf_handle = NULL;
}

static result_t letteringnew_action_cancel(void         *opaque,
                                           wuss_button_t button)
{
  letteringnew_t *ln;

  ln = opaque;

  /* ADJUST leaves the dialogue open, as on RISC OS */
  if (!(button & wuss_BUTTON_ADJUST))
    letteringnew_dismiss(ln);

  return result_OK;
}

static result_t letteringnew_action_create(void         *opaque,
                                           wuss_button_t button)
{
  letteringnew_t       *ln;
  letteringnew_params_t params;

  ln = opaque;

  /* each limit follows from the field above it */
  params.width  = letteringnew_read(ln, LN_ICON_WIDTH, LETTERINGNEW_WIDTH_MIN,
                                    LETTERINGNEW_WIDTH_MAX);
  params.height = letteringnew_read(ln, LN_ICON_HEIGHT,
                                    LETTERINGNEW_HEIGHT_MIN,
                                    params.width * 3 - 1);
  params.ascent = letteringnew_read(ln, LN_ICON_ASCENT, 1,
                                    params.height - 2);
  params.rows   = letteringnew_read(ln, LN_ICON_ROWS, 1,
                                    LETTERINGNEW_ROWS_MAX);

  if (!(button & wuss_BUTTON_ADJUST))
    letteringnew_dismiss(ln);

  return ln->accept(&params, ln->opaque);
}

/* ----------------------------------------------------------------------- */

/* solve the layout: the window size, and a box for every item */
static result_t letteringnew_layout(const wuss_t *wuss,
                                    size2d_t     *size,
                                    box_t         boxes[LN_ST__LIMIT])
{
  result_t     rc;
  stack_item_t items[LN_ST__LIMIT];
  int          row_h;
  int          field_w;
  int          i;
  box_t        root;

  memcpy(items, g_letteringnew_stack, sizeof(items));

  /* rows fit a field; each label's natural width, which the label group
   * widens to match */
  row_h   = wuss_std_height(wuss, wuss_STD_FIELD);
  field_w = task_field_width(wuss, "9999");
  for (i = 0; i < LN_FIELDS; i++)
  {
    items[LN_ST_WIDTH_ROW + i * 3].axis_size    = row_h;
    items[LN_ST_WIDTH_LABEL + i * 3].cross_size = row_h;
    items[LN_ST_WIDTH_LABEL + i * 3].axis_size  =
      task_text_width(wuss, g_letteringnew_fields[i].label);
    items[LN_ST_WIDTH + i * 3].cross_size = row_h;
    items[LN_ST_WIDTH + i * 3].axis_size  = field_w;
  }
  items[LN_ST_BUTTONS].axis_size =
    wuss_std_height(wuss, wuss_STD_PRIMARY_BUTTON);
  items[LN_ST_CANCEL].cross_size =
    wuss_std_height(wuss, wuss_STD_SECONDARY_BUTTON);
  items[LN_ST_CREATE].cross_size =
    wuss_std_height(wuss, wuss_STD_PRIMARY_BUTTON);
  items[LN_ST_CANCEL].axis_size =
    task_button_width(wuss, "Cancel", wuss_STD_SECONDARY_BUTTON_BORDER);
  items[LN_ST_CREATE].axis_size =
    task_button_width(wuss, "Create", wuss_STD_PRIMARY_BUTTON_BORDER);

  rc = stack_smallest(items, NELEMS(items), size);
  if (rc != result_OK)
    return rc;

  root = (box_t) BOX_POS_SIZE(0, 0, size->w, size->h);

  return stack_solve(items, NELEMS(items), &root, boxes);
}

static result_t letteringnew_build_icons(letteringnew_t *ln,
                                         const box_t     boxes[LN_ST__LIMIT])
{
  result_t               rc;
  wuss_icon_spec_t       specs[LN_ICON__COUNT];
  wuss_dialogue_action_t actions[2];
  char                   texts[LN_FIELDS][LN_DIGITS + 1];
  int                    i;
  int                    label;

  for (i = 0; i < LN_FIELDS; i++)
  {
    label = LN_ICON_WIDTH_LABEL + i * 2;
    wuss_icon_spec_label(&specs[label], boxes[g_letteringnew_item[label]],
                         g_letteringnew_fields[i].label,
                         wuss_ICON_FLAGS_JUSTIFY_RIGHT);
    snprintf(texts[i], sizeof(texts[i]), "%d", g_letteringnew_fields[i].value);
    wuss_icon_spec_writable(&specs[label + 1],
                            boxes[g_letteringnew_item[label + 1]], texts[i],
                            sizeof(texts[i]), wuss_ICON_FLAGS_JUSTIFY_CENTRE);
  }

  wuss_icon_spec_action(&specs[LN_ICON_CANCEL], boxes[LN_ST_CANCEL],
                        "Cancel", 0);
  wuss_icon_spec_action(&specs[LN_ICON_CREATE], boxes[LN_ST_CREATE],
                        "Create", 1);

  rc = wuss_icon_create_array(wuss_dialogue_window(ln->dialogue), specs,
                              LN_ICON__COUNT, ln->icons);
  if (rc != result_OK)
    return rc;

  actions[0].icon = ln->icons[LN_ICON_CANCEL];
  actions[0].fn   = letteringnew_action_cancel;
  actions[1].icon = ln->icons[LN_ICON_CREATE];
  actions[1].fn   = letteringnew_action_create;

  wuss_dialogue_set_cancel(ln->dialogue, ln->icons[LN_ICON_CANCEL]);

  return wuss_dialogue_set_actions(ln->dialogue, actions, 2);
}

static result_t letteringnew_relayout(letteringnew_t *ln)
{
  result_t       rc;
  size2d_t       size;
  box_t          boxes[LN_ST__LIMIT];
  wuss_window_t *window;
  int            i;

  rc = letteringnew_layout(ln->wuss, &size, boxes);
  if (rc != result_OK)
    return rc;

  window = wuss_dialogue_window(ln->dialogue);

  rc = task_fit_window(window, size);
  if (rc != result_OK)
    return rc;

  for (i = 0; i < LN_ICON__COUNT; i++)
    wuss_icon_set_bbox(window, ln->icons[i], &boxes[g_letteringnew_item[i]]);

  return result_OK;
}

/* the dialogue's own task: not autoclose, so it survives its window being
 * dismissed and shown again. Its QUIT, while the window is still alive,
 * frees everything */
static result_t letteringnew_handle(wuss_window_t      *window,
                                    const wuss_event_t *event,
                                    void               *task_data)
{
  result_t        rc;
  letteringnew_t *ln;

  ln = task_data;

  switch (event->kind)
  {
  case wuss_EVENT_ICON:
    rc = result_OK;
    (void) wuss_dialogue_handle_icon(ln->dialogue, event, &rc);
    return rc;

  case wuss_EVENT_KEY:
    rc = result_WUSS_KEY_UNCLAIMED;
    (void) wuss_dialogue_handle_key(ln->dialogue, event, &rc);
    return rc;

  case wuss_EVENT_CLOSE:
    wuss_dialogue_handle_close(ln->dialogue, window);
    return result_OK;

  case wuss_EVENT_MENU_CLOSED:
    ln->menu_handle = NULL; /* wuss closed the chain under us */
    return result_OK;

  case wuss_EVENT_PRE_SHOW:
    if (event->data.pre_show.handle == NULL)
      return result_OK; /* shown by letteringnew_open */
    ln->leaf_handle = event->data.pre_show.handle;
    return wuss_menu_open_window_now(event->data.pre_show.handle,
                                     event->data.pre_show.index);

  case wuss_EVENT_SHOW:
    /* not on PRE_SHOW: a still-hidden window cannot take the focus */
    (void) wuss_icon_set_caret(window, ln->icons[LN_ICON_WIDTH], -1);
    return result_OK;

  case wuss_EVENT_RELAYOUT:
    return letteringnew_relayout(ln);

  case wuss_EVENT_QUIT:
    wuss_dialogue_destroy(ln->dialogue); /* leaves ln->window */
    if (ln->window != NULL)
      wuss_window_close(ln->window);
    if (ln->slot != NULL)
      *ln->slot = NULL;
    free(ln);
    return result_OK;

  default:
    return result_OK;
  }
}

result_t letteringnew_create(letteringnew_t          **slot,
                             wuss_t                   *wuss,
                             letteringnew_accept_fn_t *accept,
                             void                     *opaque)
{
  result_t         rc;
  letteringnew_t  *ln;
  wuss_task_desc_t desc;
  size2d_t         size;
  box_t            boxes[LN_ST__LIMIT];
  box_t            content;

  ln = calloc(1, sizeof(*ln));
  if (ln == NULL)
    return result_OOM;

  ln->slot   = slot;
  ln->wuss   = wuss;
  ln->accept = accept;
  ln->opaque = opaque;

  desc.handle    = letteringnew_handle;
  desc.task_data = ln;
  desc.name      = "Lettering-New";
  rc = wuss_task_create(wuss, &desc, &ln->task);
  if (rc != result_OK)
  {
    free(ln); /* nothing registered yet */
    return rc;
  }

  rc = letteringnew_layout(wuss, &size, boxes);
  if (rc == result_OK)
  {
    content = (box_t) BOX_POS_SIZE(0, 0, size.w, size.h);
    rc = wuss_window_create(ln->task, &content, "New face",
                            wuss_WINDOW_HIDDEN | wuss_WINDOW_FOCUSABLE,
                            wuss_BACKDROP_COLOUR(wuss_COLOUR_WINDOW),
                            size, size, &ln->window);
  }
  if (rc == result_OK)
    rc = wuss_dialogue_create_on_window(&ln->dialogue, wuss, ln->window,
                                        NULL, ln);
  if (rc == result_OK)
    rc = letteringnew_build_icons(ln, boxes);
  if (rc != result_OK)
  {
    wuss_task_destroy(ln->task); /* its QUIT frees ln */
    return rc;
  }

  *slot = ln;

  return result_OK;
}

result_t letteringnew_open(letteringnew_t *ln)
{
  result_t       rc;
  wuss_window_t *win;

  win = wuss_dialogue_window(ln->dialogue);

  /* where an icon bar menu would open, as it is opened from the icon bar */
#ifdef WUSS_ICONBAR
  rc = wuss_iconbar_window_open(ln->task, win, &ln->menu_handle);
#else
  /* unreachable: taskapp only offers this dialogue from an icon bar menu */
  rc = wuss_menu_open_window(ln->task, win, POINT(0, 0), &ln->menu_handle);
#endif
  if (rc != result_OK)
    return rc;

  (void) wuss_icon_set_caret(win, ln->icons[LN_ICON_WIDTH], -1);

  return result_OK;
}

#endif /* WUSS_APP */
