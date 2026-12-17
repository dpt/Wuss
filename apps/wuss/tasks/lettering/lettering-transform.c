/* wuss/tasks/lettering/lettering-transform.c -- Lettering's Transform box */

#ifdef WUSS_APP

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
#include "lettering-transform.h"

/* ----------------------------------------------------------------------- */

#define LX_CELLS   8 /* the matrix, less its centre */
#define LX_G_MODE  1 /* the radios' exclusive group */

/* icons, in creation order: the matrix, the modes, the presets, the flips
 * and italic, then the buttons */
enum
{
  LX_ICON_CELL,
  LX_ICON_THICKEN = LX_ICON_CELL + LX_CELLS,
  LX_ICON_OUTLINE,
  LX_ICON_PRESET,
  LX_ICON_FLIP_H  = LX_ICON_PRESET + 4,
  LX_ICON_FLIP_V,
  LX_ICON_ITALIC,
  LX_ICON_CANCEL,
  LX_ICON_OK,
  LX_ICON__COUNT
};

/* layout items, in creation order. See docs/windowing/wuss-layout.md */
enum
{
  LX_ST_ROOT,
  LX_ST_ROW0,
  LX_ST_CELL0,
  LX_ST_CELL1,
  LX_ST_CELL2,
  LX_ST_PAD0,
  LX_ST_THICKEN,
  LX_ST_ROW1,
  LX_ST_CELL3,
  LX_ST_CENTRE,
  LX_ST_CELL4,
  LX_ST_PAD1,
  LX_ST_OUTLINE,
  LX_ST_ROW2,
  LX_ST_CELL5,
  LX_ST_CELL6,
  LX_ST_CELL7,
  LX_ST_PAD2,
  LX_ST_ITALIC,
  LX_ST_PRESETS,
  LX_ST_BOLD,
  LX_ST_SHADOW,
  LX_ST_CROSS,
  LX_ST_SQUARE,
  LX_ST_FLIPS,
  LX_ST_FLIP_H,
  LX_ST_FLIP_V,
  LX_ST_BUTTONS,
  LX_ST_SPACER,
  LX_ST_CANCEL,
  LX_ST_OK,
  LX_ST__LIMIT
};

#define LX_ROW \
  STACK_HBOX(LX_ST_ROOT, 0, wuss_STD_GAP, stack_ALIGN_START)
#define LX_LEAF(row) \
  STACK_LEAF(row, 0, 0, stack_ALIGN_CENTRE)

/* sizes are zero here: letteringtransform_layout sets them from the font */
static const stack_item_t g_letteringtransform_stack[LX_ST__LIMIT] =
{
  [LX_ST_ROOT]    = { .kind = stack_KIND_VBOX, .parent = -1,
                      .gap = wuss_STD_GAP, .pad = wuss_STD_INSETS },

  [LX_ST_ROW0]    = LX_ROW,
  [LX_ST_CELL0]   = LX_LEAF(LX_ST_ROW0),
  [LX_ST_CELL1]   = LX_LEAF(LX_ST_ROW0),
  [LX_ST_CELL2]   = LX_LEAF(LX_ST_ROW0),
  [LX_ST_PAD0]    = LX_LEAF(LX_ST_ROW0),
  [LX_ST_THICKEN] = LX_LEAF(LX_ST_ROW0),
  [LX_ST_ROW1]    = LX_ROW,
  [LX_ST_CELL3]   = LX_LEAF(LX_ST_ROW1),
  [LX_ST_CENTRE]  = LX_LEAF(LX_ST_ROW1),
  [LX_ST_CELL4]   = LX_LEAF(LX_ST_ROW1),
  [LX_ST_PAD1]    = LX_LEAF(LX_ST_ROW1),
  [LX_ST_OUTLINE] = LX_LEAF(LX_ST_ROW1),
  [LX_ST_ROW2]    = LX_ROW,
  [LX_ST_CELL5]   = LX_LEAF(LX_ST_ROW2),
  [LX_ST_CELL6]   = LX_LEAF(LX_ST_ROW2),
  [LX_ST_CELL7]   = LX_LEAF(LX_ST_ROW2),
  [LX_ST_PAD2]    = LX_LEAF(LX_ST_ROW2),
  [LX_ST_ITALIC]  = LX_LEAF(LX_ST_ROW2),

  [LX_ST_PRESETS] = LX_ROW,
  [LX_ST_BOLD]    = LX_LEAF(LX_ST_PRESETS),
  [LX_ST_SHADOW]  = LX_LEAF(LX_ST_PRESETS),
  [LX_ST_CROSS]   = LX_LEAF(LX_ST_PRESETS),
  [LX_ST_SQUARE]  = LX_LEAF(LX_ST_PRESETS),

  [LX_ST_FLIPS]   = LX_ROW,
  [LX_ST_FLIP_H]  = LX_LEAF(LX_ST_FLIPS),
  [LX_ST_FLIP_V]  = LX_LEAF(LX_ST_FLIPS),

  [LX_ST_BUTTONS] = STACK_HBOX(LX_ST_ROOT, 0, wuss_STD_GAP, stack_ALIGN_END),
  [LX_ST_SPACER]  = STACK_SPACER(LX_ST_BUTTONS, 1), /* push the buttons right */
  [LX_ST_CANCEL]  = LX_LEAF(LX_ST_BUTTONS),
  [LX_ST_OK]      = LX_LEAF(LX_ST_BUTTONS),
};

