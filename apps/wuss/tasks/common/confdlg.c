/* wuss/tasks/common/confdlg.c -- a task's slider configuration dialogue */

#ifdef WUSS_APP

#include <stdio.h>
#include <string.h>

#ifdef FORTIFY
#include "fortify/fortify.h"
#endif

#include "base/utils.h"
#include "geom/box.h"
#include "geom/size.h"
#include "geom/stack.h"
#include "wuss/icon.h"
#include "wuss/menu.h"

#include "common.h"
#include "confdlg.h"

#define ST_G_LABEL      1 /* size groups, see stack_item_t::group */
#define ST_G_VALUE      2
#define ST_SLIDER_MIN_W 64
#define ST_PER_ROW      4 /* row, label, slider and value */
#define ICONS_PER_ROW   3 /* label, slider and value */
#define NBUTTONS        3
#define ST_MAX          (1 + CONFDLG_MAX_ROWS * ST_PER_ROW + 3 + NBUTTONS)
#define ICONS_MAX       (CONFDLG_MAX_ROWS * ICONS_PER_ROW + NBUTTONS)

static int *confdlg_field(confdlg_t *conf, int row)
{
  return (int *) ((char *) conf->config + conf->desc->rows[row].offset);
}

/* the row's field, clamped to the row's range: a saved config may hold a
 * value from outside today's range */
static int confdlg_value(confdlg_t *conf, int row)
{
  const confdlg_row_t *r;

  r = &conf->desc->rows[row];

  return CLAMP(*confdlg_field(conf, row), r->min, r->max);
}

/* resync the rows to the config; called on every reveal */
static result_t confdlg_fillout(void *opaque)
{
  result_t   rc;
  confdlg_t *conf;
  int        row;

  conf = opaque;

  rc = result_OK;
  for (row = 0; row < conf->desc->nrows && rc == result_OK; row++)
    if (conf->sets[row] != NULL)
      rc = wuss_stringset_set_index(conf->sets[row],
                                    confdlg_value(conf, row) -
                                    conf->desc->rows[row].min);
    else
      rc = wuss_slider_row_set(wuss_dialogue_window(conf->dialogue),
                               &conf->rows[row], confdlg_value(conf, row));

  return rc;
}

static void confdlg_destroy_sets(confdlg_t *conf)
{
  int row;

  for (row = 0; row < CONFDLG_MAX_ROWS; row++)
  {
    wuss_stringset_destroy(conf->sets[row]);
    conf->sets[row] = NULL;
  }
}

/* the widest of a string set row's strings */
static int confdlg_widest(const wuss_t *wuss, const confdlg_row_t *r)
{
  int widest;
  int i;

  widest = 0;
  for (i = 0; i <= r->max - r->min; i++)
    widest = MAX(widest, task_text_width(wuss, r->strings[i]));

  return widest;
}

/* Close the menu chain the dialogue hangs from, or the dialogue itself when
 * it was shown standalone (as from a graph node). */
static void confdlg_dismiss(confdlg_t *conf)
{
  wuss_menu_close(conf->instance->menu_handle);
  conf->instance->menu_handle = NULL;
  (void) wuss_dialogue_hide(conf->dialogue);
}

/* SELECT dismisses the menu chain; ADJUST resets the sliders instead */
static result_t confdlg_cancel(wuss_button_t button, void *opaque)
{
  confdlg_t *conf;

  conf = opaque;

  if (button & wuss_BUTTON_SELECT)
    confdlg_dismiss(conf);
  else if (button & wuss_BUTTON_ADJUST)
    return confdlg_fillout(conf);

  return result_OK;
}

/* SELECT applies and dismisses; ADJUST applies and leaves the dialogue open.
 * old is the value rows[0] held before the change. */
static result_t confdlg_commit(confdlg_t    *conf,
                               wuss_button_t button,
                               int           old)
{
  int row;

  if (button & wuss_BUTTON_SELECT)
    confdlg_dismiss(conf);
  else if (!(button & wuss_BUTTON_ADJUST))
    return result_OK;

  for (row = 0; row < conf->desc->nrows; row++)
    if (conf->sets[row] != NULL)
      *confdlg_field(conf, row) = wuss_stringset_get_index(conf->sets[row]) +
                                  conf->desc->rows[row].min;
    else
      *confdlg_field(conf, row) = wuss_icon_get_value(conf->rows[row].slider);

  return conf->desc->applied(conf->instance, old);
}

