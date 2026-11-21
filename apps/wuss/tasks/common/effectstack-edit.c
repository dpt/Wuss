/* wuss/tasks/common/effectstack-edit.c -- effect stack editing dialogues */

#ifdef WUSS_APP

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

  wuss_slider_row_t   level_row;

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

  rc = wuss_dialogue_create(&dlg->dialogue, edit->stack->base->delegate,
                            SIZE2D(width, height), "Blur", edit_blur_fillout,
                            dlg);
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

/* ----- level ----- */

static result_t edit_level_fillout(void *opaque)
{
  effectstack_dlg_t *dlg;

  dlg = opaque;

  return wuss_slider_row_set(wuss_dialogue_window(dlg->dialogue),
                             &dlg->edit->level_row, dlg->edit->stack->level);
}

static result_t edit_level_create(effectstack_edit_t *edit)
{
  static const int detents[] = { 0, 100 }; /* no effect, full effect */

  result_t           rc;
  effectstack_dlg_t *dlg;
  wuss_t            *wuss;
  wuss_icon_spec_t   specs[3];
  wuss_icon_t       *made[3];
  char               buf[WUSS_SLIDER_ROW_BUF];
  int                label_w, value_w, width, height;

  dlg  = &edit->dlg[EFFECTSTACK_EDIT_LEVEL];
  wuss = edit->stack->base->wuss;

  label_w = task_text_width(wuss, "Level");
  value_w = wuss_slider_row_value_width(wuss, "%d%%", EFFECTSTACK_LEVEL_MIN,
                                        EFFECTSTACK_LEVEL_MAX);
  width   = 2 * wuss_STD_INSET + label_w + EDIT_SLIDER_W + value_w +
            2 * wuss_STD_GAP;
  height  = 2 * wuss_STD_INSET + wuss_std_height(wuss, wuss_STD_SLIDER);

  rc = wuss_dialogue_create(&dlg->dialogue, edit->stack->base->delegate,
                            SIZE2D(width, height), "Level",
                            edit_level_fillout, dlg);
  if (rc != result_OK)
    return rc;

  wuss_dialogue_set_focusable(dlg->dialogue, 0);

  task_slider_row_specs(wuss, &specs[0], &specs[1], &specs[2], wuss_STD_INSET,
                        wuss_STD_INSET, label_w, EDIT_SLIDER_W, value_w,
                        "Level", EFFECTSTACK_LEVEL_MIN, EFFECTSTACK_LEVEL_MAX,
                        edit->stack->level, "%d%%", buf);
  specs[1].u.slider.detents  = detents;
  specs[1].u.slider.ndetents = NELEMS(detents);

  rc = wuss_icon_create_array(wuss_dialogue_window(dlg->dialogue), specs,
                              NELEMS(specs), made);
  if (rc != result_OK)
  {
    wuss_dialogue_destroy(dlg->dialogue);
    dlg->dialogue = NULL;
    return rc;
  }

  wuss_slider_row_bind(&edit->level_row, made[1], made[2], "%d%%",
                       EFFECTSTACK_LEVEL_MIN, EFFECTSTACK_LEVEL_MAX, 0);

  return result_OK;
}

static result_t edit_level_icon(effectstack_edit_t *edit,
                                const wuss_event_t *event)
{
  int value;

  if (!wuss_slider_row_event(
        wuss_dialogue_window(edit->dlg[EFFECTSTACK_EDIT_LEVEL].dialogue),
        &edit->level_row, event, &value))
    return result_OK;

  edit->stack->level = value;
  effectstack_changed(edit->stack, 0);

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
    rc = edit_level_create(edit);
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
    return edit_level_icon(edit, event);
  }
}

result_t effectstack_edit_pre_show(effectstack_edit_t      *edit,
                                   effectstack_edit_which_t which)
{
  if (which == EFFECTSTACK_EDIT_TONE)
    edit_tone_target(edit);

  return wuss_dialogue_handle_pre_show(edit->dlg[which].dialogue);
}

#endif /* WUSS_APP */