/* each matrix icon's stack item and cell */
static const struct
{
  int      item;
  unsigned bit;
}
g_letteringtransform_cells[LX_CELLS] =
{
  { LX_ST_CELL0, LETTERINGTRANSFORM_CELL(0, 0) },
  { LX_ST_CELL1, LETTERINGTRANSFORM_CELL(1, 0) },
  { LX_ST_CELL2, LETTERINGTRANSFORM_CELL(2, 0) },
  { LX_ST_CELL3, LETTERINGTRANSFORM_CELL(0, 1) },
  { LX_ST_CELL4, LETTERINGTRANSFORM_CELL(2, 1) },
  { LX_ST_CELL5, LETTERINGTRANSFORM_CELL(0, 2) },
  { LX_ST_CELL6, LETTERINGTRANSFORM_CELL(1, 2) },
  { LX_ST_CELL7, LETTERINGTRANSFORM_CELL(2, 2) }
};

/* each preset button's stack item, label and matrix */
static const struct
{
  int         item;
  const char *label;
  unsigned    matrix;
}
g_letteringtransform_presets[4] =
{
  { LX_ST_BOLD,   "Bold",   LETTERINGTRANSFORM_CELL(2, 1) },
  { LX_ST_SHADOW, "Shadow", LETTERINGTRANSFORM_CELL(2, 2) },
  { LX_ST_CROSS,  "Cross",  LETTERINGTRANSFORM_CELL(1, 0) |
                            LETTERINGTRANSFORM_CELL(0, 1) |
                            LETTERINGTRANSFORM_CELL(2, 1) |
                            LETTERINGTRANSFORM_CELL(1, 2) },
  { LX_ST_SQUARE, "Square", 0x1EFu } /* every cell but the centre */
};

struct letteringtransform
{
  wuss_t                         *wuss;
  wuss_task_t                    *task;
  wuss_dialogue_t                *dialogue;
  letteringtransform_accept_fn_t *accept;
  void                           *opaque;
  wuss_menu_handle_t              leaf_handle; /* level showing it as a menu
                                                * leaf; live only while so
                                                * shown */
  wuss_icon_t                    *icons[LX_ICON__COUNT];
};

/* ----------------------------------------------------------------------- */

/* tick the matrix's cells that are in matrix, and clear the rest */
static void letteringtransform_set_matrix(letteringtransform_t *lx,
                                          unsigned              matrix)
{
  wuss_window_t *window;
  int            i;

  window = wuss_dialogue_window(lx->dialogue);
  for (i = 0; i < LX_CELLS; i++)
    wuss_icon_set_selected(window, lx->icons[LX_ICON_CELL + i],
                           (matrix & g_letteringtransform_cells[i].bit) != 0);
}

static void letteringtransform_dismiss(letteringtransform_t *lx)
{
  wuss_menu_dismiss(lx->leaf_handle);
  lx->leaf_handle = NULL;
}

static result_t letteringtransform_preset(wuss_button_t button,
                                          void         *opaque,
                                          int           preset)
{
  NOT_USED(button);

  letteringtransform_set_matrix(opaque,
                                g_letteringtransform_presets[preset].matrix);

  return result_OK;
}

