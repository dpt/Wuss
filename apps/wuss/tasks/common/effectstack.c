/* wuss/tasks/common/effectstack.c -- an editable stack of bitmap effects */

#ifdef WUSS_APP

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef FORTIFY
#include "fortify/fortify.h"
#endif

#include "base/debug.h"
#include "base/utils.h"
#include "framebuf/effects.h"
#include "framebuf/tonemap.h"
#include "utils/array.h"
#include "wuss/component/colourmenu.h"
#include "wuss/gadget/gridview.h"
#include "wuss/menu.h"

#include "effectstack.h"
#include "effectstack-edit.h"
#include "common.h"

#define EFFECTSTACK_LABEL_CHARS 22
#define EFFECTSTACK_LIST_ROWS   8
#define EFFECTSTACK_SLIDER_W    128 /* the level slider's least width */
#define EFFECTSTACK_MUTATE      15  /* Mutate's most, percent of a range */

/* the pane's icons */
enum
{
  PANE_ADD,      /* label */
  PANE_ADD_MENU, /* its pop-up arrow */
  PANE_EDIT,
  PANE_DELETE,
  PANE_LABEL,
  PANE_SLIDER,
  PANE_VALUE,
  PANE_RESET,
  PANE_APPLY,
  PANE__LIMIT
};

static const char *const g_names[EFFECTSTACK__LIMIT] =
{
  "Clear",
  "Tone",
  "Grey",
  "Blur",
  "Sharpen",
  "Expand",
  "Equalise",
  "Hue",
  "Invert",
  "Median",
  "Erode",
  "Dilate",
  "Edges"
};

/* the effects' glyphs, in the shared icon pool */
static const char *const g_glyph_names[EFFECTSTACK__LIMIT] =
{
  "effect_clear",
  "effect_tone",
  "effect_grey",
  "effect_blur",
  "effect_sharpen",
  "effect_expand",
  "effect_equalise",
  "effect_hue",
  "effect_invert",
  "effect_median",
  "effect_erode",
  "effect_dilate",
  "effect_edges"
};

/* ----------------------------------------------------------------------- */

/* Make chain and result match source's size and format. */
static result_t effectstack_alloc(effectstack_t  *stack,
                                  const bitmap_t *source)
{
  size_t size;

  if (stack->chain.base != NULL &&
      stack->chain.size.w == source->size.w &&
      stack->chain.size.h == source->size.h &&
      stack->chain.format == source->format &&
      stack->chain.rowbytes == source->rowbytes)
    return result_OK;

  free(stack->chain.base);
  free(stack->result.base);

  size = (size_t) source->rowbytes * source->size.h;

  stack->chain       = *source;
  stack->chain.base  = malloc(size);
  stack->result      = *source;
  stack->result.base = malloc(size);
  if (stack->chain.base == NULL || stack->result.base == NULL)
  {
    free(stack->chain.base);
    free(stack->result.base);
    stack->chain.base  = NULL;
    stack->result.base = NULL;

    return result_OOM;
  }

  return result_OK;
}

result_t effectstack_run(effectstack_t  *stack,
                         const bitmap_t *source,
                         const bitmap_t *mask,
                         int             rechain)
{
  result_t rc;
  int      i;

  if (stack->chain.base == NULL)
    rechain = 1;

  rc = effectstack_alloc(stack, source);
  if (rc != result_OK)
    return rc;

  if (rechain)
  {
    if (stack->nelements == 0)
      memcpy(stack->chain.base, source->base,
             (size_t) source->rowbytes * source->size.h);

    /* rerunning the stack is the slow part: a level drag only blends */
    wuss_hourglass_on(stack->base->wuss);
    rc = result_OK;
    for (i = 0; i < stack->nelements && rc == result_OK; i++)
      rc = effectstack_apply_element(&stack->elements[i], stack->wrap,
                                     i == 0 ? source : &stack->chain,
                                     &stack->chain);
    wuss_hourglass_off(stack->base->wuss);
    if (rc != result_OK)
      return rc;
  }

  rc = effects_blend_extrapolate(source, &stack->chain, &stack->result,
                                 stack->level * 256 / 100);
  if (rc != result_OK || mask == NULL)
    return rc;

  return effects_blend_mask(source, &stack->result, mask, &stack->result);
}

void effectstack_changed(effectstack_t *stack, int rechain)
{
  /* an element's label may show its settings: refresh the list */
  if (rechain && stack->list != NULL)
    (void) wuss_gridview_set_count(stack->list, stack->nelements);

  stack->changed(stack->opaque, rechain);
}

/* ----- the stack ----- */

effectstack_element_t *effectstack_selected(effectstack_t *stack, int *index)
{
  int i;

  if (stack->list == NULL)
    return NULL;

  for (i = 0; i < stack->nelements; i++)
  {
    if (!wuss_gridview_is_selected(stack->list, i))
      continue;

    if (index != NULL)
      *index = i;

    return &stack->elements[i];
  }

  return NULL;
}

