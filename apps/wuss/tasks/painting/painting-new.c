/* wuss/tasks/painting/painting-new.c -- Painting's New dialogue */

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
#include "wuss/gadget/swatches.h"
#include "wuss/icon.h"
#include "wuss/icon-spec.h"
#include "wuss/iconbar.h"
#include "wuss/menu.h"
#include "wuss/task.h"
#include "wuss/window.h"

#include "../common/common.h"
#include "painting-new.h"

/* ----------------------------------------------------------------------- */

#define PN_DIGITS   4    /* PAINTINGNEW_SIZE_MAX is four digits */
#define PN_G_LABEL  1    /* size group, see stack_item_t::group */

#define PN_DEFAULT_W 640
#define PN_DEFAULT_H 480

/* the background swatches: black, white, then transparent; or, once
 * paintingnew_offer_palette is called, the desktop palette, transparent, then
 * the current background if it is neither */
#define PN_BG_DEFAULT  3
#define PN_BG_MAX      (wuss_SYSTEM_PALETTE_LENGTH + 2)
#define PN_SWATCH      14  /* swatch size */
#define PN_SWATCH_GAP  2

/* the depth choices: bits per pixel, and their labels. The last has no
 * limit */
#define PN_DEPTHS   5
#define PN_G_DEPTH  2    /* radio group */
static const int   g_paintingnew_bits[PN_DEPTHS]   = { 1, 2, 4, 8, 32 };
static const char *const g_paintingnew_names[PN_DEPTHS] =
{
  "2", "4", "16", "256", "Millions"
};

/* icons, in creation order */
enum
{
  PN_ICON_DIM_LABEL,
  PN_ICON_WIDTH,
  PN_ICON_X_LABEL,
  PN_ICON_HEIGHT,
  PN_ICON_BG_LABEL,
  PN_ICON_DEPTH_LABEL,
  PN_ICON_DEPTH,     /* PN_DEPTHS radios follow */
  PN_ICON_CANCEL = PN_ICON_DEPTH + PN_DEPTHS,
  PN_ICON_CREATE,
  PN_ICON__COUNT
};

/* layout items, in creation order. See docs/windowing/wuss-layout.md */
enum
{
  PN_ST_ROOT,
  PN_ST_DIM_ROW,
  PN_ST_DIM_LABEL,
  PN_ST_WIDTH,
  PN_ST_X_LABEL,
  PN_ST_HEIGHT,
  PN_ST_DEPTH_ROW,
  PN_ST_DEPTH_LABEL,
  PN_ST_DEPTH,       /* PN_DEPTHS radios follow */
  PN_ST_BG_ROW = PN_ST_DEPTH + PN_DEPTHS,
  PN_ST_BG_LABEL,
  PN_ST_BG,          /* the swatches */
  PN_ST_BUTTONS,
  PN_ST_SPACER,
  PN_ST_CANCEL,
  PN_ST_CREATE,
  PN_ST__LIMIT
};

