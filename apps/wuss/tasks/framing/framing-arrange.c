/* wuss/tasks/framing/framing-arrange.c -- Framing's Arrange dialogue */

#ifdef WUSS_APP

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef FORTIFY
#include "fortify/fortify.h"
#endif

#include "base/utils.h"
#include "geom/box.h"
#include "geom/stack.h"
#include "wuss/icon-spec.h"
#include "wuss/menu.h"

#include "../common/common.h"
#include "framing-arrange.h"

/* ----------------------------------------------------------------------- */

#define PA_DIGITS 4 /* in a spacing */

/* icons, in creation order: a row for each axis, then the buttons */
enum
{
  PA_ICON_LABEL,
  PA_ICON_RADIO, /* framing_ARRANGE__LIMIT of them */
  PA_ICON_SPACING_LABEL = PA_ICON_RADIO + framing_ARRANGE__LIMIT,
  PA_ICON_SPACING,
  PA_ICON__ROW, /* icons in a row */
  PA_ICON_CANCEL = 2 * PA_ICON__ROW,
  PA_ICON_APPLY,
  PA_ICON__COUNT
};

/* layout items. A row's items are its box, then its icons in order. See
 * docs/windowing/wuss-layout.md */
enum
{
  PA_ST_ROOT,
  PA_ST_ROWS,
  PA_ST__ROW     = 1 + PA_ICON__ROW, /* items in a row */
  PA_ST_BUTTONS  = PA_ST_ROWS + 2 * PA_ST__ROW,
  PA_ST_SPACER,
  PA_ST_CANCEL,
  PA_ST_APPLY,
  PA_ST__LIMIT
};

static const char *const g_arrange_names[2][PA_ICON__ROW] =
{
  { "Horizontal", "None", "Left", "Right",  "Centre", "Width",  "Spacing" },
  { "Vertical",   "None", "Top",  "Bottom", "Centre", "Height", "Spacing" }
};

/* ----------------------------------------------------------------------- */

void framing_arrange_spans(const framing_axis_t *axis,
                           int                   page,
                           framing_span_t       *spans,
                           int                   n)
{
  int             first;
  int             room;
  int             i;
  framing_span_t *s;
  int             before; /* the sizes of the spans before this one */
  int             rank;   /* and their count */
  int             j;

  first = (n > 0) ? spans[0].pos : 0;
  room  = page;
  for (i = 0; i < n; i++)
  {
    first = MIN(first, spans[i].pos);
    room -= spans[i].size;
  }

  for (i = 0; i < n; i++)
  {
    s = &spans[i];
    switch (axis->arrange)
    {
    case framing_ARRANGE_START:
      s->to = 0;
      break;

    case framing_ARRANGE_END:
      s->to = page - s->size;
      break;

    case framing_ARRANGE_CENTRE:
      s->to = (page - s->size) / 2;
      break;

    case framing_ARRANGE_SPREAD:
      /* ponytail: O(n^2) in the images selected; sort if they reach
       * thousands */
      before = 0;
      rank   = 0;
      for (j = 0; j < n; j++)
        if (spans[j].pos < s->pos || (spans[j].pos == s->pos && j < i))
        {
          before += spans[j].size;
          rank++;
        }

      if (axis->spacing != framing_SPACING_EVEN)
        s->to = first + before + rank * axis->spacing;
      else if (n > 1)
        s->to = before + room * rank / (n - 1);
      else
        s->to = room / 2;
      break;

    default:
      s->to = s->pos;
      break;
    }
  }
}

/* The last multiple of grid that is not after v, which can be negative */
static int grid_floor(int v, int grid)
{
  int rem;

  rem = v % grid;
  return v - rem - ((rem < 0) ? grid : 0);
}

int framing_snap(int pos, int grid, int lo, int hi)
{
  int to;

  to = grid_floor(pos + grid / 2, grid);
  if (to > hi)
    to = grid_floor(hi, grid);
  else if (to < lo)
    to = grid_floor(lo + grid - 1, grid);

  if (to < lo || to > hi)
    return CLAMP(pos, lo, hi);

  return to;
}