/* wuss_gridview_item_fn_t: opaque is the effectstack_t */
static void effectstack_item(wuss_gridview_t      *gridview,
                             int                   index,
                             wuss_gridview_item_t *out,
                             void                 *opaque)
{
  effectstack_t               *stack;
  const effectstack_element_t *el;
  const char                  *name;

  NOT_USED(gridview);

  stack = opaque;
  el    = &stack->elements[index];
  name  = g_names[el->type];

  switch (el->type)
  {
  case EFFECTSTACK_BLUR:
    snprintf(stack->label, sizeof(stack->label), "%s blur %d",
             el->u.blur.method == effects_blur_BOX ? "Box" : "Gaussian",
             el->u.blur.amount);
    break;

  case EFFECTSTACK_CLEAR:
  {
    unsigned int r, g, b;

    colour_get_rgb(&el->u.clear, &r, &g, &b);
    snprintf(stack->label, sizeof(stack->label), "%s %02X%02X%02X", name, r,
             g, b);
    break;
  }

  case EFFECTSTACK_MEDIAN:
  case EFFECTSTACK_ERODE:
  case EFFECTSTACK_DILATE:
    snprintf(stack->label, sizeof(stack->label), "%s %d", name, el->u.radius);
    break;

  case EFFECTSTACK_EDGES:
    snprintf(stack->label, sizeof(stack->label), "%s %d%%", name,
             el->u.strength);
    break;

  default:
    snprintf(stack->label, sizeof(stack->label), "%s", name);
    break;
  }

  out->glyph = stack->glyphs[el->type];
  out->label = stack->label;
}

/* ----- the pane ----- */

/* The pane's icon boxes for a pane width wide: the Add label and its pop-up
 * arrow, then Edit and Delete across the top, the level row under them, its
 * slider taking the spare width, then Reset and, if apply, Apply at the
 * right. */
static void effectstack_pane_boxes(const wuss_t *wuss,
                                   int           width,
                                   int           apply,
                                   box_t         boxes[PANE__LIMIT])
{
  int button_h;
  int label_w;
  int value_w;
  int slider_h;
  int x;
  int y;
  int add_w;
  int arrow_w;
  int button_w;
  int apply_w;
  int apply_h;
  int reset_w;
  int reset_h;

  button_h = wuss_std_height(wuss, wuss_STD_SECONDARY_BUTTON);
  label_w  = task_text_width(wuss, "Level");
  value_w  = wuss_slider_row_value_width(wuss, "%d%%", EFFECTSTACK_LEVEL_MIN,
                                         EFFECTSTACK_LEVEL_MAX);
  slider_h = wuss_std_height(wuss, wuss_STD_SLIDER);

  x       = wuss_STD_INSET;
  y       = wuss_STD_INSET;
  add_w   = task_text_width(wuss, "Add");
  arrow_w = task_arrow_width(wuss);
  boxes[PANE_ADD]      = (box_t) BOX_POS_SIZE(x, y, add_w, button_h);
  x += add_w + wuss_STD_GAP;
  boxes[PANE_ADD_MENU] = task_arrow_box(wuss,
                                        (box_t) BOX_POS_SIZE(x, y, arrow_w,
                                                             button_h));
  x += arrow_w + wuss_STD_GAP;

  /* Edit and Delete share the rest equally, each at least as wide as the
   * wider text; Delete takes the rounding, to end flush with the inset */
  button_w = MAX(task_button_width(wuss, "Edit",
                                   wuss_STD_SECONDARY_BUTTON_BORDER),
                 task_button_width(wuss, "Delete",
                                   wuss_STD_SECONDARY_BUTTON_BORDER));
  button_w = MAX(button_w, (width - wuss_STD_INSET - x - wuss_STD_GAP) / 2);
  boxes[PANE_EDIT]   = (box_t) BOX_POS_SIZE(x, y, button_w, button_h);
  x += button_w + wuss_STD_GAP;
  button_w = MAX(button_w, width - wuss_STD_INSET - x);
  boxes[PANE_DELETE] = (box_t) BOX_POS_SIZE(x, y, button_w, button_h);

  x  = wuss_STD_INSET;
  y += button_h + wuss_STD_GAP;
  boxes[PANE_LABEL]  = (box_t) BOX_POS_SIZE(x, y, label_w, slider_h);
  boxes[PANE_SLIDER] = (box_t) BOX_POS_SIZE(x + label_w + wuss_STD_GAP, y,
                                            width - 2 * wuss_STD_INSET -
                                            label_w - value_w -
                                            2 * wuss_STD_GAP, slider_h);
  boxes[PANE_VALUE]  = (box_t) BOX_POS_SIZE(width - wuss_STD_INSET - value_w,
                                            y, value_w, slider_h);

  apply_w  = task_button_width(wuss, "Apply", wuss_STD_PRIMARY_BUTTON_BORDER);
  apply_h  = wuss_std_height(wuss, wuss_STD_PRIMARY_BUTTON);
  reset_w = task_button_width(wuss, "Reset", wuss_STD_SECONDARY_BUTTON_BORDER);
  reset_h = wuss_std_height(wuss, wuss_STD_SECONDARY_BUTTON);

  x  = width - wuss_STD_INSET;
  y += slider_h + wuss_STD_GAP;
  boxes[PANE_APPLY] = (box_t) BOX_POS_SIZE(x - apply_w, y, apply_w, apply_h);
  if (apply)
  {
    x -= apply_w + wuss_STD_GAP;
    y += (apply_h - reset_h) / 2;
  }
  boxes[PANE_RESET] = (box_t) BOX_POS_SIZE(x - reset_w, y, reset_w, reset_h);
}

/* The pane's icon count: Apply only with an apply function. */
static int effectstack_pane_nicons(const effectstack_t *stack)
{
  return stack->apply != NULL ? PANE__LIMIT : PANE_APPLY;
}