/* sizes are zero here: paintingnew_layout sets them from the font */
static const stack_item_t g_paintingnew_stack[PN_ST__LIMIT] =
{
  [PN_ST_ROOT] = { .kind = stack_KIND_VBOX, .parent = -1,
                   .gap = wuss_STD_GAP, .pad = wuss_STD_INSETS },

  [PN_ST_DIM_ROW]      = STACK_HBOX(PN_ST_ROOT, 0, wuss_STD_GAP, stack_ALIGN_START),
  [PN_ST_DIM_LABEL]    = STACK_LEAF_GROUP(PN_ST_DIM_ROW, 0, 0, stack_ALIGN_CENTRE, PN_G_LABEL),
  [PN_ST_WIDTH]        = STACK_LEAF(PN_ST_DIM_ROW, 0, 0, stack_ALIGN_CENTRE),
  [PN_ST_X_LABEL]      = STACK_LEAF(PN_ST_DIM_ROW, 0, 0, stack_ALIGN_CENTRE),
  [PN_ST_HEIGHT]       = STACK_LEAF(PN_ST_DIM_ROW, 0, 0, stack_ALIGN_CENTRE),

  [PN_ST_DEPTH_ROW]    = STACK_HBOX(PN_ST_ROOT, 0, wuss_STD_GAP, stack_ALIGN_START),
  [PN_ST_DEPTH_LABEL]  = STACK_LEAF_GROUP(PN_ST_DEPTH_ROW, 0, 0, stack_ALIGN_CENTRE, PN_G_LABEL),
  [PN_ST_DEPTH + 0]    = STACK_LEAF(PN_ST_DEPTH_ROW, 0, 0, stack_ALIGN_CENTRE),
  [PN_ST_DEPTH + 1]    = STACK_LEAF(PN_ST_DEPTH_ROW, 0, 0, stack_ALIGN_CENTRE),
  [PN_ST_DEPTH + 2]    = STACK_LEAF(PN_ST_DEPTH_ROW, 0, 0, stack_ALIGN_CENTRE),
  [PN_ST_DEPTH + 3]    = STACK_LEAF(PN_ST_DEPTH_ROW, 0, 0, stack_ALIGN_CENTRE),
  [PN_ST_DEPTH + 4]    = STACK_LEAF(PN_ST_DEPTH_ROW, 0, 0, stack_ALIGN_CENTRE),

  [PN_ST_BG_ROW]       = STACK_HBOX(PN_ST_ROOT, 0, wuss_STD_GAP, stack_ALIGN_START),
  [PN_ST_BG_LABEL]     = STACK_LEAF_GROUP(PN_ST_BG_ROW, 0, 0, stack_ALIGN_CENTRE, PN_G_LABEL),
  [PN_ST_BG]           = STACK_LEAF(PN_ST_BG_ROW, 0, 0, stack_ALIGN_CENTRE),

  [PN_ST_BUTTONS]      = STACK_HBOX(PN_ST_ROOT, 0, wuss_STD_GAP, stack_ALIGN_END),
  [PN_ST_SPACER]       = STACK_SPACER(PN_ST_BUTTONS, 1), /* push the buttons right */
  [PN_ST_CANCEL]       = STACK_LEAF(PN_ST_BUTTONS, 0, 0, stack_ALIGN_CENTRE),
  [PN_ST_CREATE]       = STACK_LEAF(PN_ST_BUTTONS, 0, 0, stack_ALIGN_CENTRE),
};

/* the stack item laying out each icon */
static const int g_paintingnew_item[PN_ICON__COUNT] =
{
  [PN_ICON_DIM_LABEL]      = PN_ST_DIM_LABEL,
  [PN_ICON_WIDTH]          = PN_ST_WIDTH,
  [PN_ICON_X_LABEL]        = PN_ST_X_LABEL,
  [PN_ICON_HEIGHT]         = PN_ST_HEIGHT,
  [PN_ICON_BG_LABEL]       = PN_ST_BG_LABEL,
  [PN_ICON_DEPTH_LABEL]    = PN_ST_DEPTH_LABEL,
  [PN_ICON_DEPTH + 0]      = PN_ST_DEPTH + 0,
  [PN_ICON_DEPTH + 1]      = PN_ST_DEPTH + 1,
  [PN_ICON_DEPTH + 2]      = PN_ST_DEPTH + 2,
  [PN_ICON_DEPTH + 3]      = PN_ST_DEPTH + 3,
  [PN_ICON_DEPTH + 4]      = PN_ST_DEPTH + 4,
  [PN_ICON_CANCEL]         = PN_ST_CANCEL,
  [PN_ICON_CREATE]         = PN_ST_CREATE
};