static result_t letteringtransform_bold(wuss_button_t button, void *opaque)
{
  return letteringtransform_preset(button, opaque, 0);
}

static result_t letteringtransform_shadow(wuss_button_t button, void *opaque)
{
  return letteringtransform_preset(button, opaque, 1);
}

static result_t letteringtransform_cross(wuss_button_t button, void *opaque)
{
  return letteringtransform_preset(button, opaque, 2);
}

static result_t letteringtransform_square(wuss_button_t button, void *opaque)
{
  return letteringtransform_preset(button, opaque, 3);
}

static result_t letteringtransform_cancel(wuss_button_t button, void *opaque)
{
  /* ADJUST leaves the box open, as on RISC OS */
  if (!(button & wuss_BUTTON_ADJUST))
    letteringtransform_dismiss(opaque);

  return result_OK;
}

static result_t letteringtransform_ok(wuss_button_t button, void *opaque)
{
  letteringtransform_t       *lx;
  letteringtransform_params_t params;
  int                         i;

  lx = opaque;

  params.matrix = 0;
  for (i = 0; i < LX_CELLS; i++)
    if (wuss_icon_get_selected(lx->icons[LX_ICON_CELL + i]))
      params.matrix |= g_letteringtransform_cells[i].bit;
  params.outline = wuss_icon_get_selected(lx->icons[LX_ICON_OUTLINE]);
  params.flip_h  = wuss_icon_get_selected(lx->icons[LX_ICON_FLIP_H]);
  params.flip_v  = wuss_icon_get_selected(lx->icons[LX_ICON_FLIP_V]);
  params.italic  = wuss_icon_get_selected(lx->icons[LX_ICON_ITALIC]);

  if (!(button & wuss_BUTTON_ADJUST))
    letteringtransform_dismiss(lx);

  return lx->accept(&params, lx->opaque);
}

/* ----------------------------------------------------------------------- */

/* the width of a radio or option: its glyph, then its label */
static int letteringtransform_radio_width(const wuss_t *wuss,
                                          const char   *label)
{
  return wuss_STD_GLYPH_SIZE + wuss_STD_GAP + task_text_width(wuss, label);
}

/* solve the layout: the window size, and a box for every item */
static result_t letteringtransform_layout(const wuss_t *wuss,
                                          size2d_t     *size,
                                          box_t         boxes[LX_ST__LIMIT])
{
  result_t     rc;
  stack_item_t items[LX_ST__LIMIT];
  int          primary_h;
  int          secondary_h;
  int          i;
  box_t        root;

  memcpy(items, g_letteringtransform_stack, sizeof(items));

  primary_h   = wuss_std_height(wuss, wuss_STD_PRIMARY_BUTTON);
  secondary_h = wuss_std_height(wuss, wuss_STD_SECONDARY_BUTTON);

  /* the matrix rows hold square glyph-sized cells, and a pad of one more
   * before the radios and Italic */
  for (i = LX_ST_ROW0; i < LX_ST_PRESETS; i++)
  {
    if (items[i].kind == stack_KIND_HBOX)
    {
      items[i].axis_size = wuss_STD_GLYPH_SIZE;
    }
    else
    {
      items[i].axis_size  = wuss_STD_GLYPH_SIZE;
      items[i].cross_size = wuss_STD_GLYPH_SIZE;
    }
  }
  items[LX_ST_THICKEN].axis_size =
    letteringtransform_radio_width(wuss, "Thicken");
  items[LX_ST_OUTLINE].axis_size =
    letteringtransform_radio_width(wuss, "Outline");
  items[LX_ST_ITALIC].axis_size  =
    letteringtransform_radio_width(wuss, "Italic");

  items[LX_ST_PRESETS].axis_size = secondary_h;
  for (i = 0; i < 4; i++)
  {
    items[g_letteringtransform_presets[i].item].axis_size =
      task_button_width(wuss, g_letteringtransform_presets[i].label,
                        wuss_STD_SECONDARY_BUTTON_BORDER);
    items[g_letteringtransform_presets[i].item].cross_size = secondary_h;
  }

  items[LX_ST_FLIPS].axis_size   = wuss_STD_GLYPH_SIZE;
  items[LX_ST_FLIP_H].axis_size  =
    letteringtransform_radio_width(wuss, "Flip horizontally");
  items[LX_ST_FLIP_H].cross_size = wuss_STD_GLYPH_SIZE;
  items[LX_ST_FLIP_V].axis_size  =
    letteringtransform_radio_width(wuss, "Flip vertically");
  items[LX_ST_FLIP_V].cross_size = wuss_STD_GLYPH_SIZE;

  items[LX_ST_BUTTONS].axis_size = primary_h;
  items[LX_ST_CANCEL].axis_size  =
    task_button_width(wuss, "Cancel", wuss_STD_SECONDARY_BUTTON_BORDER);
  items[LX_ST_CANCEL].cross_size = secondary_h;
  items[LX_ST_OK].axis_size      =
    task_button_width(wuss, "Transform", wuss_STD_PRIMARY_BUTTON_BORDER);
  items[LX_ST_OK].cross_size     = primary_h;

  rc = stack_smallest(items, NELEMS(items), size);
  if (rc != result_OK)
    return rc;

  root = (box_t) BOX_POS_SIZE(0, 0, size->w, size->h);

  return stack_solve(items, NELEMS(items), &root, boxes);
}