/* Fit the pane's icons to its width. */
static void effectstack_pane_layout(effectstack_t *stack)
{
  box_t content;
  box_t boxes[PANE__LIMIT];
  int   i;

  if (stack->pane == NULL)
    return;

  wuss_window_get_content_bounds(stack->pane, &content);
  effectstack_pane_boxes(stack->base->wuss, content.x1 - content.x0,
                         stack->apply != NULL, boxes);
  for (i = 0; i < effectstack_pane_nicons(stack); i++)
    wuss_icon_set_bbox(stack->pane, stack->pane_icons[i], &boxes[i]);
}

static int effectstack_has_settings(effectstack_type_t type)
{
  switch (type)
  {
  case EFFECTSTACK_CLEAR:
  case EFFECTSTACK_TONE:
  case EFFECTSTACK_BLUR:
  case EFFECTSTACK_HUE:
  case EFFECTSTACK_MEDIAN:
  case EFFECTSTACK_ERODE:
  case EFFECTSTACK_DILATE:
  case EFFECTSTACK_EDGES:
    return 1;

  default:
    return 0;
  }
}

/* The one selected element, if it has settings to edit, else NULL. */
static effectstack_element_t *effectstack_editable(effectstack_t *stack)
{
  effectstack_element_t *el;

  el = effectstack_selected(stack, NULL);
  if (el == NULL || wuss_gridview_selected_count(stack->list) != 1)
    return NULL;

  return effectstack_has_settings(el->type) ? el : NULL;
}

/* Set the pane to match the stack: Edit shaded unless one element with
 * settings is selected, Delete unless any is, the level, and the level row,
 * Reset and Apply shaded while the stack is empty. */
static void effectstack_pane_update(effectstack_t *stack)
{
  int i;

  if (stack->pane == NULL)
    return;

  wuss_icon_set_disabled(stack->pane, stack->pane_icons[PANE_EDIT],
                         effectstack_editable(stack) == NULL);
  wuss_icon_set_disabled(stack->pane, stack->pane_icons[PANE_DELETE],
                         effectstack_selected(stack, NULL) == NULL);
  (void) wuss_slider_row_set(stack->pane, &stack->level_row, stack->level);
  for (i = PANE_LABEL; i <= PANE_VALUE; i++)
    wuss_icon_set_disabled(stack->pane, stack->pane_icons[i],
                           stack->nelements == 0);
  wuss_icon_set_disabled(stack->pane, stack->pane_icons[PANE_RESET],
                         stack->nelements == 0);
  if (stack->apply == NULL)
    return;

  wuss_icon_set_disabled(stack->pane, stack->pane_icons[PANE_APPLY],
                         stack->nelements == 0);
}

/* Make the pane at its least size and return its width through width. */
static result_t effectstack_pane_create(effectstack_t *stack, int *width)
{
  static const int detents[] = { 0, 100 }; /* no effect, full effect */

  result_t         rc;
  wuss_t          *wuss;
  box_t            boxes[PANE__LIMIT];
  int              w;
  int              h;
  size2d_t         screen;
  wuss_icon_spec_t specs[PANE__LIMIT];
  char             buf[WUSS_SLIDER_ROW_BUF];

  wuss = stack->base->wuss;

  /* the least width: the boxes at no width, less the slider's overlap */
  effectstack_pane_boxes(wuss, 0, stack->apply != NULL, boxes);
  w = EFFECTSTACK_SLIDER_W - (boxes[PANE_SLIDER].x1 - boxes[PANE_SLIDER].x0);
  w = MAX(w, boxes[PANE_DELETE].x1 + wuss_STD_INSET);
  w = MAX(w, -boxes[PANE_RESET].x0 + wuss_STD_INSET);
  h = boxes[stack->apply != NULL ? PANE_APPLY : PANE_RESET].y1 +
      wuss_STD_INSET;
  effectstack_pane_boxes(wuss, w, stack->apply != NULL, boxes);

  wuss_get_screen_size(wuss, &screen);
  rc = wuss_window_create_placed(stack->base->delegate, SIZE2D(w, h), NULL,
                                 wuss_WINDOW_NO_TITLEBAR |
                                 wuss_WINDOW_NO_OUTLINE  |
                                 wuss_WINDOW_NO_REDRAW,
                                 wuss_BACKDROP_COLOUR(wuss_COLOUR_WINDOW),
                                 SIZE2D(screen.w, h),
                                 SIZE2D(0, 0), &stack->pane);
  if (rc != result_OK)
    return rc;

  wuss_icon_spec_label(&specs[PANE_ADD], boxes[PANE_ADD], "Add", 0);
  task_arrow_spec(wuss, boxes[PANE_ADD_MENU], &specs[PANE_ADD_MENU]);
  wuss_icon_spec_action(&specs[PANE_EDIT], boxes[PANE_EDIT], "Edit", 0);
  wuss_icon_spec_action(&specs[PANE_DELETE], boxes[PANE_DELETE], "Delete", 0);
  wuss_icon_spec_label(&specs[PANE_LABEL], boxes[PANE_LABEL], "Level",
                       wuss_ICON_FLAGS_JUSTIFY_RIGHT);
  wuss_icon_spec_slider_row(&specs[PANE_SLIDER], &specs[PANE_VALUE],
                            boxes[PANE_SLIDER], boxes[PANE_VALUE],
                            wuss_SLIDER_HORIZONTAL, EFFECTSTACK_LEVEL_MIN,
                            EFFECTSTACK_LEVEL_MAX, stack->level, "%d%%", 0,
                            buf, WUSS_SLIDER_ROW_BUF);
  specs[PANE_SLIDER].u.slider.detents  = detents;
  specs[PANE_SLIDER].u.slider.ndetents = NELEMS(detents);
  wuss_icon_spec_action(&specs[PANE_RESET], boxes[PANE_RESET], "Reset", 0);
  wuss_icon_spec_action(&specs[PANE_APPLY], boxes[PANE_APPLY], "Apply", 1);

  rc = wuss_icon_create_array(stack->pane, specs,
                              effectstack_pane_nicons(stack),
                              stack->pane_icons);
  if (rc != result_OK)
    return rc;

  wuss_slider_row_bind(&stack->level_row, stack->pane_icons[PANE_SLIDER],
                       stack->pane_icons[PANE_VALUE], "%d%%",
                       EFFECTSTACK_LEVEL_MIN, EFFECTSTACK_LEVEL_MAX, 0);
  effectstack_pane_update(stack);

  *width = w;

  return result_OK;
}