/* ----------------------------------------------------------------------- */

/* solve the layout: the window size, and a box for every icon */
static result_t arrangedlg_layout(const wuss_t *wuss,
                                  size2d_t     *size,
                                  box_t         icons[PA_ICON__COUNT])
{
  result_t      rc;
  stack_item_t  items[PA_ST__LIMIT];
  int           row_h;
  int           row;
  int           base;
  int           i;
  stack_item_t *item;
  box_t         root;
  box_t         boxes[PA_ST__LIMIT];

  memset(items, 0, sizeof(items));

  items[PA_ST_ROOT] = (stack_item_t) { .kind   = stack_KIND_VBOX,
                                       .parent = -1,
                                       .gap    = wuss_STD_GAP,
                                       .pad    = wuss_STD_INSETS };

  row_h = MAX(wuss_std_height(wuss, wuss_STD_FIELD), wuss_STD_GLYPH_SIZE);
  for (row = 0; row < 2; row++)
  {
    base        = PA_ST_ROWS + row * PA_ST__ROW;
    items[base] = (stack_item_t) STACK_HBOX(PA_ST_ROOT, row_h, wuss_STD_GAP,
                                            stack_ALIGN_START);
    for (i = 0; i < PA_ICON__ROW; i++)
    {
      item = &items[base + 1 + i];
      /* a size group for each column, so that the rows line up */
      *item = (stack_item_t) STACK_LEAF_GROUP(base, 0, row_h,
                                              stack_ALIGN_CENTRE, i + 1);
      if (i == PA_ICON_SPACING)
      {
        item->axis_size  = task_field_width(wuss, "99999");
        item->cross_size = wuss_std_height(wuss, wuss_STD_FIELD);
        continue;
      }
      item->axis_size = task_text_width(wuss, g_arrange_names[row][i]);
      if (i >= PA_ICON_RADIO && i < PA_ICON_SPACING_LABEL)
        item->axis_size += wuss_STD_GLYPH_SIZE;
    }
  }

  items[PA_ST_BUTTONS] = (stack_item_t)
    STACK_HBOX(PA_ST_ROOT, wuss_std_height(wuss, wuss_STD_PRIMARY_BUTTON),
               wuss_STD_GAP, stack_ALIGN_END);
  items[PA_ST_SPACER]  = (stack_item_t) STACK_SPACER(PA_ST_BUTTONS, 1);
  items[PA_ST_CANCEL]  = (stack_item_t)
    STACK_LEAF(PA_ST_BUTTONS,
               task_button_width(wuss, "Cancel",
                                 wuss_STD_SECONDARY_BUTTON_BORDER),
               wuss_std_height(wuss, wuss_STD_SECONDARY_BUTTON),
               stack_ALIGN_CENTRE);
  items[PA_ST_APPLY]   = (stack_item_t)
    STACK_LEAF(PA_ST_BUTTONS,
               task_button_width(wuss, "Apply",
                                 wuss_STD_PRIMARY_BUTTON_BORDER),
               wuss_std_height(wuss, wuss_STD_PRIMARY_BUTTON),
               stack_ALIGN_CENTRE);

  rc = stack_smallest(items, NELEMS(items), size);
  if (rc != result_OK)
    return rc;

  root = (box_t) BOX_POS_SIZE(0, 0, size->w, size->h);
  rc   = stack_solve(items, NELEMS(items), &root, boxes);
  if (rc != result_OK)
    return rc;

  for (row = 0; row < 2; row++)
    memcpy(&icons[row * PA_ICON__ROW],
           &boxes[PA_ST_ROWS + row * PA_ST__ROW + 1],
           PA_ICON__ROW * sizeof(*icons));
  icons[PA_ICON_CANCEL] = boxes[PA_ST_CANCEL];
  icons[PA_ICON_APPLY]  = boxes[PA_ST_APPLY];

  return result_OK;
}