/* the stack item of each icon */
static int letteringtransform_item(int icon)
{
  if (icon < LX_ICON_THICKEN)
    return g_letteringtransform_cells[icon - LX_ICON_CELL].item;
  if (icon == LX_ICON_THICKEN)
    return LX_ST_THICKEN;
  if (icon == LX_ICON_OUTLINE)
    return LX_ST_OUTLINE;
  if (icon < LX_ICON_FLIP_H)
    return g_letteringtransform_presets[icon - LX_ICON_PRESET].item;
  if (icon == LX_ICON_FLIP_H)
    return LX_ST_FLIP_H;
  if (icon == LX_ICON_FLIP_V)
    return LX_ST_FLIP_V;
  if (icon == LX_ICON_ITALIC)
    return LX_ST_ITALIC;
  if (icon == LX_ICON_CANCEL)
    return LX_ST_CANCEL;
  return LX_ST_OK;
}

static result_t letteringtransform_relayout(letteringtransform_t *lx)
{
  result_t       rc;
  size2d_t       size;
  box_t          boxes[LX_ST__LIMIT];
  wuss_window_t *window;
  int            i;

  rc = letteringtransform_layout(lx->wuss, &size, boxes);
  if (rc != result_OK)
    return rc;

  window = wuss_dialogue_window(lx->dialogue);

  rc = task_fit_window(window, size);
  if (rc != result_OK)
    return rc;

  for (i = 0; i < LX_ICON__COUNT; i++)
    wuss_icon_set_bbox(window, lx->icons[i],
                       &boxes[letteringtransform_item(i)]);

  return result_OK;
}

/* the box's own task: not autoclose, so it survives its window being
 * dismissed and shown again. Its QUIT frees everything */
static result_t letteringtransform_handle(wuss_window_t      *window,
                                          const wuss_event_t *event,
                                          void               *task_data)
{
  result_t              rc;
  letteringtransform_t *lx;

  lx = task_data;

  switch (event->kind)
  {
  case wuss_EVENT_ICON:
    rc = result_OK;
    (void) wuss_dialogue_handle_icon(lx->dialogue, event, &rc);
    return rc;

  case wuss_EVENT_KEY:
    rc = result_WUSS_KEY_UNCLAIMED;
    (void) wuss_dialogue_handle_key(lx->dialogue, event, &rc);
    return rc;

  case wuss_EVENT_CLOSE:
    wuss_dialogue_handle_close(lx->dialogue, window);
    return result_OK;

  case wuss_EVENT_PRE_SHOW:
    if (event->data.pre_show.handle == NULL)
      return result_OK;
    lx->leaf_handle = event->data.pre_show.handle;
    return wuss_menu_open_window_now(event->data.pre_show.handle,
                                     event->data.pre_show.index);

  case wuss_EVENT_RELAYOUT:
    return letteringtransform_relayout(lx);

  case wuss_EVENT_QUIT:
    wuss_dialogue_destroy(lx->dialogue);
    free(lx);
    return result_OK;

  default:
    return result_OK;
  }
}