struct paintingnew
{
  paintingnew_t           **slot;     /* cleared on QUIT */
  wuss_t                *wuss;
  wuss_task_t           *task;
  wuss_window_t         *window;   /* the dialogue's; ours, so it can redraw */
  wuss_dialogue_t       *dialogue;
  paintingnew_accept_fn_t  *accept;
  void                  *opaque;
  const char            *action;      /* the accepting button's text */
  int                    with_depth;  /* offers a colour depth */
  wuss_menu_handle_t     menu_handle; /* live only while shown on its own */
  wuss_menu_handle_t     leaf_handle; /* level showing it as a menu leaf;
                                       * live only while so shown */
  wuss_icon_t           *icons[PN_ICON__COUNT];
  colour_t               bg[PN_BG_MAX]; /* the swatches' colours */
  wuss_swatches_t        swatches;      /* selected is the background */
};

/* ----------------------------------------------------------------------- */

/* the colours for a background: the canvas, and a pen that shows on it */
static void paintingnew_colours(colour_t bg, paintingnew_params_t *params)
{
  unsigned int r, g, b;

  colour_get_rgb(&bg, &r, &g, &b);

  params->bg = bg;
  if (colour_get_alpha(&bg) != 0 && r + g + b < 3 * 0x80)
    params->fg = colour_rgb(0xFF, 0xFF, 0xFF);
  else
    params->fg = colour_rgb(0x00, 0x00, 0x00);
}

/* the number in a size field, clamped to the allowed range, with the field
 * rewritten to match. Anything that is not a number reads as the minimum */
static int paintingnew_read_size(const paintingnew_t *pn, int which)
{
  wuss_icon_t *icon;
  int          size;
  char         text[PN_DIGITS + 2];

  icon = pn->icons[which];
  size = (int) strtol(wuss_icon_get_text(icon), NULL, 10);
  size = CLAMP(size, PAINTINGNEW_SIZE_MIN, PAINTINGNEW_SIZE_MAX);

  snprintf(text, sizeof(text), "%d", size);
  (void) wuss_icon_set_text(wuss_dialogue_window(pn->dialogue), icon, text);

  return size;
}

/* close whichever chain shows the dialogue: its own, or the one it is a leaf
 * of */
static void paintingnew_dismiss(paintingnew_t *pn)
{
  wuss_menu_dismiss_window(&pn->menu_handle, &pn->leaf_handle);
}

static result_t paintingnew_action_cancel(wuss_button_t button, void *opaque)
{
  paintingnew_t *pn;

  pn = opaque;

  /* ADJUST leaves the dialogue open, as on RISC OS */
  if (!(button & wuss_BUTTON_ADJUST))
    paintingnew_dismiss(pn);

  return result_OK;
}

static result_t paintingnew_action_create(wuss_button_t button, void *opaque)
{
  paintingnew_t       *pn;
  paintingnew_params_t params;
  int                  i;

  pn = opaque;

  params.size.w = paintingnew_read_size(pn, PN_ICON_WIDTH);
  params.size.h = paintingnew_read_size(pn, PN_ICON_HEIGHT);
  paintingnew_colours(pn->bg[pn->swatches.selected], &params);

  params.depth = 32;
  for (i = 0; i < PN_DEPTHS; i++)
    if (wuss_icon_get_selected(pn->icons[PN_ICON_DEPTH + i]))
      params.depth = g_paintingnew_bits[i];

  if (!(button & wuss_BUTTON_ADJUST))
    paintingnew_dismiss(pn);

  return pn->accept(&params, pn->opaque);
}

/* ----------------------------------------------------------------------- */