static result_t confdlg_apply(wuss_button_t button, void *opaque)
{
  confdlg_t *conf;

  conf = opaque;

  return confdlg_commit(conf, button, *confdlg_field(conf, 0));
}

static result_t confdlg_default(wuss_button_t button, void *opaque)
{
  result_t   rc;
  confdlg_t *conf;
  int        old;

  conf = opaque;

  old = *confdlg_field(conf, 0);
  memcpy(conf->config, conf->desc->defaults, conf->desc->config_size);
  rc = confdlg_fillout(conf);
  if (rc != result_OK)
    return rc;

  return confdlg_commit(conf, button, old);
}

/* stack item index of icon number icon, in creation order */
static int confdlg_icon_item(const confdlg_t *conf, int icon)
{
  int row_icons;

  row_icons = conf->desc->nrows * ICONS_PER_ROW;
  if (icon < row_icons)
    return 1 + icon / ICONS_PER_ROW * ST_PER_ROW + 1 + icon % ICONS_PER_ROW;
  else
    return 1 + conf->desc->nrows * ST_PER_ROW + 3 + (icon - row_icons);
}

/* lay the dialogue out for the current desktop font */
static result_t confdlg_solve(const confdlg_t *conf,
                              size2d_t        *size,
                              box_t            boxes[ST_MAX])
{
  result_t             rc;
  stack_item_t         items[ST_MAX];
  wuss_t              *wuss;
  int                  label_h;
  int                  slider_h;
  int                  field_h;
  int                  button_h;
  const confdlg_row_t *r;
  int                  row;
  int                  st;
  int                  row_h;
  int                  min_w;
  int                  value_w;
  int                  button_w;
  int                  btns;
  int                  bbox;
  box_t                root;

  wuss     = conf->instance->wuss;
  label_h  = wuss_std_height(wuss, wuss_STD_LABEL);
  slider_h = wuss_std_height(wuss, wuss_STD_SLIDER);
  field_h  = wuss_std_height(wuss, wuss_STD_FIELD);
  button_h = wuss_std_height(wuss, wuss_STD_SECONDARY_BUTTON);

  items[0] = (stack_item_t) { .kind = stack_KIND_VBOX, .parent = -1,
                              .gap = wuss_STD_GAP, .pad = wuss_STD_INSETS };

  for (row = 0; row < conf->desc->nrows; row++)
  {
    r  = &conf->desc->rows[row];
    st = 1 + row * ST_PER_ROW;

    if (r->strings != NULL)
    {
      /* the set takes the slider's place: its widest entry beside a square
       * arrow; the value stays empty */
      row_h   = field_h;
      min_w   = task_field_width(wuss, "") + confdlg_widest(wuss, r) +
                wuss_STD_GAP + field_h;
      value_w = 0;
    }
    else
    {
      row_h   = slider_h;
      min_w   = ST_SLIDER_MIN_W;
      value_w = wuss_slider_row_value_width(wuss, NULL, r->min, r->max);
    }

    items[st]     = (stack_item_t) STACK_HBOX(0, row_h, wuss_STD_GAP, stack_ALIGN_START);
    items[st + 1] = (stack_item_t) STACK_LEAF_GROUP(st, task_text_width(wuss, r->label), label_h, stack_ALIGN_CENTRE, ST_G_LABEL);
    items[st + 2] = (stack_item_t) STACK_LEAF_EX(st, 0, row_h, stack_ALIGN_CENTRE, 1, min_w, 0);
    items[st + 3] = (stack_item_t) STACK_LEAF_GROUP(st, value_w, label_h, stack_ALIGN_CENTRE, ST_G_VALUE);
  }

  /* a spacer in the label group puts the buttons under the sliders */
  button_w = task_button_width(wuss, "Default", wuss_STD_SECONDARY_BUTTON_BORDER);
  btns     = 1 + conf->desc->nrows * ST_PER_ROW;
  bbox     = btns + 2;

  items[btns]     = (stack_item_t) STACK_HBOX(0, button_h, wuss_STD_GAP, stack_ALIGN_START);
  items[btns + 1] = (stack_item_t) STACK_SPACER_GROUP(btns, 0, ST_G_LABEL);
  items[bbox]     = (stack_item_t) { .kind = stack_KIND_HBOX, .parent = btns,
                                     .gap = wuss_STD_GAP, .flex = 1 };
  for (st = bbox + 1; st <= bbox + NBUTTONS; st++)
    items[st] = (stack_item_t) STACK_LEAF_EX(bbox, 0, button_h, stack_ALIGN_CENTRE, 1, button_w, 0);

  rc = stack_smallest(items, bbox + NBUTTONS + 1, size);
  if (rc != result_OK)
    return rc;

  root = (box_t) BOX_POS_SIZE(0, 0, size->w, size->h);
  return stack_solve(items, bbox + NBUTTONS + 1, &root, boxes);
}

