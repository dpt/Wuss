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

#define LN_DIGITS    3  /* the largest field value, 95, is two digits */
#define LN_NOTE_SIZE 24 /* holds the longest note */
#define LN_G_LABEL   1  /* label group, see stack_item_t::group */

/* icons, in creation order: three rows of labels, fields and notes, then
 * the buttons */
enum
{
  LN_ICON_CELL_LABEL,
  LN_ICON_WIDTH,
  LN_ICON_BY,
  LN_ICON_HEIGHT,
  LN_ICON_PIXELS,
  LN_ICON_ASCENT_LABEL,
  LN_ICON_ASCENT,
  LN_ICON_DESCENT,
  LN_ICON_ROWS_LABEL,
  LN_ICON_ROWS,
  LN_ICON_CHARS,
  LN_ICON_CANCEL,
  LN_ICON_CREATE,
  LN_ICON__COUNT
};

/* layout items, in creation order. See docs/windowing/wuss-layout.md */
enum
{
  LN_ST_ROOT,
  LN_ST_CELL_ROW,
  LN_ST_CELL_LABEL,
  LN_ST_WIDTH,
  LN_ST_BY,
  LN_ST_HEIGHT,
  LN_ST_PIXELS,
  LN_ST_ASCENT_ROW,
  LN_ST_ASCENT_LABEL,
  LN_ST_ASCENT,
  LN_ST_DESCENT,
  LN_ST_ROWS_ROW,
  LN_ST_ROWS_LABEL,
  LN_ST_ROWS,
  LN_ST_CHARS,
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
#define LN_LEAF(row) \
  STACK_LEAF(row, 0, 0, stack_ALIGN_CENTRE)

/* sizes are zero here: letteringnew_layout sets them from the font */
static const stack_item_t g_letteringnew_stack[LN_ST__LIMIT] =
{
  [LN_ST_ROOT] = { .kind = stack_KIND_VBOX, .parent = -1,
                   .gap = wuss_STD_GAP, .pad = wuss_STD_INSETS },

  [LN_ST_CELL_ROW]     = LN_ROW,
  [LN_ST_CELL_LABEL]   = LN_LABEL(LN_ST_CELL_ROW),
  [LN_ST_WIDTH]        = LN_LEAF(LN_ST_CELL_ROW),
  [LN_ST_BY]           = LN_LEAF(LN_ST_CELL_ROW),
  [LN_ST_HEIGHT]       = LN_LEAF(LN_ST_CELL_ROW),
  [LN_ST_PIXELS]       = LN_LEAF(LN_ST_CELL_ROW),
  [LN_ST_ASCENT_ROW]   = LN_ROW,
  [LN_ST_ASCENT_LABEL] = LN_LABEL(LN_ST_ASCENT_ROW),
  [LN_ST_ASCENT]       = LN_LEAF(LN_ST_ASCENT_ROW),
  [LN_ST_DESCENT]      = LN_LEAF(LN_ST_ASCENT_ROW),
  [LN_ST_ROWS_ROW]     = LN_ROW,
  [LN_ST_ROWS_LABEL]   = LN_LABEL(LN_ST_ROWS_ROW),
  [LN_ST_ROWS]         = LN_LEAF(LN_ST_ROWS_ROW),
  [LN_ST_CHARS]        = LN_LEAF(LN_ST_ROWS_ROW),

  [LN_ST_BUTTONS]      = STACK_HBOX(LN_ST_ROOT, 0, wuss_STD_GAP, stack_ALIGN_END),
  [LN_ST_SPACER]       = STACK_SPACER(LN_ST_BUTTONS, 1), /* push the buttons right */
  [LN_ST_CANCEL]       = STACK_LEAF(LN_ST_BUTTONS, 0, 0, stack_ALIGN_CENTRE),
  [LN_ST_CREATE]       = STACK_LEAF(LN_ST_BUTTONS, 0, 0, stack_ALIGN_CENTRE),
};

/* each icon above the buttons: its stack item, its text (a field's is its
 * starting value; a note's is its widest, to size it) and its justification.
 * A field has text NULL */
static const struct
{
  int         item;
  const char *text;
  int         value;
  unsigned    flags;
}
g_letteringnew_icons[LN_ICON_CANCEL] =
{
  [LN_ICON_CELL_LABEL]   = { LN_ST_CELL_LABEL, "Cell", 0,
                             wuss_ICON_FLAGS_JUSTIFY_RIGHT },
  [LN_ICON_WIDTH]        = { LN_ST_WIDTH, NULL, 8,
                             wuss_ICON_FLAGS_JUSTIFY_CENTRE },
  [LN_ICON_BY]           = { LN_ST_BY, "x", 0, 0 },
  [LN_ICON_HEIGHT]       = { LN_ST_HEIGHT, NULL, 10,
                             wuss_ICON_FLAGS_JUSTIFY_CENTRE },
  [LN_ICON_PIXELS]       = { LN_ST_PIXELS, "pixels", 0, 0 },
  [LN_ICON_ASCENT_LABEL] = { LN_ST_ASCENT_LABEL, "Baseline", 0,
                             wuss_ICON_FLAGS_JUSTIFY_RIGHT },
  [LN_ICON_ASCENT]       = { LN_ST_ASCENT, NULL, 8,
                             wuss_ICON_FLAGS_JUSTIFY_CENTRE },
  [LN_ICON_DESCENT]      = { LN_ST_DESCENT, "(99 descender rows)", 0, 0 },
  [LN_ICON_ROWS_LABEL]   = { LN_ST_ROWS_LABEL, "Rows", 0,
                             wuss_ICON_FLAGS_JUSTIFY_RIGHT },
  [LN_ICON_ROWS]         = { LN_ST_ROWS, NULL, 3,
                             wuss_ICON_FLAGS_JUSTIFY_CENTRE },
  [LN_ICON_CHARS]        = { LN_ST_CHARS, "(9999 characters)", 0, 0 }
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

/* the number in field which, clamped to min..max. Anything that is not a
 * number reads as the minimum */
static int letteringnew_value(const letteringnew_t *ln,
                              int                   which,
                              int                   min,
                              int                   max)
{
  int value;

  value = (int) strtol(wuss_icon_get_text(ln->icons[which]), NULL, 10);

  return CLAMP(value, min, max);
}

/* the fields as they would be created; each limit follows from the field
 * before it */
static void letteringnew_params(const letteringnew_t  *ln,
                                letteringnew_params_t *params)
{
  params->width  = letteringnew_value(ln, LN_ICON_WIDTH,
                                      LETTERINGNEW_WIDTH_MIN,
                                      LETTERINGNEW_WIDTH_MAX);
  params->height = letteringnew_value(ln, LN_ICON_HEIGHT,
                                      LETTERINGNEW_HEIGHT_MIN,
                                      params->width * 3 - 1);
  params->ascent = letteringnew_value(ln, LN_ICON_ASCENT, 1,
                                      params->height - 2);
  params->rows   = letteringnew_value(ln, LN_ICON_ROWS, 1,
                                      LETTERINGNEW_ROWS_MAX);
}

/* rewrite field which to show value */
static void letteringnew_write(const letteringnew_t *ln,
                               int                   which,
                               int                   value)
{
  char text[LN_DIGITS + 1];

  snprintf(text, sizeof(text), "%d", value);
  (void) wuss_icon_set_text(wuss_dialogue_window(ln->dialogue),
                            ln->icons[which], text);
}

/* bring the notes after the fields up to date with them */
static void letteringnew_notes(const letteringnew_t *ln)
{
  letteringnew_params_t params;
  wuss_window_t        *window;
  char                  text[LN_NOTE_SIZE];

  letteringnew_params(ln, &params);
  window = wuss_dialogue_window(ln->dialogue);

  snprintf(text, sizeof(text), "(%d descender rows)",
           params.height - params.ascent);
  (void) wuss_icon_set_text(window, ln->icons[LN_ICON_DESCENT], text);
  snprintf(text, sizeof(text), "(%d characters)", params.rows * 32);
  (void) wuss_icon_set_text(window, ln->icons[LN_ICON_CHARS], text);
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

static result_t letteringnew_action_cancel(wuss_button_t button,
                                           void         *opaque)
{
  letteringnew_t *ln;

  ln = opaque;

  /* ADJUST leaves the dialogue open, as on RISC OS */
  if (!(button & wuss_BUTTON_ADJUST))
    letteringnew_dismiss(ln);

  return result_OK;
}

static result_t letteringnew_action_create(wuss_button_t button,
                                           void         *opaque)
{
  letteringnew_t       *ln;
  letteringnew_params_t params;

  ln = opaque;

  /* show the values as clamped */
  letteringnew_params(ln, &params);
  letteringnew_write(ln, LN_ICON_WIDTH, params.width);
  letteringnew_write(ln, LN_ICON_HEIGHT, params.height);
  letteringnew_write(ln, LN_ICON_ASCENT, params.ascent);
  letteringnew_write(ln, LN_ICON_ROWS, params.rows);
  letteringnew_notes(ln);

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
  int          item;
  const char  *text;
  box_t        root;

  memcpy(items, g_letteringnew_stack, sizeof(items));

  /* rows fit a field; each label and note at its text's natural width,
   * which the label group widens to match */
  row_h   = wuss_std_height(wuss, wuss_STD_FIELD);
  field_w = task_field_width(wuss, "9999");
  items[LN_ST_CELL_ROW].axis_size   = row_h;
  items[LN_ST_ASCENT_ROW].axis_size = row_h;
  items[LN_ST_ROWS_ROW].axis_size   = row_h;
  for (i = 0; i < LN_ICON_CANCEL; i++)
  {
    item = g_letteringnew_icons[i].item;
    text = g_letteringnew_icons[i].text;
    items[item].cross_size = row_h;
    items[item].axis_size  = text != NULL ? task_text_width(wuss, text)
                                          : field_w;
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
  char                   texts[LN_ICON_CANCEL][LN_DIGITS + 1];
  int                    i;
  box_t                  box;

  /* the notes start with their widest text; letteringnew_notes then sets
   * them */
  for (i = 0; i < LN_ICON_CANCEL; i++)
  {
    box = boxes[g_letteringnew_icons[i].item];
    if (g_letteringnew_icons[i].text != NULL)
    {
      wuss_icon_spec_label(&specs[i], box, g_letteringnew_icons[i].text,
                           g_letteringnew_icons[i].flags);
    }
    else
    {
      snprintf(texts[i], sizeof(texts[i]), "%d",
               g_letteringnew_icons[i].value);
      wuss_icon_spec_writable(&specs[i], box, texts[i], sizeof(texts[i]),
                              g_letteringnew_icons[i].flags);
      specs[i].validation = wuss_VALIDATION_UNSIGNED;
    }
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
  letteringnew_notes(ln);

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

  for (i = 0; i < LN_ICON_CANCEL; i++)
    wuss_icon_set_bbox(window, ln->icons[i],
                       &boxes[g_letteringnew_icons[i].item]);
  wuss_icon_set_bbox(window, ln->icons[LN_ICON_CANCEL], &boxes[LN_ST_CANCEL]);
  wuss_icon_set_bbox(window, ln->icons[LN_ICON_CREATE], &boxes[LN_ST_CREATE]);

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
    /* an edit to a field's text, not a pointer over it */
    if (event->data.icon.action == wuss_MOUSE_UP &&
        event->data.icon.button == 0)
      letteringnew_notes(ln);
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
      wuss_window_destroy(ln->window);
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
    rc = wuss_dialogue_create_on_window(ln->window, NULL, ln, &ln->dialogue);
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
  rc = wuss_iconbar_open_window(ln->task, win, &ln->menu_handle);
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