/* solve the layout: the window size, and a box for every item */
static result_t paintingnew_layout(const wuss_t *wuss,
                                   const char   *action,
                                   int           with_depth,
                                   int           nswatches,
                                   size2d_t     *size,
                                   box_t         boxes[PN_ST__LIMIT])
{
  result_t     rc;
  stack_item_t items[PN_ST__LIMIT];
  int          row_h;
  int          field_w;
  int          i;
  box_t        root;

  memcpy(items, g_paintingnew_stack, sizeof(items));

  /* rows fit a field */
  row_h = wuss_std_height(wuss, wuss_STD_FIELD);
  for (i = PN_ST_DIM_ROW; i < PN_ST_BUTTONS; i++)
  {
    if (items[i].kind == stack_KIND_HBOX)
      items[i].axis_size = row_h;
    else
      items[i].cross_size = row_h;
  }
  /* the depth row: radios, so taller; collapsed if not offered */
  items[PN_ST_DEPTH_LABEL].axis_size =
    task_text_width(wuss, "Colours");
  for (i = 0; i < PN_DEPTHS; i++)
    items[PN_ST_DEPTH + i].axis_size =
      wuss_STD_GLYPH_SIZE + task_text_width(wuss, g_paintingnew_names[i]);
  items[PN_ST_DEPTH_ROW].axis_size = MAX(row_h, wuss_STD_GLYPH_SIZE);
  for (i = PN_ST_DEPTH_LABEL; i < PN_ST_BG_ROW; i++)
    items[i].cross_size = items[PN_ST_DEPTH_ROW].axis_size;
  if (!with_depth)
  {
    for (i = PN_ST_DEPTH_ROW; i < PN_ST_BG_ROW; i++)
    {
      items[i].axis_size  = 0;
      items[i].cross_size = 0;
    }
  }

  items[PN_ST_BUTTONS].axis_size = wuss_std_height(wuss, wuss_STD_PRIMARY_BUTTON);
  items[PN_ST_CANCEL].cross_size =
    wuss_std_height(wuss, wuss_STD_SECONDARY_BUTTON);
  items[PN_ST_CREATE].cross_size =
    wuss_std_height(wuss, wuss_STD_PRIMARY_BUTTON);

  /* each label's natural width; the size group widens the others to match.
   * a field fits PN_DIGITS + 1 digits with a space either side */
  field_w = task_field_width(wuss, "99999");
  items[PN_ST_DIM_LABEL].axis_size    = task_text_width(wuss, "Dimensions");
  items[PN_ST_WIDTH].axis_size        = field_w;
  items[PN_ST_X_LABEL].axis_size      = task_text_width(wuss, "x");
  items[PN_ST_HEIGHT].axis_size       = field_w;
  items[PN_ST_BG_LABEL].axis_size     = task_text_width(wuss, "Background");
  items[PN_ST_BG].axis_size  = nswatches * (PN_SWATCH + PN_SWATCH_GAP) -
                               PN_SWATCH_GAP;
  items[PN_ST_BG].cross_size = PN_SWATCH;
  items[PN_ST_CANCEL].axis_size =
    task_button_width(wuss, "Cancel", wuss_STD_SECONDARY_BUTTON_BORDER);
  items[PN_ST_CREATE].axis_size =
    task_button_width(wuss, action, wuss_STD_PRIMARY_BUTTON_BORDER);

  rc = stack_smallest(items, NELEMS(items), size);
  if (rc != result_OK)
    return rc;

  root = (box_t) BOX_POS_SIZE(0, 0, size->w, size->h);

  return stack_solve(items, NELEMS(items), &root, boxes);
}

/* fit the swatches to their count, at the left of their layout box */
static void paintingnew_place_swatches(paintingnew_t *pn, const box_t *box)
{
  pn->swatches.bbox = (box_t) BOX_POS_SIZE(box->x0, box->y0,
                                           pn->swatches.ncolours *
                                           (PN_SWATCH + PN_SWATCH_GAP) -
                                           PN_SWATCH_GAP,
                                           PN_SWATCH);
}

