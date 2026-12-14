/* wuss/tasks/common/histview.c -- a window showing an image's histogram */

#ifdef WUSS_APP

#include <string.h>

#include "base/utils.h"
#include "framebuf/colour.h"
#include "framebuf/screen.h"
#include "wuss/icon-spec.h"
#include "wuss/icon.h"

#include "common.h"
#include "histview.h"

/* ----------------------------------------------------------------------- */

#define HISTVIEW_PLOT_W 256 /* a column per level */
#define HISTVIEW_PLOT_H 128
#define HISTVIEW_RAMP_H 8   /* the grey ramp under the plot */

/* the window's content height: the plot, then the ramp */
#define HISTVIEW_HEIGHT \
  (wuss_STD_INSET + HISTVIEW_PLOT_H + wuss_STD_GAP + HISTVIEW_RAMP_H + \
   wuss_STD_INSET)

/* the pane's icons */
enum
{
  PANE_CUMULATIVE,
  PANE_COMPONENTS,     /* label */
  PANE_COMPONENTS_MENU /* its pop-up arrow */
};

/* each Components row's effects_histogram row */
static const int g_source[HISTVIEW__LIMIT] =
{
  effects_histogram_LUMA,
  effects_histogram_RED,
  effects_histogram_GREEN,
  effects_histogram_BLUE
};

static const char *const g_names[HISTVIEW__LIMIT] =
{
  "Luma",
  "Red",
  "Green",
  "Blue"
};

/* ----------------------------------------------------------------------- */

/* Lay out the pane: Cumulative at the left and the Components label and its
 * pop-up arrow at the right. Fill boxes, set *pane_h and return the width of
 * the window and its pane. */
static int histview_boxes(const wuss_t *wuss,
                          box_t         boxes[HISTVIEW_PANE_NICONS],
                          int          *pane_h)
{
  int label_w;
  int arrow_w;
  int button_h;
  int option_w;
  int row_h;
  int width;
  int y;

  label_w  = task_text_width(wuss, "Components");
  arrow_w  = task_arrow_width(wuss);
  button_h = wuss_std_height(wuss, wuss_STD_SECONDARY_BUTTON);
  option_w = wuss_STD_GLYPH_SIZE + wuss_STD_GAP +
             task_text_width(wuss, "Cumulative");
  row_h    = MAX(button_h, wuss_STD_GLYPH_SIZE);
  width    = MAX(HISTVIEW_PLOT_W + 2 * wuss_STD_INSET,
                 option_w + label_w + arrow_w + 2 * wuss_STD_GAP +
                 2 * wuss_STD_INSET);
  y        = wuss_STD_INSET + (row_h - button_h) / 2;

  boxes[PANE_CUMULATIVE] = (box_t) BOX_POS_SIZE(wuss_STD_INSET,
                                                wuss_STD_INSET +
                                                (row_h -
                                                 wuss_STD_GLYPH_SIZE) / 2,
                                                option_w,
                                                wuss_STD_GLYPH_SIZE);
  boxes[PANE_COMPONENTS_MENU] = (box_t) BOX_POS_SIZE(width - wuss_STD_INSET -
                                                     arrow_w, y,
                                                     arrow_w, button_h);
  boxes[PANE_COMPONENTS]      = (box_t) BOX_POS_SIZE(width - wuss_STD_INSET -
                                                     arrow_w - wuss_STD_GAP -
                                                     label_w, y,
                                                     label_w, button_h);

  *pane_h = row_h + 2 * wuss_STD_INSET;

  return width;
}

/* Work out the plotted heights of the shown components, all to one scale: a
 * count per level, or with cumulative the running total, against the largest
 * shown. Any used level is at least a pixel high. */
static void histview_scale(histview_t *hv)
{
  unsigned long       max;
  unsigned long       sum;
  unsigned long       v;
  int                 r, i;
  const unsigned int *counts;

  max = 0;
  for (r = 0; r < HISTVIEW__LIMIT; r++)
  {
    if ((hv->components & (1u << r)) == 0)
      continue;

    counts = hv->hist[g_source[r]];
    sum    = 0;
    for (i = 0; i < 256; i++)
    {
      sum += counts[i];
      v    = hv->cumulative ? sum : counts[i];
      max  = MAX(max, v);
    }
  }

  for (r = 0; r < HISTVIEW__LIMIT; r++)
  {
    if ((hv->components & (1u << r)) == 0)
      continue;

    counts = hv->hist[g_source[r]];
    sum    = 0;
    for (i = 0; i < 256; i++)
    {
      sum += counts[i];
      v    = hv->cumulative ? sum : counts[i];
      hv->heights[r][i] = max == 0 ? 0 : (unsigned short)
                          DIVIDE_ROUNDING_UP((unsigned long long) v *
                                             HISTVIEW_PLOT_H, max);
    }
  }
}

/* Rescale and redraw, as after the options change. */
static void histview_changed(histview_t *hv)
{
  histview_scale(hv);
  if (hv->window != NULL)
    wuss_window_invalidate_visible(hv->window);
}