static result_t confdlg_relayout(confdlg_t *conf)
{
  result_t       rc;
  size2d_t       size;
  box_t          boxes[ST_MAX];
  wuss_window_t *window;
  int            icon;
  int            row;

  rc = confdlg_solve(conf, &size, boxes);
  if (rc != result_OK)
    return rc;

  window = wuss_dialogue_window(conf->dialogue);

  rc = task_fit_window(window, size);
  if (rc != result_OK)
    return rc;

  for (icon = 0; icon < conf->desc->nrows * ICONS_PER_ROW + NBUTTONS; icon++)
    if (conf->icons[icon] != NULL)
      wuss_icon_set_bbox(window, conf->icons[icon],
                         &boxes[confdlg_icon_item(conf, icon)]);

  for (row = 0; row < conf->desc->nrows; row++)
    if (conf->sets[row] != NULL)
      wuss_stringset_set_bbox(conf->sets[row],
                              &boxes[confdlg_icon_item(conf,
                                                       row * ICONS_PER_ROW +
                                                       1)]);

  return result_OK;
}

result_t confdlg_create(confdlg_t            *conf,
                        taskapp_instance_t   *instance,
                        const confdlg_desc_t *desc,
                        void                 *config)
{
  static const char *const button_names[NBUTTONS] =
  {
    "Default", "Cancel", "Apply"
  };

  result_t               rc;
  box_t                  boxes[ST_MAX];
  size2d_t               min_sz;
  int                    nspecs;
  int                    row;
  const confdlg_row_t   *r;
  int                    icon;
  int                    slots[ICONS_MAX];
  wuss_icon_spec_t       specs[ICONS_MAX];
  char                   bufs[CONFDLG_MAX_ROWS][WUSS_SLIDER_ROW_BUF];
  int                    i;
  wuss_icon_t           *made[ICONS_MAX];
  wuss_dialogue_action_t actions[NBUTTONS];

  if (desc->nrows > CONFDLG_MAX_ROWS)
    return result_BAD_ARG;

  conf->instance = instance;
  conf->desc     = desc;
  conf->config   = config;
  memset(conf->sets, 0, sizeof(conf->sets));

  rc = confdlg_solve(conf, &min_sz, boxes);
  if (rc != result_OK)
    return rc;

  rc = wuss_dialogue_create(instance->delegate, min_sz, "Configuration",
                            confdlg_fillout, conf, &conf->dialogue);
  if (rc != result_OK)
    return rc;

  wuss_dialogue_set_focusable(conf->dialogue, 0); /* no writables */

  /* specs[] is packed, as a string set row has no slider or value icon;
   * slots[] maps each spec back to its place in conf->icons */
  nspecs = 0;
  for (row = 0; row < desc->nrows; row++)
  {
    r    = &desc->rows[row];
    icon = row * ICONS_PER_ROW;

    slots[nspecs] = icon;
    wuss_icon_spec_label(&specs[nspecs++],
                         boxes[confdlg_icon_item(conf, icon)], r->label,
                         wuss_ICON_FLAGS_JUSTIFY_RIGHT);
    if (r->strings != NULL)
      continue;

    slots[nspecs]     = icon + 1;
    slots[nspecs + 1] = icon + 2;
    wuss_icon_spec_slider_row(&specs[nspecs], &specs[nspecs + 1],
                              boxes[confdlg_icon_item(conf, icon + 1)],
                              boxes[confdlg_icon_item(conf, icon + 2)],
                              wuss_SLIDER_HORIZONTAL,
                              r->min, r->max, confdlg_value(conf, row), NULL,
                              r->step, bufs[row], sizeof(bufs[row]));
    nspecs += 2;
  }

  icon = desc->nrows * ICONS_PER_ROW;
  for (i = 0; i < NBUTTONS; i++)
  {
    slots[nspecs] = icon + i;
    wuss_icon_spec_action(&specs[nspecs++],
                          boxes[confdlg_icon_item(conf, icon + i)],
                          button_names[i], 0);
  }

  rc = wuss_icon_create_array(wuss_dialogue_window(conf->dialogue), specs,
                              nspecs, made);
  if (rc != result_OK)
    goto exit;

  memset(conf->icons, 0, sizeof(conf->icons));
  for (i = 0; i < nspecs; i++)
    conf->icons[slots[i]] = made[i];

  for (row = 0; row < desc->nrows; row++)
  {
    r = &desc->rows[row];
    if (r->strings != NULL)
    {
      rc = wuss_stringset_create(wuss_dialogue_window(conf->dialogue),
                                 boxes[confdlg_icon_item(conf,
                                                         row * ICONS_PER_ROW + 1)],
                                 r->label, -1, r->strings,
                                 r->max - r->min + 1, NULL, NULL,
                                 &conf->sets[row]);
      if (rc != result_OK)
        goto exit;
      rc = wuss_stringset_set_index(conf->sets[row],
                                    confdlg_value(conf, row) - r->min);
      if (rc != result_OK)
        goto exit;
    }
    else
    {
      wuss_slider_row_bind(&conf->rows[row],
                           conf->icons[row * ICONS_PER_ROW + 1],
                           conf->icons[row * ICONS_PER_ROW + 2], NULL,
                           r->min, r->max, r->step);
    }
  }

  actions[0].icon = conf->icons[icon];
  actions[0].fn   = confdlg_default;
  actions[1].icon = conf->icons[icon + 1];
  actions[1].fn   = confdlg_cancel;
  actions[2].icon = conf->icons[icon + 2];
  actions[2].fn   = confdlg_apply;

  rc = wuss_dialogue_set_actions(conf->dialogue, actions, NBUTTONS);
  if (rc != result_OK)
    goto exit;

  return result_OK;

exit:
  confdlg_destroy_sets(conf);
  wuss_dialogue_destroy(conf->dialogue);
  conf->dialogue = NULL;
  return rc;
}