static result_t paintingnew_build_icons(paintingnew_t *pn,
                                        const box_t    boxes[PN_ST__LIMIT])
{
  result_t               rc;
  wuss_icon_spec_t       specs[PN_ICON__COUNT];
  wuss_dialogue_action_t actions[2];
  char                   width_text[PN_DIGITS + 2];
  char                   height_text[PN_DIGITS + 2];
  int                    i;

  paintingnew_place_swatches(pn, &boxes[PN_ST_BG]);

  wuss_icon_spec_label(&specs[PN_ICON_DIM_LABEL], boxes[PN_ST_DIM_LABEL],
                       "Dimensions", wuss_ICON_FLAGS_JUSTIFY_RIGHT);
  snprintf(width_text, sizeof(width_text), "%d", PN_DEFAULT_W);
  wuss_icon_spec_writable(&specs[PN_ICON_WIDTH], boxes[PN_ST_WIDTH],
                          width_text, sizeof(width_text),
                          wuss_ICON_FLAGS_JUSTIFY_CENTRE);
  specs[PN_ICON_WIDTH].validation = wuss_VALIDATION_UNSIGNED;

  wuss_icon_spec_label(&specs[PN_ICON_X_LABEL], boxes[PN_ST_X_LABEL],
                       "x", wuss_ICON_FLAGS_JUSTIFY_CENTRE);
  snprintf(height_text, sizeof(height_text), "%d", PN_DEFAULT_H);
  wuss_icon_spec_writable(&specs[PN_ICON_HEIGHT], boxes[PN_ST_HEIGHT],
                          height_text, sizeof(height_text),
                          wuss_ICON_FLAGS_JUSTIFY_CENTRE);
  specs[PN_ICON_HEIGHT].validation = wuss_VALIDATION_UNSIGNED;

  wuss_icon_spec_label(&specs[PN_ICON_BG_LABEL], boxes[PN_ST_BG_LABEL],
                       "Background", wuss_ICON_FLAGS_JUSTIFY_RIGHT);

  wuss_icon_spec_label(&specs[PN_ICON_DEPTH_LABEL], boxes[PN_ST_DEPTH_LABEL],
                       "Colours", wuss_ICON_FLAGS_JUSTIFY_RIGHT);
  for (i = 0; i < PN_DEPTHS; i++)
    wuss_icon_spec_radio(&specs[PN_ICON_DEPTH + i], boxes[PN_ST_DEPTH + i],
                         g_paintingnew_names[i], PN_G_DEPTH);

  wuss_icon_spec_action(&specs[PN_ICON_CANCEL], boxes[PN_ST_CANCEL],
                        "Cancel", 0);
  wuss_icon_spec_action(&specs[PN_ICON_CREATE], boxes[PN_ST_CREATE],
                        pn->action, 1);

  rc = wuss_icon_create_array(wuss_dialogue_window(pn->dialogue), specs,
                              PN_ICON__COUNT, pn->icons);
  if (rc != result_OK)
    return rc;

  /* millions to start; the choice is kept from then on */
  wuss_icon_set_selected(wuss_dialogue_window(pn->dialogue),
                         pn->icons[PN_ICON_DEPTH + PN_DEPTHS - 1], 1);

  /* the collapsed depth row has empty boxes, but its icons still draw */
  if (!pn->with_depth)
    for (i = PN_ICON_DEPTH_LABEL; i < PN_ICON_CANCEL; i++)
      wuss_icon_set_hidden(wuss_dialogue_window(pn->dialogue), pn->icons[i], 1);

  actions[0].icon = pn->icons[PN_ICON_CANCEL];
  actions[0].fn   = paintingnew_action_cancel;
  actions[1].icon = pn->icons[PN_ICON_CREATE];
  actions[1].fn   = paintingnew_action_create;

  wuss_dialogue_set_cancel(pn->dialogue, pn->icons[PN_ICON_CANCEL]);

  return wuss_dialogue_set_actions(pn->dialogue, actions, 2);
}

static result_t paintingnew_relayout(paintingnew_t *pn)
{
  result_t       rc;
  size2d_t       size;
  box_t          boxes[PN_ST__LIMIT];
  wuss_window_t *window;
  int            i;

  rc = paintingnew_layout(pn->wuss, pn->action, pn->with_depth,
                          pn->swatches.ncolours, &size, boxes);
  if (rc != result_OK)
    return rc;

  window = wuss_dialogue_window(pn->dialogue);

  rc = task_fit_window(window, size);
  if (rc != result_OK)
    return rc;

  for (i = 0; i < PN_ICON__COUNT; i++)
    wuss_icon_set_bbox(window, pn->icons[i], &boxes[g_paintingnew_item[i]]);
  paintingnew_place_swatches(pn, &boxes[PN_ST_BG]);

  return result_OK;
}