static void histview_count(histview_t *hv, const bitmap_t *bm)
{
  if (effects_histogram(bm, hv->hist) != result_OK)
    memset(hv->hist, 0, sizeof(hv->hist));

  histview_changed(hv);
}

/* ----------------------------------------------------------------------- */

void histview_init(histview_t *hv, taskapp_instance_t *base)
{
  int i;

  memset(hv, 0, sizeof(*hv));
  hv->base       = base;
  hv->components = 1u << HISTVIEW_LUMA;

  for (i = 0; i < HISTVIEW__LIMIT; i++)
    WUSS_MENU_ITEM(hv->items, i, g_names[i], 0);
  WUSS_MENU_TITLE(hv->menu, "Components", hv->items, HISTVIEW__LIMIT);
}

/* Make the pane under the window. */
static result_t histview_pane_create(histview_t *hv)
{
  result_t         rc;
  wuss_t          *wuss;
  box_t            boxes[HISTVIEW_PANE_NICONS];
  int              width;
  int              pane_h;
  wuss_icon_spec_t specs[HISTVIEW_PANE_NICONS];

  wuss  = hv->base->wuss;
  width = histview_boxes(wuss, boxes, &pane_h);

  rc = wuss_window_create_placed(hv->base->delegate, SIZE2D(width, pane_h),
                                 NULL,
                                 wuss_WINDOW_NO_TITLEBAR |
                                 wuss_WINDOW_NO_OUTLINE  |
                                 wuss_WINDOW_NO_REDRAW,
                                 wuss_BACKDROP_COLOUR(wuss_COLOUR_WINDOW),
                                 SIZE2D(width, pane_h), SIZE2D(0, 0),
                                 &hv->pane);
  if (rc != result_OK)
    return rc;

  wuss_icon_spec_option(&specs[PANE_CUMULATIVE], boxes[PANE_CUMULATIVE],
                        "Cumulative");
  wuss_icon_spec_label(&specs[PANE_COMPONENTS], boxes[PANE_COMPONENTS],
                       "Components", wuss_ICON_FLAGS_JUSTIFY_RIGHT);
  task_arrow_spec(wuss, boxes[PANE_COMPONENTS_MENU],
                  &specs[PANE_COMPONENTS_MENU]);

  rc = wuss_icon_create_array(hv->pane, specs, HISTVIEW_PANE_NICONS,
                              hv->pane_icons);
  if (rc != result_OK)
    return rc;

  wuss_icon_set_selected(hv->pane, hv->pane_icons[PANE_CUMULATIVE],
                         hv->cumulative);

  return wuss_window_attach_pane(hv->pane, hv->window, wuss_EDGE_BOTTOM);
}

result_t histview_open(histview_t     *hv,
                       wuss_window_t  *parent,
                       const bitmap_t *bm)
{
  result_t     rc;
  wuss_place_t place;
  box_t        boxes[HISTVIEW_PANE_NICONS];
  int          pane_h;
  size2d_t     size;

  histview_count(hv, bm);

  if (hv->window != NULL)
  {
    wuss_window_restack(hv->window, wuss_ZORDER_FRONT);
    return result_OK;
  }

  /* make room for the pane and its divider, which attaching takes from the
   * content, then fit the content to the plot */
  place = task_place_after(parent);
  size  = SIZE2D(histview_boxes(hv->base->wuss, boxes, &pane_h),
                 HISTVIEW_HEIGHT);
  rc = wuss_window_create_at(hv->base->delegate, &place,
                             SIZE2D(size.w, size.h + pane_h + wuss_STD_GAP),
                             "Histogram",
                             wuss_WINDOW_DEFAULT &
                             ~(wuss_WINDOW_HSCROLL | wuss_WINDOW_VSCROLL),
                             wuss_NO_BACKDROP, size, size, &hv->window);
  if (rc != result_OK)
    return rc;

  rc = histview_pane_create(hv);
  if (rc == result_OK)
    rc = wuss_window_resize(hv->window, size);
  if (rc != result_OK)
  {
    if (hv->pane != NULL)
      wuss_window_destroy(hv->pane);
    hv->pane = NULL;
    histview_close(hv);
    return rc;
  }

  /* for its size with the pane */
  return wuss_window_place(hv->window, &place);
}

void histview_update(histview_t *hv, const bitmap_t *bm)
{
  if (hv->window == NULL)
    return;

  histview_count(hv, bm);
}

void histview_close(histview_t *hv)
{
  if (hv->window == NULL)
    return;

  wuss_window_destroy(hv->window); /* and the pane */
  hv->window = NULL;
  hv->pane   = NULL;
}

/* ----------------------------------------------------------------------- */