/* ----------------------------------------------------------------------- */

/* Sizes the list window to its rows, up to max_rows. The gridview's minimum
 * width keeps it wide enough for its title and the pane. */
static void effectstack_fit_list(effectstack_t *stack, int max_rows)
{
  wuss_gridview_fit_window(stack->list, 1, max_rows, NULL);
  effectstack_pane_layout(stack);
}

static void effectstack_list_changed(effectstack_t *stack)
{
  if (stack->list != NULL)
  {
    (void) wuss_gridview_set_count(stack->list, stack->nelements);
    /* shrink as well as grow, so a delete leaves no blank rows */
    effectstack_fit_list(stack, EFFECTSTACK_LIST_ROWS);
  }

  /* the pane must reflect the new stack and selection */
  effectstack_pane_update(stack);
}

static void effectstack_free_element(effectstack_element_t *el)
{
  if (el->type == EFFECTSTACK_TONE)
    tonemap_destroy(el->u.tone);
}

/* Appends an element of the given type with its default settings. Selects and
 * runs nothing. */
static result_t effectstack_append(effectstack_t     *stack,
                                   effectstack_type_t type)
{
  effectstack_element_t el;

  memset(&el, 0, sizeof(el));
  el.type = type;

  switch (type)
  {
  case EFFECTSTACK_CLEAR:
    el.u.clear = colour_rgb(0, 0, 0);
    break;

  case EFFECTSTACK_TONE:
    el.u.tone = tonemap_create(NULL);
    if (el.u.tone == NULL)
      return result_OOM;
    break;

  case EFFECTSTACK_BLUR:
    el.u.blur.method = effects_blur_GAUSSIAN;
    el.u.blur.amount = 8;
    break;

  case EFFECTSTACK_HUE:
    el.u.hue.saturation = 100;
    break;

  case EFFECTSTACK_MEDIAN:
  case EFFECTSTACK_ERODE:
  case EFFECTSTACK_DILATE:
    el.u.radius = 2;
    break;

  case EFFECTSTACK_EDGES:
    el.u.strength = 100;
    break;

  default:
    break;
  }

  if (array_grow((void **) &stack->elements, sizeof(stack->elements[0]),
                 stack->nelements, &stack->allocated, 1, 8))
  {
    effectstack_free_element(&el);
    return result_OOM;
  }

  stack->elements[stack->nelements++] = el;

  return result_OK;
}

static void effectstack_free_elements(effectstack_t *stack)
{
  int i;

  for (i = 0; i < stack->nelements; i++)
    effectstack_free_element(&stack->elements[i]);
  stack->nelements = 0;
}

result_t effectstack_copy(effectstack_t *stack, const effectstack_t *from)
{
  effectstack_element_t el;
  int                   i;

  stack->level = from->level;
  for (i = 0; i < from->nelements; i++)
  {
    if (array_grow((void **) &stack->elements, sizeof(stack->elements[0]),
                   stack->nelements, &stack->allocated, 1, 8))
      return result_OOM;

    el = from->elements[i];
    if (el.type == EFFECTSTACK_TONE)
    {
      el.u.tone = tonemap_copy(el.u.tone);
      if (el.u.tone == NULL)
        return result_OOM;
    }
    stack->elements[stack->nelements++] = el;
  }
  return result_OK;
}

/* ----- undo ----- */

void effectstack_forget(effectstack_t *stack)
{
  if (stack->undo == NULL)
    return;

  effectstack_free_elements(stack->undo);
  free(stack->undo->elements);
  free(stack->undo);
  stack->undo = NULL;
}

/* Keep a copy of the stack for effectstack_undo, in place of any before it.
 * Call it before a change. Without the memory for one, there is no undo. */
static void effectstack_remember(effectstack_t *stack)
{
  effectstack_forget(stack);

  stack->undo = calloc(1, sizeof(*stack->undo));
  if (stack->undo == NULL)
    return;

  if (effectstack_copy(stack->undo, stack) != result_OK)
    effectstack_forget(stack);
}

/* The elements were replaced: show them, none selected, and re-run. */
static void effectstack_replaced(effectstack_t *stack)
{
  if (stack->list != NULL)
    wuss_gridview_clear_selection(stack->list);
  effectstack_list_changed(stack);
  effectstack_changed(stack, 1);
}

int effectstack_can_undo(const effectstack_t *stack)
{
  return stack->undo != NULL;
}