/* the dialogue's own task: not autoclose, so it survives its window being
 * dismissed and shown again. Its QUIT, while the window is still alive,
 * frees everything */
static result_t paintingnew_handle(wuss_window_t      *window,
                                   const wuss_event_t *event,
                                   void               *task_data)
{
  result_t       rc;
  paintingnew_t *pn;
  int            i;

  pn = task_data;

  switch (event->kind)
  {
  case wuss_EVENT_ICON:
    rc = result_OK;
    (void) wuss_dialogue_handle_icon(pn->dialogue, event, &rc);
    return rc;

  case wuss_EVENT_REDRAW:
    wuss_swatches_draw(&pn->swatches, event);
    return result_OK;

  case wuss_EVENT_MOUSE:
    if (event->data.mouse.action != wuss_MOUSE_DOWN ||
        !(event->data.mouse.button & (wuss_BUTTON_SELECT | wuss_BUTTON_ADJUST)))
      return result_OK;
    i = wuss_swatches_hit_test(&pn->swatches, event->data.mouse.point);
    if (i >= 0)
    {
      pn->swatches.selected = i;
      wuss_window_invalidate_visible(window);
    }
    return result_OK;

  case wuss_EVENT_KEY:
    rc = result_WUSS_KEY_UNCLAIMED;
    (void) wuss_dialogue_handle_key(pn->dialogue, event, &rc);
    return rc;

  case wuss_EVENT_CLOSE:
    wuss_dialogue_handle_close(pn->dialogue, window);
    return result_OK;

  case wuss_EVENT_MENU_CLOSED:
    pn->menu_handle = NULL; /* wuss closed the chain under us */
    return result_OK;

  case wuss_EVENT_PRE_SHOW:
    if (event->data.pre_show.handle == NULL)
      return result_OK; /* shown by paintingnew_open */
    pn->leaf_handle = event->data.pre_show.handle;
    return wuss_menu_open_window_now(event->data.pre_show.handle,
                                     event->data.pre_show.index);

  /* no wuss_EVENT_SHOW: the menu puts the caret in the width field, and taking
   * the focus before it does would stop it giving the focus back on closing */

  case wuss_EVENT_RELAYOUT:
    return paintingnew_relayout(pn);

  case wuss_EVENT_QUIT:
    wuss_dialogue_destroy(pn->dialogue); /* leaves pn->window */
    if (pn->window != NULL)
      wuss_window_destroy(pn->window);
    if (pn->slot != NULL)
      *pn->slot = NULL;
    free(pn);
    return result_OK;

  default:
    return result_OK;
  }
}

result_t paintingnew_create(paintingnew_t          **slot,
                            wuss_t                  *wuss,
                            const char              *title,
                            const char              *action,
                            int                      with_depth,
                            paintingnew_accept_fn_t *accept,
                            void                    *opaque)
{
  result_t         rc;
  paintingnew_t   *pn;
  wuss_task_desc_t desc;
  size2d_t         size;
  box_t            boxes[PN_ST__LIMIT];
  box_t            content;

  pn = calloc(1, sizeof(*pn));
  if (pn == NULL)
    return result_OOM;

  pn->slot   = slot;
  pn->wuss   = wuss;
  pn->accept = accept;
  pn->opaque = opaque;
  pn->action = action;
  pn->with_depth = with_depth;

  desc.handle    = paintingnew_handle;
  desc.task_data = pn;
  desc.name      = "Painting-New";
  rc = wuss_task_create(wuss, &desc, &pn->task);
  if (rc != result_OK)
  {
    free(pn); /* nothing registered yet */
    return rc;
  }

  /* black, white, then transparent; white to start */
  pn->bg[0]             = colour_rgb(0x00, 0x00, 0x00);
  pn->bg[1]             = colour_rgb(0xFF, 0xFF, 0xFF);
  pn->bg[2]             = colour_rgba(0x00, 0x00, 0x00, 0x00);
  pn->swatches.selected = 1;
  pn->swatches.gap      = PN_SWATCH_GAP;
  pn->swatches.outline  = 1;
  pn->swatches.colours  = pn->bg;
  pn->swatches.ncolours = PN_BG_DEFAULT;
  pn->swatches.columns  = PN_BG_DEFAULT;

  /* our own window, not wuss_dialogue_create's, which takes no redraws */
  rc = paintingnew_layout(wuss, action, with_depth, PN_BG_DEFAULT, &size,
                          boxes);
  if (rc == result_OK)
  {
    content = (box_t) BOX_POS_SIZE(0, 0, size.w, size.h);
    rc = wuss_window_create(pn->task, &content, title,
                            wuss_WINDOW_HIDDEN | wuss_WINDOW_FOCUSABLE,
                            wuss_BACKDROP_COLOUR(wuss_COLOUR_WINDOW),
                            size, size, &pn->window);
  }
  if (rc == result_OK)
    rc = wuss_dialogue_create_on_window(pn->window, NULL, pn, &pn->dialogue);
  if (rc == result_OK)
    rc = paintingnew_build_icons(pn, boxes);
  if (rc != result_OK)
  {
    wuss_task_destroy(pn->task); /* its QUIT frees pn */
    return rc;
  }

  *slot = pn;

  return result_OK;
}

