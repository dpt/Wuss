/* wuss/tasks/common/effectstack-edit.c -- effect stack editing dialogues */

#ifdef WUSS_APP

#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef FORTIFY
#include "fortify/fortify.h"
#endif

#include "base/utils.h"
#include "wuss/component/dialogue.h"
#include "wuss/icon.h"
#include "wuss/icon-spec.h"

#include "effectstack-edit.h"
#include "toneedit.h"
#include "common.h"

#define EDIT_SLIDER_W  128
#define EDIT_NROWS     5 /* in edit_rows */

typedef struct effectstack_dlg
{
  effectstack_edit_t      *edit;
  effectstack_edit_which_t which;
  wuss_dialogue_t       *dialogue;
}
effectstack_dlg_t;

struct effectstack_edit
{
  effectstack_t      *stack;
  effectstack_dlg_t     dlg[EFFECTSTACK_EDIT__LIMIT];

  wuss_icon_t        *blur_radio[2];
  wuss_slider_row_t   blur_row;

  wuss_slider_row_t   rows[EDIT_NROWS]; /* as edit_rows */

  toneedit_t         *tone; /* its dialogue is dlg[EFFECTSTACK_EDIT_TONE]'s */
};

/* ----- blur ----- */

static result_t edit_blur_fillout(void *opaque)
{
  effectstack_dlg_t     *dlg;
  effectstack_edit_t    *edit;
  effectstack_element_t *el;
  wuss_window_t         *window;
  result_t               rc;

  dlg    = opaque;
  edit   = dlg->edit;
  window = wuss_dialogue_window(dlg->dialogue);
  el     = effectstack_selected(edit->stack, NULL);
  if (el == NULL || el->type != EFFECTSTACK_BLUR)
    return result_OK;

  wuss_icon_set_selected(window, edit->blur_radio[0],
                         el->u.blur.method == effects_blur_BOX);
  wuss_icon_set_selected(window, edit->blur_radio[1],
                         el->u.blur.method == effects_blur_GAUSSIAN);
  rc = wuss_slider_row_set(window, &edit->blur_row, el->u.blur.amount);

  return rc;
}

static result_t edit_blur_create(effectstack_edit_t *edit)
{
  result_t           rc;
  effectstack_dlg_t *dlg;
  wuss_t            *wuss;
  wuss_icon_spec_t   specs[5];
  wuss_icon_t       *made[5];
  char               buf[WUSS_SLIDER_ROW_BUF];
  int                label_w, value_w, radio_w, width, height;
  int                x, y;
  box_t              box;

  dlg  = &edit->dlg[EFFECTSTACK_EDIT_BLUR];
  wuss = edit->stack->base->wuss;

  label_w = task_text_width(wuss, "Radius");
  value_w = wuss_slider_row_value_width(wuss, "%d", effects_blur_MIN_AMOUNT,
                                        effects_blur_MAX_AMOUNT);
  radio_w = wuss_STD_GLYPH_SIZE + wuss_STD_GAP +
            MAX(task_text_width(wuss, "Box"), task_text_width(wuss, "Gaussian"));
  width   = 2 * wuss_STD_INSET + label_w + EDIT_SLIDER_W + value_w +
            2 * wuss_STD_GAP;
  width   = MAX(width, 2 * wuss_STD_INSET + 2 * radio_w + wuss_STD_GAP);
  height  = 2 * wuss_STD_INSET + wuss_STD_GLYPH_SIZE + wuss_STD_GAP +
            wuss_std_height(wuss, wuss_STD_SLIDER);

  rc = wuss_dialogue_create(edit->stack->base->delegate,
                            SIZE2D(width, height), "Blur", edit_blur_fillout,
                            dlg, &dlg->dialogue);
  if (rc != result_OK)
    return rc;

  wuss_dialogue_set_focusable(dlg->dialogue, 0);

  x   = wuss_STD_INSET;
  y   = wuss_STD_INSET;
  box = (box_t) BOX_POS_SIZE(x, y, radio_w, wuss_STD_GLYPH_SIZE);
  wuss_icon_spec_radio(&specs[0], box, "Box", 1);
  box = (box_t) BOX_POS_SIZE(x + radio_w + wuss_STD_GAP, y, radio_w,
                             wuss_STD_GLYPH_SIZE);
  wuss_icon_spec_radio(&specs[1], box, "Gaussian", 1);

  y += wuss_STD_GLYPH_SIZE + wuss_STD_GAP;
  task_slider_row_specs(wuss, &specs[2], &specs[3], &specs[4], x, y, label_w,
                        EDIT_SLIDER_W, value_w, "Radius",
                        effects_blur_MIN_AMOUNT, effects_blur_MAX_AMOUNT,
                        effects_blur_MIN_AMOUNT, NULL, buf);

  rc = wuss_icon_create_array(wuss_dialogue_window(dlg->dialogue), specs,
                              NELEMS(specs), made);
  if (rc != result_OK)
  {
    wuss_dialogue_destroy(dlg->dialogue);
    dlg->dialogue = NULL;
    return rc;
  }

  edit->blur_radio[0] = made[0];
  edit->blur_radio[1] = made[1];
  wuss_slider_row_bind(&edit->blur_row, made[3], made[4], NULL,
                       effects_blur_MIN_AMOUNT, effects_blur_MAX_AMOUNT, 0);

  return result_OK;
}