void effectstack_undo(effectstack_t *stack)
{
  effectstack_t *undo;

  undo = stack->undo;
  if (undo == NULL)
    return;

  SWAP(stack->elements, undo->elements);
  SWAP(stack->nelements, undo->nelements);
  SWAP(stack->allocated, undo->allocated);
  SWAP(stack->level, undo->level);

  effectstack_replaced(stack);
}

/* ----- changes ----- */

/* Appends an element of the given type, selects it and re-runs. */
static result_t effectstack_add(effectstack_t     *stack,
                                effectstack_type_t type)
{
  result_t rc;

  effectstack_remember(stack);
  rc = effectstack_append(stack, type);
  if (rc != result_OK)
    return rc;

  effectstack_list_changed(stack);
  if (stack->list != NULL)
    wuss_gridview_select(stack->list, stack->nelements - 1);

  /* the new element is selected only now */
  effectstack_pane_update(stack);

  effectstack_changed(stack, 1);

  return result_OK;
}

/* Deletes every selected element. */
static void effectstack_delete_selected(effectstack_t *stack)
{
  int i;

  if (stack->list == NULL || wuss_gridview_selected_count(stack->list) == 0)
    return;

  effectstack_remember(stack);

  /* last first, so a delete moves no element still to be tested */
  for (i = stack->nelements - 1; i >= 0; i--)
  {
    if (!wuss_gridview_is_selected(stack->list, i))
      continue;

    effectstack_free_element(&stack->elements[i]);
    array_delete_element(stack->elements, sizeof(stack->elements[0]),
                         stack->nelements, i);
    stack->nelements--;
  }

  wuss_gridview_clear_selection(stack->list);
  effectstack_list_changed(stack);
  effectstack_changed(stack, 1);
}

void effectstack_reset(effectstack_t *stack)
{
  effectstack_remember(stack);
  effectstack_free_elements(stack);
  stack->level = 100;
  effectstack_replaced(stack);
}

/* Give el random settings, mild enough to leave the image recognisable. */
static void effectstack_randomise_element(effectstack_t         *stack,
                                          effectstack_element_t *el)
{
  rng_t         *rng;
  tonemap_spec_t spec;

  rng = &stack->rng;

  switch (el->type)
  {
  case EFFECTSTACK_TONE:
    tonemap_get_values(el->u.tone, tonemap_CHANNEL_RGB, &spec);
    spec.gamma      = 60 + rng_range(rng, 121);
    spec.brightness = 80 + rng_range(rng, 41);
    spec.contrast   = 80 + rng_range(rng, 81);
    tonemap_set(el->u.tone, tonemap_CHANNEL_RGB, &spec);
    break;

  case EFFECTSTACK_BLUR:
    el->u.blur.method = rng_range(rng, 2) ? effects_blur_BOX
                                          : effects_blur_GAUSSIAN;
    el->u.blur.amount = effects_blur_MIN_AMOUNT + rng_range(rng, 11);
    break;

  case EFFECTSTACK_HUE:
    el->u.hue.hue        = rng_range(rng, 361) - 180;
    el->u.hue.saturation = 50 + rng_range(rng, 151);
    el->u.hue.lightness  = rng_range(rng, 41) - 20;
    break;

  case EFFECTSTACK_MEDIAN:
  case EFFECTSTACK_ERODE:
  case EFFECTSTACK_DILATE:
    el->u.radius = effects_rank_MIN_RADIUS + rng_range(rng, 4);
    break;

  case EFFECTSTACK_EDGES:
    el->u.strength = 50 + rng_range(rng, 151);
    break;

  default:
    break;
  }
}

result_t effectstack_randomise(effectstack_t *stack)
{
  result_t     rc;
  unsigned int used;
  int          n;
  int          type;

  effectstack_remember(stack);
  effectstack_free_elements(stack);
  stack->level = 100;

  rc   = result_OK;
  used = 1u << EFFECTSTACK_CLEAR; /* it would hide the image */
  n    = 2 + rng_range(&stack->rng, 3);
  while (n > 0 && rc == result_OK)
  {
    type = rng_range(&stack->rng, EFFECTSTACK__LIMIT);
    if (used & (1u << type))
      continue;

    used |= 1u << type;
    n--;
    rc = effectstack_append(stack, (effectstack_type_t) type);
    if (rc == result_OK)
      effectstack_randomise_element(stack,
                                    &stack->elements[stack->nelements - 1]);
  }

  effectstack_replaced(stack);

  return rc;
}

/* value moved by up to EFFECTSTACK_MUTATE percent of the range min to max, at
 * least one, and kept within it. */
static int effectstack_nudge(effectstack_t *stack,
                             int            value,
                             int            min,
                             int            max)
{
  int d;

  d      = MAX(1, (max - min) * EFFECTSTACK_MUTATE / 100);
  value += rng_range(&stack->rng, 2 * d + 1) - d;

  return CLAMP(value, min, max);
}

/* Nudge the tone map of the given channels. */
static void effectstack_mutate_tone(effectstack_t     *stack,
                                    tonemap_t         *map,
                                    tonemap_channels_t channels)
{
  tonemap_spec_t spec;

  tonemap_get_values(map, channels, &spec);
  spec.gamma      = effectstack_nudge(stack, spec.gamma, 10, 290);
  spec.brightness = effectstack_nudge(stack, spec.brightness, 0, 200);
  spec.contrast   = effectstack_nudge(stack, spec.contrast, 0, 200);
  tonemap_set(map, channels, &spec);
}