result_t letteringtransform_create(wuss_t                         *wuss,
                                   letteringtransform_accept_fn_t *accept,
                                   void                           *opaque,
                                   letteringtransform_t          **out)
{
  result_t              rc;
  letteringtransform_t *lx;
  wuss_task_desc_t      desc;
  size2d_t              size;
  box_t                 boxes[LX_ST__LIMIT];
  wuss_icon_spec_t      specs[LX_ICON__COUNT];
  int                   i;
  wuss_window_t        *window;
  static wuss_dialogue_action_fn_t *const presets[4] =
  {
    letteringtransform_bold,
    letteringtransform_shadow,
    letteringtransform_cross,
    letteringtransform_square
  };
  wuss_dialogue_action_t                  actions[6];

  lx = calloc(1, sizeof(*lx));
  if (lx == NULL)
    return result_OOM;

  lx->wuss   = wuss;
  lx->accept = accept;
  lx->opaque = opaque;

  desc.handle    = letteringtransform_handle;
  desc.task_data = lx;
  desc.name      = "Lettering-Transform";
  rc = wuss_task_create(wuss, &desc, &lx->task);
  if (rc != result_OK)
  {
    free(lx); /* nothing registered yet */
    return rc;
  }

  rc = letteringtransform_layout(wuss, &size, boxes);
  if (rc != result_OK)
    goto failure;

  rc = wuss_dialogue_create(lx->task, size, "Transform", NULL, lx,
                            &lx->dialogue);
  if (rc != result_OK)
    goto failure;

  for (i = 0; i < LX_CELLS; i++)
    wuss_icon_spec_option(&specs[LX_ICON_CELL + i],
                          boxes[g_letteringtransform_cells[i].item], "");
  wuss_icon_spec_radio(&specs[LX_ICON_THICKEN], boxes[LX_ST_THICKEN],
                       "Thicken", LX_G_MODE);
  wuss_icon_spec_radio(&specs[LX_ICON_OUTLINE], boxes[LX_ST_OUTLINE],
                       "Outline", LX_G_MODE);
  for (i = 0; i < 4; i++)
    wuss_icon_spec_action(&specs[LX_ICON_PRESET + i],
                          boxes[g_letteringtransform_presets[i].item],
                          g_letteringtransform_presets[i].label, 0);
  wuss_icon_spec_option(&specs[LX_ICON_FLIP_H], boxes[LX_ST_FLIP_H],
                        "Flip horizontally");
  wuss_icon_spec_option(&specs[LX_ICON_FLIP_V], boxes[LX_ST_FLIP_V],
                        "Flip vertically");
  wuss_icon_spec_option(&specs[LX_ICON_ITALIC], boxes[LX_ST_ITALIC],
                        "Italic");
  wuss_icon_spec_action(&specs[LX_ICON_CANCEL], boxes[LX_ST_CANCEL],
                        "Cancel", 0);
  wuss_icon_spec_action(&specs[LX_ICON_OK], boxes[LX_ST_OK], "Transform", 1);

  window = wuss_dialogue_window(lx->dialogue);
  rc = wuss_icon_create_array(window, specs, LX_ICON__COUNT, lx->icons);
  if (rc != result_OK)
    goto failure;

  letteringtransform_set_matrix(lx, g_letteringtransform_presets[0].matrix);
  wuss_icon_set_selected(window, lx->icons[LX_ICON_THICKEN], 1);

  for (i = 0; i < 4; i++)
  {
    actions[i].icon = lx->icons[LX_ICON_PRESET + i];
    actions[i].fn   = presets[i];
  }
  actions[4].icon = lx->icons[LX_ICON_CANCEL];
  actions[4].fn   = letteringtransform_cancel;
  actions[5].icon = lx->icons[LX_ICON_OK];
  actions[5].fn   = letteringtransform_ok;
  wuss_dialogue_set_cancel(lx->dialogue, lx->icons[LX_ICON_CANCEL]);

  rc = wuss_dialogue_set_actions(lx->dialogue, actions, 6);
  if (rc != result_OK)
    goto failure;

  *out = lx;

  return result_OK;

failure:
  wuss_task_destroy(lx->task); /* its QUIT frees lx */
  return rc;
}

void letteringtransform_destroy(letteringtransform_t *doomed)
{
  if (doomed == NULL)
    return;

  wuss_task_destroy(doomed->task); /* its QUIT frees doomed */
}

wuss_window_t *letteringtransform_window(const letteringtransform_t *lx)
{
  return wuss_dialogue_window(lx->dialogue);
}

#endif /* WUSS_APP */