static result_t arrangedlg_relayout(framing_arrangedlg_t *dlg)
{
  result_t       rc;
  size2d_t       size;
  box_t          boxes[PA_ICON__COUNT];
  wuss_window_t *window;
  int            i;

  rc = arrangedlg_layout(dlg->instance->wuss, &size, boxes);
  if (rc != result_OK)
    return rc;

  window = wuss_dialogue_window(dlg->dialogue);
  rc     = task_fit_window(window, size);
  if (rc != result_OK)
    return rc;

  for (i = 0; i < PA_ICON__COUNT; i++)
    wuss_icon_set_bbox(window, dlg->icons[i], &boxes[i]);

  return result_OK;
}

/* ----------------------------------------------------------------------- */

/* wuss_dialogue_fillout_fn_t: show what was last applied, so that Cancel
 * forgets any changes */
static result_t arrangedlg_fillout(void *opaque)
{
  result_t              rc;
  framing_arrangedlg_t *dlg;
  wuss_window_t        *window;
  int                   row;
  const framing_axis_t *axis;
  wuss_icon_t         **icons;
  char                  text[PA_DIGITS + 2];

  dlg    = opaque;
  window = wuss_dialogue_window(dlg->dialogue);

  for (row = 0; row < 2; row++)
  {
    axis  = &dlg->axes[row];
    icons = &dlg->icons[row * PA_ICON__ROW];

    wuss_icon_set_selected(window, icons[PA_ICON_RADIO + axis->arrange], 1);

    text[0] = '\0';
    if (axis->spacing != framing_SPACING_EVEN)
      snprintf(text, sizeof(text), "%d", axis->spacing);
    rc = wuss_icon_set_text(window, icons[PA_ICON_SPACING], text);
    if (rc != result_OK)
      return rc;
  }

  return result_OK;
}

/* close the menu that shows the dialogue, telling the task */
static void arrangedlg_dismiss(framing_arrangedlg_t *dlg)
{
  wuss_menu_dismiss(dlg->instance->menu_handle);
}

static result_t arrangedlg_cancel(wuss_button_t button, void *opaque)
{
  /* ADJUST leaves the dialogue open, but forgets the changes */
  if (button & wuss_BUTTON_ADJUST)
    return arrangedlg_fillout(opaque);

  arrangedlg_dismiss(opaque);
  return result_OK;
}

static result_t arrangedlg_apply(wuss_button_t button, void *opaque)
{
  result_t              rc;
  framing_arrangedlg_t *dlg;
  int                   row;
  framing_axis_t       *axis;
  wuss_icon_t         **icons;
  int                   i;
  const char           *text;

  dlg = opaque;

  for (row = 0; row < 2; row++)
  {
    axis  = &dlg->axes[row];
    icons = &dlg->icons[row * PA_ICON__ROW];

    axis->arrange = framing_ARRANGE_NONE;
    for (i = 0; i < framing_ARRANGE__LIMIT; i++)
      if (wuss_icon_get_selected(icons[PA_ICON_RADIO + i]))
        axis->arrange = (framing_arrange_t) i;

    /* the field takes only digits, and few enough to fit an int */
    text          = wuss_icon_get_text(icons[PA_ICON_SPACING]);
    axis->spacing = (text[0] == '\0') ? framing_SPACING_EVEN : atoi(text);
  }

  /* before the menu closes, as that can clear the selection */
  rc = dlg->apply(dlg->instance, &dlg->axes[0], &dlg->axes[1]);

  if (!(button & wuss_BUTTON_ADJUST))
    arrangedlg_dismiss(dlg);

  return rc;
}

/* ----------------------------------------------------------------------- */