static void effectstack_mutate_element(effectstack_t         *stack,
                                       effectstack_element_t *el)
{
  unsigned int r, g, b;

  switch (el->type)
  {
  case EFFECTSTACK_CLEAR:
    colour_get_rgb(&el->u.clear, &r, &g, &b);
    r = (unsigned int) effectstack_nudge(stack, (int) r, 0, 255);
    g = (unsigned int) effectstack_nudge(stack, (int) g, 0, 255);
    b = (unsigned int) effectstack_nudge(stack, (int) b, 0, 255);
    el->u.clear = colour_rgb(r, g, b);
    break;

  case EFFECTSTACK_TONE:
    if (tonemap_rgb_in_sync(el->u.tone))
    {
      effectstack_mutate_tone(stack, el->u.tone, tonemap_CHANNEL_RGB);
      break;
    }
    effectstack_mutate_tone(stack, el->u.tone, tonemap_CHANNEL_RED);
    effectstack_mutate_tone(stack, el->u.tone, tonemap_CHANNEL_GREEN);
    effectstack_mutate_tone(stack, el->u.tone, tonemap_CHANNEL_BLUE);
    break;

  case EFFECTSTACK_BLUR:
    el->u.blur.amount = effectstack_nudge(stack, el->u.blur.amount,
                                          effects_blur_MIN_AMOUNT,
                                          effects_blur_MAX_AMOUNT);
    break;

  case EFFECTSTACK_HUE:
    el->u.hue.hue        = effectstack_nudge(stack, el->u.hue.hue, -180, 180);
    el->u.hue.saturation = effectstack_nudge(stack, el->u.hue.saturation, 0,
                                             effects_hue_MAX_SATURATION);
    el->u.hue.lightness  = effectstack_nudge(stack, el->u.hue.lightness, -100,
                                             100);
    break;

  case EFFECTSTACK_MEDIAN:
  case EFFECTSTACK_ERODE:
  case EFFECTSTACK_DILATE:
    el->u.radius = effectstack_nudge(stack, el->u.radius,
                                     effects_rank_MIN_RADIUS,
                                     effects_rank_MAX_RADIUS);
    break;

  case EFFECTSTACK_EDGES:
    el->u.strength = effectstack_nudge(stack, el->u.strength, 0,
                                       effects_edges_MAX_STRENGTH);
    break;

  default:
    break;
  }
}

int effectstack_can_mutate(const effectstack_t *stack)
{
  int i;

  for (i = 0; i < stack->nelements; i++)
    if (effectstack_has_settings(stack->elements[i].type))
      return 1;

  return 0;
}

void effectstack_mutate(effectstack_t *stack)
{
  int i;

  if (!effectstack_can_mutate(stack))
    return;

  effectstack_remember(stack);
  for (i = 0; i < stack->nelements; i++)
    effectstack_mutate_element(stack, &stack->elements[i]);
  effectstack_changed(stack, 1);
}

/* Moves element from to position to, shifting those between. */
static void effectstack_move(effectstack_t *stack, int from, int to)
{
  effectstack_element_t el;

  el = stack->elements[from];
  if (from < to)
    memmove(&stack->elements[from], &stack->elements[from + 1],
            (size_t) (to - from) * sizeof(el));
  else
    memmove(&stack->elements[to + 1], &stack->elements[to],
            (size_t) (from - to) * sizeof(el));
  stack->elements[to] = el;
}

/* Gathers the selected elements, in order, before element at, keeping them
 * selected. */
static void effectstack_move_selected(effectstack_t *stack, int at)
{
  int first;
  int end;
  int i;

  effectstack_remember(stack);

  /* work outwards from the gap, so a move shifts no element still to be
   * tested */
  first = at;
  for (i = at - 1; i >= 0; i--)
    if (wuss_gridview_is_selected(stack->list, i))
      effectstack_move(stack, i, --first);
  end = at;
  for (i = at; i < stack->nelements; i++)
    if (wuss_gridview_is_selected(stack->list, i))
      effectstack_move(stack, i, end++);

  effectstack_list_changed(stack);
  wuss_gridview_select_range(stack->list, first, end - first);
  effectstack_pane_update(stack);
  effectstack_changed(stack, 1);
}

/* wuss_gridview_drag_fn_t: opaque is the effectstack_t */
static int effectstack_drag(wuss_gridview_t *gridview,
                            int              index,
                            void            *opaque)
{
  effectstack_t *stack;

  NOT_USED(gridview);

  stack             = opaque;
  stack->drag_index = index;

  return 1;
}

/* The drag ended: a drop on an unselected row of the stack moves the selected
 * elements there. */
static void effectstack_drop(effectstack_t *stack, const wuss_event_t *event)
{
  box_t   content;
  point_t scroll;
  point_t point;
  int     from;
  int     at;

  from             = stack->drag_index;
  stack->drag_index = -1;

  if (from < 0 || stack->list == NULL || event->data.drag_end.cancelled ||
      event->data.drag_end.drop != stack->list_window)
    return;

  wuss_window_get_content_bounds(stack->list_window, &content);
  wuss_window_get_scroll(stack->list_window, &scroll);

  point = event->data.drag_end.point;
  point = POINT(point.x - content.x0 + scroll.x,
                point.y - content.y0 + scroll.y);
  at    = wuss_gridview_insertion(stack->list, from, point);
  if (at < 0)
    return;

  effectstack_move_selected(stack, at);
}