result_t paintingnew_open(paintingnew_t *pn)
{
  result_t       rc;
  wuss_window_t *win;

  win = wuss_dialogue_window(pn->dialogue);

  /* where an icon bar menu would open, as it is opened from the icon bar */
#ifdef WUSS_ICONBAR
  rc = wuss_iconbar_open_window(pn->task, win, &pn->menu_handle);
#else
  /* unreachable: taskapp only offers this dialogue from an icon bar menu */
  rc = wuss_menu_open_window(pn->task, win, POINT(0, 0), &pn->menu_handle);
#endif
  if (rc != result_OK)
    return rc;

  (void) wuss_icon_set_caret(win, pn->icons[PN_ICON_WIDTH], -1);

  return result_OK;
}

void paintingnew_destroy(paintingnew_t *pn)
{
  if (pn == NULL)
    return;

  /* the slot's owner may be freed before the task's QUIT arrives, as when
   * wuss itself shuts down, so clear it now */
  *pn->slot = NULL;
  pn->slot  = NULL;

  /* not paintingnew_dismiss: wuss does not tell us when a chain we are a leaf
   * of closes, so leaf_handle may be freed by now, as at wuss_destroy */
  wuss_menu_close(pn->menu_handle);
  wuss_task_destroy(pn->task); /* its QUIT frees pn */
}

void paintingnew_set_size(paintingnew_t *pn, size2d_t size)
{
  wuss_window_t *win;
  char           text[PN_DIGITS + 2];

  win = wuss_dialogue_window(pn->dialogue);

  snprintf(text, sizeof(text), "%d", size.w);
  (void) wuss_icon_set_text(win, pn->icons[PN_ICON_WIDTH], text);
  snprintf(text, sizeof(text), "%d", size.h);
  (void) wuss_icon_set_text(win, pn->icons[PN_ICON_HEIGHT], text);
}

result_t paintingnew_offer_palette(paintingnew_t *pn, colour_t bg)
{
  const colour_t *palette;
  int             npalette;
  int             n;
  int             i;

  palette = wuss_get_palette(pn->wuss, &npalette);
  n       = MIN(npalette, wuss_SYSTEM_PALETTE_LENGTH);
  memcpy(pn->bg, palette, n * sizeof(*palette));
  pn->bg[n++] = colour_rgba(0x00, 0x00, 0x00, 0x00);

  for (i = 0; i < n; i++)
    if (pn->bg[i].primary == bg.primary)
      break;
  if (i == n)
    pn->bg[n++] = bg;

  pn->swatches.selected = i;
  pn->swatches.ncolours = n;
  pn->swatches.columns  = n;

  return paintingnew_relayout(pn);
}

wuss_window_t *paintingnew_window(const paintingnew_t *pn)
{
  return wuss_dialogue_window(pn->dialogue);
}

#endif /* WUSS_APP */