static void histview_redraw(histview_t *hv, const wuss_event_t *event)
{
  screen_t    *scr;
  const box_t *bounds;
  colour_t     ink[HISTVIEW__LIMIT];
  int          shown;
  int          x, base;
  int          r, i;
  int          h, prev, top, bottom;

  scr    = event->data.redraw.scr;
  bounds = event->data.redraw.bounds;
  ink[HISTVIEW_LUMA]  = colour_rgb(0x00, 0x00, 0x00);
  ink[HISTVIEW_RED]   = colour_rgb(0xDD, 0x22, 0x22);
  ink[HISTVIEW_GREEN] = colour_rgb(0x22, 0xAA, 0x22);
  ink[HISTVIEW_BLUE]  = colour_rgb(0x22, 0x44, 0xDD);
  x    = bounds->x0 - event->data.redraw.scroll.x +
         (bounds->x1 - bounds->x0 - HISTVIEW_PLOT_W) / 2;
  base = bounds->y0 - event->data.redraw.scroll.y + wuss_STD_INSET +
         HISTVIEW_PLOT_H;

  screen_fill_rect(scr, bounds->x0, bounds->y0,
                   SIZE2D(bounds->x1 - bounds->x0, bounds->y1 - bounds->y0),
                   colour_rgb(0xFF, 0xFF, 0xFF));

  shown = 0;
  for (r = 0; r < HISTVIEW__LIMIT; r++)
    if (hv->components & (1u << r))
      shown++;

  /* luma last, so on top */
  for (r = HISTVIEW__LIMIT - 1; r >= 0; r--)
  {
    if ((hv->components & (1u << r)) == 0)
      continue;

    prev = hv->heights[r][0];
    for (i = 0; i < 256; i++)
    {
      h = hv->heights[r][i];
      if (shown == 1)
      {
        if (h > 0)
          screen_fill_rect(scr, x + i, base - h, SIZE2D(1, h), ink[r]);
      }
      else
      {
        /* a step outline, joining this level to the last, on the baseline
         * at the least */
        top    = MAX(MAX(h, prev), 1);
        bottom = MAX(MIN(h, prev), 1);
        screen_fill_rect(scr, x + i, base - top,
                         SIZE2D(1, top - bottom + 1), ink[r]);
      }
      prev = h;
    }
  }

  if (hv->cumulative)
    for (i = 1; i < 4; i++)
      screen_fill_rect(scr, x, base - HISTVIEW_PLOT_H * i / 4,
                       SIZE2D(HISTVIEW_PLOT_W, 1),
                       colour_rgb(0x99, 0x99, 0x99));

  for (i = 0; i < 256; i++)
    screen_fill_rect(scr, x + i, base + wuss_STD_GAP,
                     SIZE2D(1, HISTVIEW_RAMP_H), colour_rgb(i, i, i));
}

/* a wuss_EVENT_ICON on the pane */
static result_t histview_pane_icon(histview_t *hv, const wuss_event_t *event)
{
  wuss_icon_t *icon;
  point_t      at;

  icon = event->data.icon.icon;

  /* the menu opens on the press */
  if (event->data.icon.action == wuss_MOUSE_DOWN &&
      (event->data.icon.button & (wuss_BUTTON_SELECT | wuss_BUTTON_ADJUST)) &&
      icon == hv->pane_icons[PANE_COMPONENTS_MENU])
  {
    wuss_get_pointer(hv->base->wuss, &at);
    return wuss_menu_open_ticked(hv->base->delegate, &hv->menu,
                                 hv->components, at,
                                 &hv->base->menu_handle);
  }

  if (event->data.icon.action != wuss_MOUSE_UP)
    return result_OK;

  if (icon == hv->pane_icons[PANE_CUMULATIVE])
  {
    /* the option has already toggled itself */
    hv->cumulative = wuss_icon_get_selected(icon);
    histview_changed(hv);
  }

  return result_OK;
}

int histview_event(histview_t         *hv,
                   wuss_window_t      *window,
                   const wuss_event_t *event,
                   result_t           *rc)
{
  int index;

  *rc = result_OK;

  if (event->kind == wuss_EVENT_MENU_SELECT)
  {
    if (event->data.menu_select.menu != &hv->menu)
      return 0;

    index = event->data.menu_select.index;
    if (index < 0 || index >= HISTVIEW__LIMIT)
      return 1;

    hv->components ^= 1u << index;
    wuss_menu_tick_item_live(hv->base->menu_handle, &hv->menu, index,
                             (hv->components >> index) & 1);
    if (hv->components == 0) /* never show nothing: fall back to luma */
    {
      hv->components = 1u << HISTVIEW_LUMA;
      wuss_menu_tick_item_live(hv->base->menu_handle, &hv->menu,
                               HISTVIEW_LUMA, 1);
    }
    histview_changed(hv);
    return 1;
  }

  if (hv->window == NULL || window == NULL)
    return 0;

  if (window == hv->pane)
  {
    if (event->kind != wuss_EVENT_ICON)
      return 0;
    *rc = histview_pane_icon(hv, event);
    return 1;
  }

  if (window != hv->window)
    return 0;

  switch (event->kind)
  {
  case wuss_EVENT_REDRAW:
    histview_redraw(hv, event);
    return 1;

  case wuss_EVENT_CLOSE:
    hv->window = NULL; /* and the pane */
    hv->pane   = NULL;
    return 1;

  default:
    return 0; /* clicks and keys go to the owner */
  }
}

#endif /* WUSS_APP */