result_t effectstack_open(effectstack_t *stack, wuss_window_t *window)
{
  result_t     rc;
  wuss_place_t place;
  int          pane_w;
  int          glyph_h;
  int          i;

  if (stack->list_window != NULL)
  {
    wuss_window_restack(stack->list_window, wuss_ZORDER_FRONT);
    return result_OK;
  }

  place = task_place_after(window);
  rc = wuss_gridview_window_create(stack->base->delegate, &place,
                                   "Effect stack", 0,
                                   effectstack_item, EFFECTSTACK_LABEL_CHARS,
                                   NULL, stack, wuss_WINDOW_CLOSE,
                                   &stack->list, &stack->list_window);
  if (rc != result_OK)
    return rc;

  rc = effectstack_pane_create(stack, &pane_w);
  if (rc == result_OK)
    rc = wuss_window_attach_pane(stack->pane, stack->list_window,
                                 wuss_EDGE_BOTTOM);
  if (rc != result_OK)
  {
    if (stack->pane != NULL)
      wuss_window_destroy(stack->pane);
    stack->pane = NULL;
    effectstack_close(stack);
    return rc;
  }

  wuss_gridview_set_layout(stack->list, 1, 0, 4);
  /* empty, size the row as one with an element's glyph */
  glyph_h = 0;
  for (i = 0; i < EFFECTSTACK__LIMIT; i++)
    if (stack->glyphs[i] != NULL)
      glyph_h = MAX(glyph_h, stack->glyphs[i]->size.h);
  wuss_gridview_set_empty_glyph_height(stack->list, glyph_h);
  wuss_gridview_set_min_width(stack->list,
                              MAX(wuss_window_get_title_width(
                                    stack->list_window), pane_w));
  wuss_gridview_set_drag(stack->list, effectstack_drag);
  wuss_gridview_set_ordered(stack->list, 1);
  (void) wuss_gridview_set_count(stack->list, stack->nelements);
  effectstack_fit_list(stack, 1); /* opens one item tall; adds grow it */

  /* for its fitted size */
  return wuss_window_place(stack->list_window, &place);
}

void effectstack_close(effectstack_t *stack)
{
  if (stack->list_window == NULL)
    return;

  /* a forced close sends no CLOSE, so free the gadget here, while its
   * window is still there */
  wuss_gridview_destroy(stack->list);
  stack->list = NULL;
  wuss_window_destroy(stack->list_window); /* and the pane */
  stack->list_window = NULL;
  stack->pane        = NULL;
}

/* ----- the pane's buttons ----- */

/* Open the settings of the selected element at the pointer: the colour menu
 * for Clear, else its dialogue, as a menu. */
static result_t effectstack_edit_selected(effectstack_t *stack)
{
  result_t                 rc;
  effectstack_element_t   *el;
  wuss_t                  *wuss;
  point_t                  at;
  const wuss_menu_t       *menu;
  effectstack_edit_which_t which;

  el = effectstack_editable(stack);
  if (el == NULL)
    return result_OK;

  wuss = stack->base->wuss;
  wuss_get_pointer(wuss, &at);

  if (el->type == EFFECTSTACK_CLEAR)
  {
    menu = wuss_colourmenu_prepare_rgb(wuss, "Clear colour", el->u.clear);
    if (menu == NULL)
      return result_OOM;

    return wuss_menu_open(stack->base->delegate, menu, at,
                          &stack->base->menu_handle);
  }

  which = effectstack_edit_for(el->type);
  rc = effectstack_edit_pre_show(stack->edit, which);
  if (rc != result_OK)
    return rc;

  return wuss_menu_open_window(stack->base->delegate,
                               effectstack_edit_window(stack->edit, which),
                               at, &stack->base->menu_handle);
}

/* a wuss_EVENT_ICON on the pane */
static result_t effectstack_pane_icon(effectstack_t      *stack,
                                      const wuss_event_t *event)
{
  int          value;
  wuss_icon_t *icon;

  if (wuss_slider_row_event(stack->pane, &stack->level_row, event, &value))
  {
    stack->level = value;
    effectstack_changed(stack, 0);
    return result_OK;
  }

  icon = event->data.icon.icon;

  /* the buttons that open a menu do so on the press */
  if (event->data.icon.action == wuss_MOUSE_DOWN &&
      (event->data.icon.button & (wuss_BUTTON_SELECT | wuss_BUTTON_ADJUST)))
  {
    if (icon == stack->pane_icons[PANE_ADD_MENU])
      return wuss_menu_open_at_pointer(stack->base->delegate,
                                       &stack->add_menu,
                                       &stack->base->menu_handle);
    if (icon == stack->pane_icons[PANE_EDIT])
      return effectstack_edit_selected(stack);
  }

  if (event->data.icon.action != wuss_MOUSE_UP)
    return result_OK;

  if (icon == stack->pane_icons[PANE_DELETE])
    effectstack_delete_selected(stack);
  else if (icon == stack->pane_icons[PANE_RESET])
    effectstack_reset(stack);
  else if (stack->apply != NULL && icon == stack->pane_icons[PANE_APPLY])
    stack->apply(stack->opaque);

  return result_OK;
}

/* ----------------------------------------------------------------------- */