static result_t edit_blur_icon(effectstack_edit_t *edit,
                               const wuss_event_t *event)
{
  effectstack_element_t *el;
  wuss_window_t         *window;
  int                    value;
  int                    i;

  window = wuss_dialogue_window(edit->dlg[EFFECTSTACK_EDIT_BLUR].dialogue);
  el     = effectstack_selected(edit->stack, NULL);
  if (el == NULL || el->type != EFFECTSTACK_BLUR)
    return result_OK;

  if (wuss_slider_row_event(window, &edit->blur_row, event, &value))
  {
    el->u.blur.amount = value;
    effectstack_changed(edit->stack, 1);
    return result_OK;
  }

  if (event->data.icon.action != wuss_MOUSE_UP)
    return result_OK;

  for (i = 0; i < 2; i++)
  {
    if (event->data.icon.icon != edit->blur_radio[i])
      continue;

    el->u.blur.method = i == 0 ? effects_blur_BOX : effects_blur_GAUSSIAN;
    effectstack_changed(edit->stack, 1);
  }

  return result_OK;
}

/* ----- tone ----- */

/* toneedit_changed_fn_t */
static void edit_tone_changed(void *opaque)
{
  effectstack_changed(((effectstack_edit_t *) opaque)->stack, 1);
}

/* point the tone dialogue at the selected element's map, or at none */
static void edit_tone_target(effectstack_edit_t *edit)
{
  effectstack_element_t *el;

  el = effectstack_selected(edit->stack, NULL);
  toneedit_set_map(edit->tone, (el != NULL && el->type == EFFECTSTACK_TONE) ?
                   el->u.tone : NULL);
}

static result_t edit_tone_create(effectstack_edit_t *edit)
{
  result_t rc;

  rc = toneedit_create(edit->stack->base->wuss, edit->stack->base->delegate,
                       edit_tone_changed, edit, &edit->tone);
  if (rc != result_OK)
    return rc;

  edit->dlg[EFFECTSTACK_EDIT_TONE].dialogue = toneedit_dialogue(edit->tone);

  return result_OK;
}

static result_t edit_tone_icon(effectstack_edit_t *edit,
                               const wuss_event_t *event)
{
  edit_tone_target(edit);

  return toneedit_icon(edit->tone, event);
}

/* ----- dialogues of nothing but sliders ----- */

/* the sliders, those of each dialogue together */
static const struct
{
  effectstack_edit_which_t which; /* the dialogue it is in */
  const char              *label;
  const char              *fmt;
  int                      min, max;
  size_t                   offset; /* of its int in effectstack_element_t */
}
edit_rows[EDIT_NROWS] =
{
  { EFFECTSTACK_EDIT_HUE, "Hue", "%d", -180, 180,
    offsetof(effectstack_element_t, u.hue.hue) },
  { EFFECTSTACK_EDIT_HUE, "Saturation", "%d%%", 0, effects_hue_MAX_SATURATION,
    offsetof(effectstack_element_t, u.hue.saturation) },
  { EFFECTSTACK_EDIT_HUE, "Lightness", "%d%%", -100, 100,
    offsetof(effectstack_element_t, u.hue.lightness) },
  { EFFECTSTACK_EDIT_RADIUS, "Radius", "%d", effects_rank_MIN_RADIUS,
    effects_rank_MAX_RADIUS, offsetof(effectstack_element_t, u.radius) },
  { EFFECTSTACK_EDIT_EDGES, "Strength", "%d%%", 0, effects_edges_MAX_STRENGTH,
    offsetof(effectstack_element_t, u.strength) }
};

static int *edit_rows_value(effectstack_element_t *el, int row)
{
  return (int *) ((char *) el + edit_rows[row].offset);
}