result_t confdlg_event(confdlg_t          *conf,
                       wuss_window_t      *window,
                       const wuss_event_t *event)
{
  result_t rc;
  int      row;

  if (conf->dialogue == NULL)
    return result_OK; /* gone with the document's window */

  switch (event->kind)
  {
  case wuss_EVENT_ICON:
    if (window != wuss_dialogue_window(conf->dialogue))
      return result_OK;

    for (row = 0; row < conf->desc->nrows; row++)
      if (conf->sets[row] != NULL)
      {
        if (wuss_stringset_handle_event(conf->sets[row], event, &rc))
          return rc;
      }
      else if (wuss_slider_row_event(window, &conf->rows[row], event, NULL))
      {
        return result_OK;
      }

    if (wuss_dialogue_handle_icon(conf->dialogue, event, &rc))
      return rc;

    return result_OK;

  case wuss_EVENT_PRE_SHOW:
    if (window == wuss_dialogue_window(conf->dialogue))
    {
      rc = wuss_dialogue_handle_pre_show(conf->dialogue);
      if (rc != result_OK)
        return rc;
    }

    if (event->data.pre_show.handle == NULL)
      return result_OK;

    return wuss_menu_open_window_now(event->data.pre_show.handle,
                                     event->data.pre_show.index);

  case wuss_EVENT_CLOSE:
    /* the document is going, so its dialogue goes too. Left open, the
     * dialogue's window would keep the instance's task, and so the
     * instance, alive. */
    if (window != NULL && window == conf->instance->window)
    {
      confdlg_destroy_sets(conf);
      wuss_dialogue_destroy(conf->dialogue);
      conf->dialogue = NULL;
      return result_OK;
    }

    wuss_dialogue_handle_close(conf->dialogue, window);
    return result_OK;

  case wuss_EVENT_RELAYOUT:
    if (window != wuss_dialogue_window(conf->dialogue))
      return result_OK;

    return confdlg_relayout(conf);

  case wuss_EVENT_MENU_SELECT:
  case wuss_EVENT_MENU_CLOSED:
    for (row = 0; row < conf->desc->nrows; row++)
      if (conf->sets[row] != NULL &&
          wuss_stringset_handle_event(conf->sets[row], event, &rc))
        return rc;

    return result_OK;

  case wuss_EVENT_QUIT:
    confdlg_destroy_sets(conf);
    wuss_dialogue_destroy(conf->dialogue);
    return result_OK;

  default:
    return result_OK;
  }
}

#endif /* WUSS_APP */