result_t effectstack_init(effectstack_t            *stack,
                          taskapp_instance_t       *base,
                          effectstack_changed_fn_t *changed,
                          effectstack_apply_fn_t   *apply,
                          void                     *opaque)
{
  int i;

  memset(stack, 0, sizeof(*stack));
  stack->base       = base;
  stack->changed    = changed;
  stack->apply      = apply;
  stack->opaque     = opaque;
  stack->level      = 100;
  stack->drag_index = -1;
  rng_seed(&stack->rng, (uint32_t) rand());

  for (i = 0; i < EFFECTSTACK__LIMIT; i++)
  {
    stack->glyphs[i] = wuss_task_iconpool_find(base->delegate,
                                               g_glyph_names[i]);
    WUSS_MENU_ITEM(stack->add_items, i, g_names[i], wuss_MENU_ITEM_NONE);
  }
  WUSS_MENU_TITLE(stack->add_menu, "Add", stack->add_items,
                  NELEMS(stack->add_items));

  return effectstack_edit_create(stack, &stack->edit);
}

void effectstack_destroy(effectstack_t *stack)
{
  effectstack_forget(stack);
  effectstack_free_elements(stack);
  free(stack->elements);
  stack->elements = NULL;

  wuss_gridview_destroy(stack->list);
  stack->list = NULL;
  effectstack_edit_destroy(stack->edit);
  stack->edit = NULL;
  free(stack->chain.base);
  free(stack->result.base);
  stack->chain.base  = NULL;
  stack->result.base = NULL;
}

/* ----------------------------------------------------------------------- */

/* a pick from the Add menu or, for a Clear element, the colour menu */
static result_t effectstack_menu_select(effectstack_t      *stack,
                                        const wuss_event_t *event,
                                        int                *handled)
{
  effectstack_element_t *el;
  colour_t               colour;

  *handled = 1;

  if (wuss_colourmenu_selected_rgb(stack->base->wuss, event, &colour))
  {
    el = effectstack_selected(stack, NULL);
    if (el != NULL && el->type == EFFECTSTACK_CLEAR)
    {
      el->u.clear = colour;
      effectstack_changed(stack, 1);
    }
    return result_OK;
  }

  if (event->data.menu_select.menu == &stack->add_menu)
    return effectstack_add(stack, (effectstack_type_t)
                           event->data.menu_select.index);

  *handled = 0;
  return result_OK;
}

int effectstack_event(effectstack_t      *stack,
                      wuss_window_t      *window,
                      const wuss_event_t *event,
                      result_t           *rc)
{
  int in_list;
  int which;
  int handled;

  *rc     = result_OK;
  in_list = stack->list != NULL && window == stack->list_window;

  switch (event->kind)
  {
  case wuss_EVENT_REDRAW:
  case wuss_EVENT_OPEN:
  case wuss_EVENT_PALETTE:
  case wuss_EVENT_POINTER_EXIT:
  case wuss_EVENT_RELAYOUT:
    if (!in_list)
      return 0;
    (void) wuss_gridview_handle_event(stack->list, event, rc);
    if (event->kind == wuss_EVENT_OPEN) /* a resize widens the pane */
      effectstack_pane_layout(stack);
    return 1;

  case wuss_EVENT_IDLE: /* window is NULL: forward, but leave it unclaimed */
    if (stack->list != NULL)
      (void) wuss_gridview_handle_event(stack->list, event, rc);
    return 0;

  case wuss_EVENT_MOUSE:
    if (!in_list)
      return 0;
    (void) wuss_gridview_handle_event(stack->list, event, rc);
    effectstack_pane_update(stack); /* for the selection */
    return !(event->data.mouse.action == wuss_MOUSE_DOWN &&
             (event->data.mouse.button & wuss_BUTTON_MENU));

  case wuss_EVENT_DRAG_END:
    if (stack->drag_index < 0)
      return 0;
    effectstack_drop(stack, event);
    return 1;

  case wuss_EVENT_ICON:
    if (window != NULL && window == stack->pane)
    {
      *rc = effectstack_pane_icon(stack, event);
      return 1;
    }
    which = effectstack_edit_find(stack->edit, window);
    if (which < 0)
      return 0;
    *rc = effectstack_edit_icon(stack->edit, (effectstack_edit_which_t) which,
                                event);
    return 1;

  case wuss_EVENT_MENU_SELECT:
    *rc = effectstack_menu_select(stack, event, &handled);
    return handled;

  case wuss_EVENT_MENU_CLOSED:
    if (stack->list != NULL)
    {
      (void) wuss_gridview_handle_event(stack->list, event, rc);
      effectstack_pane_update(stack);
    }
    return 0;

  case wuss_EVENT_CLOSE:
    effectstack_edit_closed(stack->edit, window);
    if (window != stack->list_window)
      return 0;
    wuss_gridview_destroy(stack->list);
    stack->list        = NULL;
    stack->list_window = NULL;
    stack->pane        = NULL; /* closed with it */
    return 1;

  case wuss_EVENT_KEY:
    if (!in_list && (window == NULL || window != stack->pane))
      return 0;
    switch (event->data.key.code)
    {
    case wuss_KEY_DELETE:
      effectstack_delete_selected(stack);
      return 1;

    case wuss_KEY_ESCAPE:
      if (stack->nelements > 0)
        effectstack_reset(stack);
      return 1;

    case wuss_KEY_RETURN:
      if (stack->apply == NULL || stack->nelements == 0)
        return 0;
      stack->apply(stack->opaque);
      return 1;

    default:
      return 0;
    }

  default:
    return 0;
  }
}

#endif /* WUSS_APP */