static result_t edit_rows_fillout(void *opaque)
{
  effectstack_dlg_t     *dlg;
  effectstack_edit_t    *edit;
  effectstack_element_t *el;
  result_t               rc;
  int                    i;

  dlg  = opaque;
  edit = dlg->edit;
  el   = effectstack_selected(edit->stack, NULL);
  if (el == NULL || effectstack_edit_for(el->type) != dlg->which)
    return result_OK;

  rc = result_OK;
  for (i = 0; i < EDIT_NROWS && rc == result_OK; i++)
    if (edit_rows[i].which == dlg->which)
      rc = wuss_slider_row_set(wuss_dialogue_window(dlg->dialogue),
                               &edit->rows[i], *edit_rows_value(el, i));

  return rc;
}

static result_t edit_rows_create(effectstack_edit_t      *edit,
                                 effectstack_edit_which_t which,
                                 const char              *title)
{
  result_t           rc;
  effectstack_dlg_t *dlg;
  wuss_t            *wuss;
  wuss_icon_spec_t   specs[EDIT_NROWS * 3]; /* label, slider and value */
  wuss_icon_t       *made[EDIT_NROWS * 3];
  char               bufs[EDIT_NROWS][WUSS_SLIDER_ROW_BUF];
  int                label_w, value_w, row_h;
  int                first, n;
  int                i, r;

  dlg  = &edit->dlg[which];
  wuss = edit->stack->base->wuss;

  label_w = 0;
  value_w = 0;
  first   = 0;
  n       = 0;
  for (r = 0; r < EDIT_NROWS; r++)
  {
    if (edit_rows[r].which != which)
      continue;

    if (n++ == 0)
      first = r;
    label_w = MAX(label_w, task_text_width(wuss, edit_rows[r].label));
    value_w = MAX(value_w,
                  wuss_slider_row_value_width(wuss, edit_rows[r].fmt,
                                              edit_rows[r].min,
                                              edit_rows[r].max));
  }
  row_h = wuss_std_height(wuss, wuss_STD_SLIDER) + wuss_STD_GAP;

  rc = wuss_dialogue_create(edit->stack->base->delegate,
                            SIZE2D(2 * wuss_STD_INSET + label_w +
                                   EDIT_SLIDER_W + value_w + 2 * wuss_STD_GAP,
                                   2 * wuss_STD_INSET + n * row_h -
                                   wuss_STD_GAP),
                            title, edit_rows_fillout, dlg, &dlg->dialogue);
  if (rc != result_OK)
    return rc;

  wuss_dialogue_set_focusable(dlg->dialogue, 0);

  for (i = 0; i < n; i++)
  {
    r = first + i;
    task_slider_row_specs(wuss, &specs[i * 3], &specs[i * 3 + 1],
                          &specs[i * 3 + 2], wuss_STD_INSET,
                          wuss_STD_INSET + i * row_h, label_w, EDIT_SLIDER_W,
                          value_w, edit_rows[r].label, edit_rows[r].min,
                          edit_rows[r].max, edit_rows[r].min,
                          edit_rows[r].fmt, bufs[i]);
  }

  rc = wuss_icon_create_array(wuss_dialogue_window(dlg->dialogue), specs,
                              n * 3, made);
  if (rc != result_OK)
  {
    wuss_dialogue_destroy(dlg->dialogue);
    dlg->dialogue = NULL;
    return rc;
  }

  for (i = 0; i < n; i++)
  {
    r = first + i;
    wuss_slider_row_bind(&edit->rows[r], made[i * 3 + 1], made[i * 3 + 2],
                         edit_rows[r].fmt, edit_rows[r].min,
                         edit_rows[r].max, 0);
  }

  return result_OK;
}

static result_t edit_rows_icon(effectstack_edit_t      *edit,
                               effectstack_edit_which_t which,
                               const wuss_event_t      *event)
{
  effectstack_element_t *el;
  wuss_window_t         *window;
  int                    value;
  int                    i;

  window = wuss_dialogue_window(edit->dlg[which].dialogue);
  el     = effectstack_selected(edit->stack, NULL);
  if (el == NULL || effectstack_edit_for(el->type) != which)
    return result_OK;

  for (i = 0; i < EDIT_NROWS; i++)
    if (edit_rows[i].which == which &&
        wuss_slider_row_event(window, &edit->rows[i], event, &value))
    {
      *edit_rows_value(el, i) = value;
      effectstack_changed(edit->stack, 1);
      break;
    }

  return result_OK;
}