result_t framing_arrangedlg_create(framing_arrangedlg_t *dlg,
                                   taskapp_instance_t   *instance,
                                   framing_arrange_fn_t *apply)
{
  result_t               rc;
  size2d_t               size;
  box_t                  boxes[PA_ICON__COUNT];
  wuss_icon_spec_t       specs[PA_ICON__COUNT];
  int                    row;
  int                    base;
  int                    i;
  wuss_dialogue_action_t actions[2];

  assert(NELEMS(dlg->icons) == PA_ICON__COUNT);

  memset(dlg, 0, sizeof(*dlg));
  dlg->instance = instance;
  dlg->apply    = apply;

  rc = arrangedlg_layout(instance->wuss, &size, boxes);
  if (rc != result_OK)
    return rc;

  rc = wuss_dialogue_create(instance->delegate, size, "Arrange",
                            arrangedlg_fillout, dlg, &dlg->dialogue);
  if (rc != result_OK)
    return rc;

  for (row = 0; row < 2; row++)
  {
    base = row * PA_ICON__ROW;
    wuss_icon_spec_label(&specs[base + PA_ICON_LABEL],
                         boxes[base + PA_ICON_LABEL],
                         g_arrange_names[row][PA_ICON_LABEL],
                         wuss_ICON_FLAGS_JUSTIFY_RIGHT);
    for (i = PA_ICON_RADIO; i < PA_ICON_SPACING_LABEL; i++)
      wuss_icon_spec_radio(&specs[base + i], boxes[base + i],
                           g_arrange_names[row][i], row + 1);
    wuss_icon_spec_label(&specs[base + PA_ICON_SPACING_LABEL],
                         boxes[base + PA_ICON_SPACING_LABEL],
                         g_arrange_names[row][PA_ICON_SPACING_LABEL],
                         wuss_ICON_FLAGS_JUSTIFY_RIGHT);
    wuss_icon_spec_writable(&specs[base + PA_ICON_SPACING],
                            boxes[base + PA_ICON_SPACING], "", PA_DIGITS + 1,
                            wuss_ICON_FLAGS_JUSTIFY_CENTRE);
    specs[base + PA_ICON_SPACING].validation = wuss_VALIDATION_UNSIGNED;
  }
  wuss_icon_spec_action(&specs[PA_ICON_CANCEL], boxes[PA_ICON_CANCEL],
                        "Cancel", 0);
  wuss_icon_spec_action(&specs[PA_ICON_APPLY], boxes[PA_ICON_APPLY], "Apply",
                        1);

  rc = wuss_icon_create_array(wuss_dialogue_window(dlg->dialogue), specs,
                              PA_ICON__COUNT, dlg->icons);
  if (rc != result_OK)
    return rc;

  actions[0].icon = dlg->icons[PA_ICON_CANCEL];
  actions[0].fn   = arrangedlg_cancel;
  actions[1].icon = dlg->icons[PA_ICON_APPLY];
  actions[1].fn   = arrangedlg_apply;
  wuss_dialogue_set_cancel(dlg->dialogue, dlg->icons[PA_ICON_CANCEL]);

  return wuss_dialogue_set_actions(dlg->dialogue, actions, 2);
}

void framing_arrangedlg_destroy(framing_arrangedlg_t *dlg)
{
  wuss_dialogue_destroy(dlg->dialogue);
  dlg->dialogue = NULL;
}

result_t framing_arrangedlg_event(framing_arrangedlg_t *dlg,
                                  const wuss_event_t   *event)
{
  result_t rc;

  switch (event->kind)
  {
  case wuss_EVENT_ICON:
    rc = result_OK;
    (void) wuss_dialogue_handle_icon(dlg->dialogue, event, &rc);
    return rc;

  case wuss_EVENT_KEY:
    rc = result_WUSS_KEY_UNCLAIMED;
    (void) wuss_dialogue_handle_key(dlg->dialogue, event, &rc);
    return rc;

  case wuss_EVENT_PRE_SHOW:
    rc = wuss_dialogue_handle_pre_show(dlg->dialogue);
    if (rc != result_OK || event->data.pre_show.handle == NULL)
      return rc;
    return wuss_menu_open_window_now(event->data.pre_show.handle,
                                     event->data.pre_show.index);

  case wuss_EVENT_RELAYOUT:
    return arrangedlg_relayout(dlg);

  case wuss_EVENT_CLOSE:
    wuss_dialogue_handle_close(dlg->dialogue,
                               wuss_dialogue_window(dlg->dialogue));
    return result_OK;

  default:
    return result_OK;
  }
}

#endif /* WUSS_APP */