/* ----------------------------------------------------------------------- */

result_t effectstack_edit_create(effectstack_t       *stack,
                                 effectstack_edit_t **out)
{
  result_t            rc;
  effectstack_edit_t *edit;
  int                 i;

  edit = calloc(1, sizeof(*edit));
  if (edit == NULL)
    return result_OOM;

  edit->stack = stack;
  for (i = 0; i < EFFECTSTACK_EDIT__LIMIT; i++)
  {
    edit->dlg[i].edit  = edit;
    edit->dlg[i].which = i;
  }

  rc = edit_blur_create(edit);
  if (rc == result_OK)
    rc = edit_tone_create(edit);
  if (rc == result_OK)
    rc = edit_rows_create(edit, EFFECTSTACK_EDIT_HUE, "Hue");
  if (rc == result_OK)
    rc = edit_rows_create(edit, EFFECTSTACK_EDIT_RADIUS, "");
  if (rc == result_OK)
    rc = edit_rows_create(edit, EFFECTSTACK_EDIT_EDGES, "Edges");
  if (rc != result_OK)
  {
    effectstack_edit_destroy(edit);
    return rc;
  }

  *out = edit;

  return result_OK;
}

void effectstack_edit_closed(effectstack_edit_t *edit, wuss_window_t *window)
{
  int i;

  if (edit == NULL)
    return;

  for (i = 0; i < EFFECTSTACK_EDIT__LIMIT; i++)
    wuss_dialogue_handle_close(edit->dlg[i].dialogue, window);
}

void effectstack_edit_destroy(effectstack_edit_t *edit)
{
  int i;

  if (edit == NULL)
    return;

  for (i = 0; i < EFFECTSTACK_EDIT__LIMIT; i++)
    if (i != EFFECTSTACK_EDIT_TONE)
      wuss_dialogue_destroy(edit->dlg[i].dialogue);
  toneedit_destroy(edit->tone);
  free(edit);
}

effectstack_edit_which_t effectstack_edit_for(effectstack_type_t type)
{
  switch (type)
  {
  case EFFECTSTACK_TONE:
    return EFFECTSTACK_EDIT_TONE;

  case EFFECTSTACK_HUE:
    return EFFECTSTACK_EDIT_HUE;

  case EFFECTSTACK_MEDIAN:
  case EFFECTSTACK_ERODE:
  case EFFECTSTACK_DILATE:
    return EFFECTSTACK_EDIT_RADIUS;

  case EFFECTSTACK_EDGES:
    return EFFECTSTACK_EDIT_EDGES;

  default:
    return EFFECTSTACK_EDIT_BLUR;
  }
}

wuss_window_t *effectstack_edit_window(const effectstack_edit_t *edit,
                                       effectstack_edit_which_t  which)
{
  return wuss_dialogue_window(edit->dlg[which].dialogue);
}

int effectstack_edit_find(const effectstack_edit_t *edit,
                          const wuss_window_t      *window)
{
  int i;

  for (i = 0; i < EFFECTSTACK_EDIT__LIMIT; i++)
    if (edit->dlg[i].dialogue != NULL &&
        wuss_dialogue_window(edit->dlg[i].dialogue) == window)
      return i;

  return -1;
}

result_t effectstack_edit_icon(effectstack_edit_t      *edit,
                               effectstack_edit_which_t which,
                               const wuss_event_t      *event)
{
  switch (which)
  {
  case EFFECTSTACK_EDIT_BLUR:
    return edit_blur_icon(edit, event);

  case EFFECTSTACK_EDIT_TONE:
    return edit_tone_icon(edit, event);

  default:
    return edit_rows_icon(edit, which, event);
  }
}

result_t effectstack_edit_pre_show(effectstack_edit_t      *edit,
                                   effectstack_edit_which_t which)
{
  effectstack_element_t *el;

  if (which == EFFECTSTACK_EDIT_TONE)
    edit_tone_target(edit);

  /* three effects share this one, so name the one it is open for */
  el = effectstack_selected(edit->stack, NULL);
  if (which == EFFECTSTACK_EDIT_RADIUS && el != NULL)
    wuss_window_set_title(effectstack_edit_window(edit, which),
                          el->type == EFFECTSTACK_MEDIAN ? "Median"
                        : el->type == EFFECTSTACK_ERODE  ? "Erode"
                                                         : "Dilate");

  return wuss_dialogue_handle_pre_show(edit->dlg[which].dialogue);
}

#endif /* WUSS_APP */
