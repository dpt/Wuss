/* wuss/gadget/gridview.c -- a glyph+label grid on a caller's window */

#include <limits.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>

#ifdef FORTIFY
#include "fortify/fortify.h"
#endif

#include "base/result.h"
#include "base/utils.h"
#include "datastruct/bitvec.h"
#include "framebuf/bitmap.h"
#include "framebuf/bmfont.h"
#include "framebuf/screen.h"
#include "geom/box.h"
#include "geom/point.h"
#include "geom/size.h"
#include "utils/array.h"

#include "wuss/icon.h"
#include "wuss/window.h"

#include "wuss/gadget/gridview.h"
#include "wuss/gadget/rubberband.h"

#include "../core/types.h"
#include "../core/geometry.h"
#include "../core/input.h"
#include "../core/palette.h"
#include "../font/font.h"
#include "../icon.h"

/* ----------------------------------------------------------------------- */

#define GRIDVIEW_ELLIPSIS "..."

/* longest label drawn, in bytes, ellipsis included */
#define GRIDVIEW_LABEL_BUF 64

/* a selected label's capsule is drawn this far outside its text's capsule */
#define GRIDVIEW_CAPSULE_OUTSET 2

/* the window never shrinks narrower than a cell with a label this long */
#define GRIDVIEW_MIN_LABEL_CHARS 10

/* with no items there is no glyph to measure, so an empty grid assumes one
 * this tall (a RISC OS file icon's height) to keep a cell's room for one,
 * unless wuss_gridview_set_empty_glyph_height says otherwise */
#define GRIDVIEW_EMPTY_GLYPH_H 34

/* how far the insertion marker's end bars reach either side of its line, and
 * so its overall thickness, in pixels */
#define GRIDVIEW_MARKER_REACH 2
#define GRIDVIEW_MARKER_THICK (2 * GRIDVIEW_MARKER_REACH + 1)

static void gridview_reflow(wuss_gridview_t *gv);
static void gridview_clear_selected(wuss_gridview_t *gv);

/* a glyph and its half-size copy, made for the small modes; small is NULL
 * if it could not be made (the glyph is then plotted scaled, if it can be) */
struct gridview_small
{
  const bitmap_t *src;
  bitmap_t       *small;
};

/* wuss_gridview::flags bits */
enum
{
  gridview_FLAG_MENU_CLOSED = 1u << 0, /* the menu that selected menu_index
                                        * has picked and closed; undo at the
                                        * next event */
  gridview_FLAG_ORDERED     = 1u << 1, /* a drag marks where it will land */
  gridview_FLAG_POW2        = 1u << 2, /* columns restricted to 1, 2, 4... */
  gridview_FLAG_SELECTABLE  = 1u << 3,
  gridview_FLAG_FIXED_CELL  = 1u << 4, /* cell set by the caller */
  gridview_FLAG_HAS_BG      = 1u << 5, /* bg replaces window_bg */
  gridview_FLAG_RANGES      = 1u << 6  /* SHIFT clicks act on ranges */
};

struct wuss_gridview
{
  alloc_t                       alloc;   /* copied hooks; wuss_t not retained */
  wuss_window_t                 *window;
  wuss_gridview_item_fn_t       *item_fn;
  wuss_gridview_activate_fn_t   *activate;
  wuss_gridview_drag_fn_t       *drag;    /* NULL: items are not draggable */
  int                            count;
  int                            press_index; /* item pressed, -1 for none */
  int                            cursor;  /* item arrow keys move from, -1
                                           * for none */
  int                            menu_index; /* item selected only for an
                                              * open menu, -1 for none */
  point_t                        press_point; /* its document point */
  wuss_button_t                  press_button; /* button that pressed it */
  unsigned int                   flags;   /* gridview_FLAG_* */
  int                            drag_index; /* item being dragged, -1 for
                                              * none */
  box_t                          marker;  /* insertion marker's document box,
                                           * empty for none */
  wuss_rubberband_t              band;    /* a press on empty space */
  void                          *opaque;
  bitvec_t                      *selected;
  int                            label_chars;
  wuss_gridview_mode_t           mode;
  size2d_t                       cell;    /* glyph+label cell size, with padding */
  size2d_t                       glyph;   /* widest and tallest glyph */
  int                            label_w; /* widest label, capped, with its
                                           * capsule's ends */
  int                            info_w[wuss_GRIDVIEW_MAX_INFO]; /* widest
                                           * of each info column; measured
                                           * in wuss_GRIDVIEW_FULL only */
  int                            min_label_w; /* GRIDVIEW_MIN_LABEL_CHARS wide */
  struct gridview_small         *smalls;  /* half-size glyphs made so far */
  int                            nsmalls;
  int                            smalls_cap;
  bmfont_t                      *measured_font; /* font last measured with */
  int                            measured_height; /* its height then */
  int                            pad_x;   /* cell side edge to its contents */
  int                            pad_y;   /* cell top/bottom edge to contents */
  int                            spacing; /* glyph to label */
  int                            columns; /* set by reflow; at least 1 once
                                           * reflowed, 0 before */
  size2d_t                       doc;     /* extent last given the window */
  int                            inset;   /* margin round the whole grid */
  int                            max_columns; /* 0 for no limit */
  int                            min_w;   /* caller's least content width */
  int                            empty_h; /* glyph height assumed when empty */
  colour_t                      bg;
  wuss_gridview_draw_fn_t       *draw;    /* NULL: draw glyph and label */
};

/* ----------------------------------------------------------------------- */

/* Item "index"'s appearance, cleared first so the callback need only set
 * what it has. */
static void gridview_get_item(wuss_gridview_t      *gv,
                              int                   index,
                              wuss_gridview_item_t *item)
{
  memset(item, 0, sizeof(*item));
  gv->item_fn(gv, index, item, gv->opaque);
}

/* A glyph's size in the small modes: half, rounded up. */
static size2d_t gridview_small_size(size2d_t size)
{
  return SIZE2D((size.w + 1) / 2, (size.h + 1) / 2);
}

/* Walk every item once and record the widest and tallest glyph
 * (GRIDVIEW_EMPTY_GLYPH_H tall if there are no items), the widest label
 * (capped at "label_chars" characters of the window's font) and, in
 * wuss_GRIDVIEW_FULL, the widest of each info column. Costs a text measure
 * per item, so it runs only when the items, the font or the mode may have
 * changed -- the label cap stops one long name inflating the grid. */
static void gridview_measure_items(wuss_gridview_t *gv)
{
  wuss_t              *wuss;
  bmfont_t            *font;
  wuss_gridview_item_t item;
  bmfont_width_t       char_w, text_w;
  int                  glyph_w, glyph_h, label_w, cap_w, i, j;

  wuss    = gv->window->task->wuss;
  font    = wuss->fonts.fonts[wuss_FONT_SLOT_REGULAR];
  glyph_w = 0;
  glyph_h = 0;
  label_w = 0;
  cap_w   = 0;
  for (j = 0; j < wuss_GRIDVIEW_MAX_INFO; j++)
    gv->info_w[j] = 0;

  gv->min_label_w = 0;
  if (font != NULL)
  {
    char_w = wuss__text_width(font, "M");
    cap_w           = (int) char_w * gv->label_chars;
    gv->min_label_w = (int) char_w * MIN(gv->label_chars,
                                         GRIDVIEW_MIN_LABEL_CHARS);
  }

  for (i = 0; i < gv->count; i++)
  {
    gridview_get_item(gv, i, &item);
    if (item.glyph != NULL)
    {
      glyph_w = MAX(glyph_w, item.glyph->size.w);
      glyph_h = MAX(glyph_h, item.glyph->size.h);
    }

    if (font == NULL)
      continue;

    if (item.label != NULL)
    {
      text_w = wuss__text_width(font, item.label);
      label_w = MAX(label_w, MIN((int) text_w, cap_w));
    }

    if (gv->mode != wuss_GRIDVIEW_FULL)
      continue;

    for (j = 0; j < wuss_GRIDVIEW_MAX_INFO; j++)
    {
      if (item.info[j] == NULL || item.info[j][0] == '\0')
        continue;

      text_w = wuss__text_width(font, item.info[j]);
      gv->info_w[j] = MAX(gv->info_w[j], (int) text_w);
    }
  }

  /* labels are drawn in a capsule with half-height round ends */
  if (label_w > 0)
  {
    int height;

    bmfont_get_info(font, NULL, &height, NULL, NULL);
    label_w += 2 * (height / 2);
  }

  if (gv->count == 0)
    glyph_h = gv->empty_h;

  gv->glyph           = SIZE2D(glyph_w, glyph_h);
  gv->label_w         = label_w;
  gv->measured_font   = font;
  gv->measured_height = wuss__fontset_height(&wuss->fonts,
                                             wuss_FONT_SLOT_REGULAR);
}

/* Width the small modes give the glyph and the gap after it, 0 with no
 * glyphs. */
static int gridview_small_glyph_space(const wuss_gridview_t *gv)
{
  int w;

  w = gridview_small_size(gv->glyph).w;
  return w > 0 ? w + gv->spacing : 0;
}

/* Width the info columns take at a cell's right, each with a gap before it;
 * 0 outside wuss_GRIDVIEW_FULL. */
static int gridview_info_space(const wuss_gridview_t *gv)
{
  int w, j;

  w = 0;
  if (gv->mode == wuss_GRIDVIEW_FULL)
    for (j = 0; j < wuss_GRIDVIEW_MAX_INFO; j++)
      if (gv->info_w[j] > 0)
        w += gv->pad_x + gv->info_w[j];

  return w;
}

/* Cell size for a label "label_w" wide, from the cached glyph and info sizes,
 * the padding and the font height: glyph stacked over label in
 * wuss_GRIDVIEW_LARGE, else side by side. Cheap, so safe to call whenever
 * padding changes. */
static size2d_t gridview_cell_for(const wuss_gridview_t *gv, int label_w)
{
  const wuss_t *wuss;
  int           font_h;

  wuss   = gv->window->task->wuss;
  font_h = wuss__fontset_height(&wuss->fonts, wuss_FONT_SLOT_REGULAR);

  if (gv->mode == wuss_GRIDVIEW_LARGE)
    return SIZE2D(MAX(gv->glyph.w, label_w) + 2 * gv->pad_x,
                  gv->glyph.h + font_h + 2 * gv->pad_y + gv->spacing);

  return SIZE2D(2 * gv->pad_x + gridview_small_glyph_space(gv) + label_w +
                gridview_info_space(gv),
                MAX(gridview_small_size(gv->glyph).h, font_h) +
                2 * gv->pad_y);
}

static size2d_t gridview_cell_size(const wuss_gridview_t *gv)
{
  return gridview_cell_for(gv, gv->label_w);
}

/* Forget the half-size glyphs, e.g. once the pool's pixels may have
 * changed. */
static void gridview_free_smalls(wuss_gridview_t *gv)
{
  int i;

  for (i = 0; i < gv->nsmalls; i++)
    bitmap_destroy(&gv->alloc, gv->smalls[i].small);

  gv->nsmalls = 0;
}

/* The half-size copy of "glyph", made on first use: area-averaged so fine
 * detail survives. NULL if it cannot be made (paletted, or out of memory),
 * in which case the caller plots the glyph scaled instead. */
static const bitmap_t *gridview_small_glyph(wuss_gridview_t *gv,
                                            const bitmap_t  *glyph)
{
  bitmap_t  raw;
  bitmap_t *deep;
  bitmap_t *small;
  int       i;

  for (i = 0; i < gv->nsmalls; i++)
    if (gv->smalls[i].src == glyph)
      return gv->smalls[i].small;

  if (array_grow_alloc(&gv->alloc, (void **) &gv->smalls,
                       sizeof(*gv->smalls), gv->nsmalls, &gv->smalls_cap, 1,
                       8))
    return NULL;

  /* resize needs 32bpp: expand an RLE-compressed glyph, then a paletted one,
   * keeping its palette's alpha */
  small = NULL;
  if (bitmap_clone(&gv->alloc, glyph, &raw) == result_OK)
  {
    deep = NULL;
    if (pixelfmt_log2bpp(raw.format) == 5 ||
        bitmap_convert(&gv->alloc, &raw, pixelfmt_bgra8888, &deep) ==
        result_OK)
    {
      if (bitmap_resize(&gv->alloc, deep != NULL ? deep : &raw,
                        gridview_small_size(glyph->size),
                        bitmap_resample_BOX, 1, &small) != result_OK)
        small = NULL;
    }
    bitmap_destroy(&gv->alloc, deep);
    gv->alloc.free(raw.base);
    gv->alloc.free(raw.palette);
  }

  gv->smalls[gv->nsmalls].src   = glyph;
  gv->smalls[gv->nsmalls].small = small;
  gv->nsmalls++;

  return small;
}

result_t wuss_gridview_create(wuss_window_t               *window,
                              int                          count,
                              wuss_gridview_item_fn_t     *item_fn,
                              int                          label_chars,
                              wuss_gridview_activate_fn_t *activate,
                              void                        *opaque,
                              wuss_gridview_t            **out)
{
  wuss_t          *wuss;
  wuss_gridview_t *gv;

  if (out == NULL || window == NULL || item_fn == NULL)
    return result_NULL_ARG;

  if (count < 0 || label_chars < 1)
    return result_BAD_ARG;

  wuss = window->task->wuss;

  gv = wuss->alloc.malloc(sizeof(*gv));
  if (gv == NULL)
    return result_OOM;

  gv->selected = bitvec_create(&wuss->alloc, (unsigned int) count);
  if (gv->selected == NULL)
  {
    wuss->alloc.free(gv);
    return result_OOM;
  }

  gv->alloc       = wuss->alloc;
  gv->window      = window;
  gv->count       = count;
  gv->item_fn     = item_fn;
  gv->activate    = activate;
  gv->drag        = NULL;
  gv->press_index = -1;
  gv->flags       = gridview_FLAG_SELECTABLE;
  gv->drag_index  = -1;
  gv->marker      = (box_t) BOX_POS_SIZE(0, 0, 0, 0);
  gv->band.active = 0;
  gv->cursor      = -1;
  gv->menu_index  = -1;
  gv->opaque      = opaque;
  gv->label_chars = label_chars;
  gv->mode        = wuss_GRIDVIEW_LARGE;
  gv->smalls      = NULL;
  gv->nsmalls     = 0;
  gv->smalls_cap  = 0;
  gv->columns     = 0;
  gv->doc         = SIZE2D(0, 0);
  gv->inset       = 0;
  gv->max_columns = 0;
  gv->min_w       = 0;
  gv->empty_h     = GRIDVIEW_EMPTY_GLYPH_H;
  gv->pad_x       = wuss_STD_GAP * 2;
  gv->pad_y       = wuss_STD_GAP;
  gv->spacing     = wuss_STD_GAP;
  gv->draw       = NULL;
  gridview_measure_items(gv);
  gv->cell        = gridview_cell_size(gv);

  gridview_reflow(gv);

  *out = gv;
  return result_OK;
}

void wuss_gridview_destroy(wuss_gridview_t *doomed)
{
  if (doomed == NULL)
    return;

  gridview_free_smalls(doomed);
  doomed->alloc.free(doomed->smalls);
  bitvec_destroy(doomed->selected);
  doomed->alloc.free(doomed);
}

/* ----------------------------------------------------------------------- */

/* Columns that fit "width" under the layout policy: at least 1, at most the
 * item count and max_columns, and a power of two when pow2 is set. */
static int gridview_columns_for_width(const wuss_gridview_t *gv, int width)
{
  int cols, p;

  cols = (width - 2 * gv->inset) / gv->cell.w;
  cols = MAX(cols, 1);
  if (gv->mode == wuss_GRIDVIEW_FULL)
    return 1;
  if (gv->max_columns > 0)
    cols = MIN(cols, gv->max_columns);
  else
    cols = MIN(cols, MAX(gv->count, 1));

  if (gv->flags & gridview_FLAG_POW2)
  {
    p = 1;
    while (p * 2 <= cols)
      p *= 2;
    cols = p;
  }

  return cols;
}

static int gridview_width_for_columns(const wuss_gridview_t *gv, int cols)
{
  return 2 * gv->inset + cols * gv->cell.w;
}

/* Smallest content size: one cell, widened to fit a GRIDVIEW_MIN_LABEL_CHARS
 * label unless the caller fixed the cell size, and to the caller's minimum
 * width. */
static size2d_t gridview_min_size(const wuss_gridview_t *gv)
{
  int w;

  w = gv->cell.w;
  if ((gv->flags & gridview_FLAG_FIXED_CELL) == 0)
    w = MAX(w, gridview_cell_for(gv, gv->min_label_w).w);
  return SIZE2D(MAX(w + 2 * gv->inset, gv->min_w),
                gv->cell.h + 2 * gv->inset);
}

/* Columns wanted, held to the item count, and to one in wuss_GRIDVIEW_FULL. */
static int gridview_column_cap(const wuss_gridview_t *gv, int columns)
{
  if (gv->mode == wuss_GRIDVIEW_FULL)
    return 1;

  return MIN(MAX(columns, 1), MAX(gv->count, 1));
}

/* Top-left of "glyph" in a cell whose top-left is "cell", and its size as
 * drawn. */
static point_t gridview_glyph_at(const wuss_gridview_t *gv,
                                 const bitmap_t        *glyph,
                                 point_t                cell,
                                 size2d_t              *size)
{
  size2d_t room;

  if (gv->mode == wuss_GRIDVIEW_LARGE)
  {
    *size = glyph->size;
    return POINT(cell.x + (gv->cell.w - size->w) / 2, cell.y + gv->pad_y);
  }

  *size = gridview_small_size(glyph->size);
  room  = gridview_small_size(gv->glyph);
  return POINT(cell.x + gv->pad_x + (room.w - size->w) / 2,
               cell.y + (gv->cell.h - size->h) / 2);
}

/* Recompute the column count from the window's current content width, and
 * set the document extent to match. The extent is as wide as the widest
 * layout this screen and item count allow, so the window can always be
 * dragged wider; it is as tall as the rows the current layout needs. Does
 * nothing if neither the columns nor the extent changed. */
static void gridview_reflow(wuss_gridview_t *gv)
{
  box_t    content;
  size2d_t doc, max, min;
  int      cols, max_cols, rows;

  wuss_window_get_content_bounds(gv->window, &content);
  wuss_window_get_max_content(gv->window, &max);

  cols     = gridview_columns_for_width(gv, content.x1 - content.x0);
  max_cols = MAX(gridview_columns_for_width(gv, max.w), cols);
  rows     = DIVIDE_ROUNDING_UP(gv->count, cols);
  min      = gridview_min_size(gv);

  /* always positive: cell size and at least one column and row; at least
   * min wide, as the window's min_doc is capped to its doc */
  doc = SIZE2D(MAX(gridview_width_for_columns(gv, max_cols), min.w),
               MAX(rows, 1) * gv->cell.h + 2 * gv->inset);

  /* cannot fail: both sizes are positive */
  (void) wuss_window_set_min_size(gv->window, min);

  if (cols == gv->columns && doc.w == gv->doc.w && doc.h == gv->doc.h)
    return;

  gv->columns = cols;
  gv->doc     = doc;

  (void) wuss_window_set_doc(gv->window, doc);
}

/* Document-space bbox of cell "index". */
static box_t gridview_cell_box(const wuss_gridview_t *gv, int index)
{
  int col, row;

  col = index % gv->columns;
  row = index / gv->columns;
  return (box_t) BOX_POS_SIZE(gv->inset + col * gv->cell.w,
                              gv->inset + row * gv->cell.h,
                              gv->cell.w, gv->cell.h);
}

/* Document origin in screen space for a redraw event: the phase the
 * window's own background fill uses, so dithered fills line up with it. */
static point_t gridview_origin(const wuss_event_t *event)
{
  return POINT(event->data.redraw.bounds->x0 - event->data.redraw.scroll.x,
               event->data.redraw.bounds->y0 - event->data.redraw.scroll.y);
}

/* Item index under document point "p", or -1 if none (including gaps and
 * past the last item). */
static int gridview_hit_test(const wuss_gridview_t *gv, point_t p)
{
  int col, row, index;

  p.x -= gv->inset;
  p.y -= gv->inset;
  if (p.x < 0 || p.y < 0)
    return -1;

  col = p.x / gv->cell.w;
  row = p.y / gv->cell.h;
  if (col >= gv->columns)
    return -1;

  index = row * gv->columns + col;
  return (index >= 0 && index < gv->count) ? index : -1;
}

/* Fit "label" to a cell's room for it, eliding it if too long, into "buf"
 * ("len" bytes), and place it in the cell whose top-left is "cell": "capsule"
 * is the box its capsule fills, without a selected capsule's outset. */
static void gridview_label_layout(const wuss_gridview_t *gv,
                                  bmfont_t              *font,
                                  const char            *label,
                                  point_t                cell,
                                  char                  *buf,
                                  int                   *len,
                                  box_t                 *capsule)
{
  int            height, end_w, avail, split, capsule_w;
  bmfont_width_t w, ellipsis_w, target;
  point_t        at;

  bmfont_get_info(font, NULL, &height, NULL, NULL);

  /* the capsule's round ends are each half the font height wide */
  end_w = height / 2;
  if (gv->mode == wuss_GRIDVIEW_LARGE)
    avail = gv->cell.w - 2 * gv->pad_x - 2 * end_w;
  else
    avail = gv->cell.w - 2 * gv->pad_x - gridview_small_glyph_space(gv) -
            gridview_info_space(gv) - 2 * end_w;

  *len = (int) strlen(label);
  if (*len > GRIDVIEW_LABEL_BUF)
    *len = GRIDVIEW_LABEL_BUF;
  wuss__text_measure(font, label, *len, INT_MAX, NULL, &w);
  if ((int) w > avail)
  {
    wuss__text_measure(font, GRIDVIEW_ELLIPSIS,
                      (int) strlen(GRIDVIEW_ELLIPSIS), INT_MAX, NULL,
                      &ellipsis_w);
    target = (bmfont_width_t) MAX(avail - (int) ellipsis_w, 0);
    wuss__text_measure(font, label, *len, target, &split, &w);
    if (split > GRIDVIEW_LABEL_BUF + 1 - (int) sizeof(GRIDVIEW_ELLIPSIS))
      split = GRIDVIEW_LABEL_BUF + 1 - (int) sizeof(GRIDVIEW_ELLIPSIS);
    memcpy(buf, label, (size_t) split);
    memcpy(buf + split, GRIDVIEW_ELLIPSIS, sizeof(GRIDVIEW_ELLIPSIS) - 1);
    *len = split + (int) sizeof(GRIDVIEW_ELLIPSIS) - 1;
    wuss__text_measure(font, buf, *len, INT_MAX, NULL, &w);
  }
  else
  {
    memcpy(buf, label, (size_t) *len);
  }

  capsule_w = (int) w + 2 * end_w;
  if (gv->mode == wuss_GRIDVIEW_LARGE)
    at = POINT(cell.x + (gv->cell.w - capsule_w) / 2,
               cell.y + gv->cell.h - gv->pad_y - height);
  else
    at = POINT(cell.x + gv->pad_x + gridview_small_glyph_space(gv),
               cell.y + (gv->cell.h - height) / 2);
  *capsule = (box_t) BOX_POS_SIZE(at.x, at.y, capsule_w, height);
}

/* Non-zero if document box "box" meets item "index"'s hit area: its glyph
 * and label as drawn, the label reaching the cell's right in
 * wuss_GRIDVIEW_FULL to take in the info columns. A custom draw callback's
 * cell is all hit area, as the gadget cannot see what it draws. Presses and
 * bands elsewhere in a cell fall through to the background. */
static int gridview_item_touches(wuss_gridview_t *gv,
                                 int              index,
                                 const box_t     *box)
{
  box_t                cell, part;
  wuss_gridview_item_t item;
  point_t              at;
  size2d_t             drawn;
  bmfont_t            *font;
  char                 buf[GRIDVIEW_LABEL_BUF];
  int                  len;

  cell = gridview_cell_box(gv, index);
  if (!box_intersects(box, &cell))
    return 0;
  if (gv->draw != NULL)
    return 1;

  gridview_get_item(gv, index, &item);
  if (item.glyph != NULL)
  {
    at   = gridview_glyph_at(gv, item.glyph, POINT(cell.x0, cell.y0), &drawn);
    part = (box_t) BOX_POS_SIZE(at.x, at.y, drawn.w, drawn.h);
    if (box_intersects(box, &part))
      return 1;
  }

  font = gv->window->task->wuss->fonts.fonts[wuss_FONT_SLOT_REGULAR];
  if (item.label == NULL || font == NULL)
    return 0;

  gridview_label_layout(gv, font, item.label, POINT(cell.x0, cell.y0), buf,
                        &len, &part);
  if (gv->mode == wuss_GRIDVIEW_FULL)
    part.x1 = cell.x1 - gv->pad_x;
  box_grow(&part, GRIDVIEW_CAPSULE_OUTSET);
  return box_intersects(box, &part);
}

/* Item whose hit area is under document point "p", or -1 if none. */
static int gridview_hit_item(wuss_gridview_t *gv, point_t p)
{
  box_t at;
  int   index;

  index = gridview_hit_test(gv, p);
  at    = (box_t) BOX_POS_SIZE(p.x, p.y, 1, 1);
  if (index >= 0 && !gridview_item_touches(gv, index, &at))
    return -1;
  return index;
}

/* Mark one cell dirty, leaving the rest of the window alone. */
static void gridview_invalidate_cell(wuss_gridview_t *gv, int index)
{
  box_t box;

  box = gridview_cell_box(gv, index);
  wuss_window_invalidate(gv->window, &box);
}

/* The pointer moved with an item pressed: past the drag threshold, offer the
 * item to the drag callback and, if it takes it, start a core drag of the
 * item's glyph (as redraw places it), or of the cell's ants with no glyph.
 * Hover moves also arrive here, so a press the pointer left the window
 * during (see wuss_EVENT_POINTER_EXIT) must already have been forgotten. */
static void gridview_drag_maybe(wuss_gridview_t *gv, point_t point)
{
  result_t             rc;
  wuss_t              *wuss;
  box_t                cell;
  wuss_gridview_item_t item;
  point_t              at;
  size2d_t             drawn;
  point_t              hotspot;
  int                  index;

  if (gv->press_index < 0)
    return;

  wuss = gv->window->task->wuss;
  if (!wuss_drag_past_threshold(wuss, gv->press_point, point))
    return;

  index           = gv->press_index;
  gv->press_index = -1;

  if (!gv->drag(gv, index, gv->opaque))
    return;

  cell = gridview_cell_box(gv, index);
  gridview_get_item(gv, index, &item);
  if (item.glyph != NULL)
  {
    /* the full-size glyph, held at the point pressed on the drawn one */
    at      = gridview_glyph_at(gv, item.glyph, POINT(cell.x0, cell.y0),
                                &drawn);
    hotspot = POINT((gv->press_point.x - at.x) * item.glyph->size.w / drawn.w,
                    (gv->press_point.y - at.y) * item.glyph->size.h / drawn.h);
    rc = wuss_drag_start_bitmap(gv->window, item.glyph, hotspot);
  }
  else
  {
    hotspot = POINT(gv->press_point.x - cell.x0,
                    gv->press_point.y - cell.y0);
    rc = wuss_drag_start(gv->window, gv->cell, hotspot);
  }
  if (rc == result_OK)
  {
    wuss->drag.button = gv->press_button; /* as an icon drag does */
    gv->drag_index    = index;

    /* The selection is what moves, but an ADJUST press may have deselected the
     * item. In an ordered grid it then moves alone. Elsewhere the press proves
     * to be a drag, not a toggle, so the item rejoins the selection. */
    if (!bitvec_get(gv->selected, (bitvec_index_t) index) &&
        ((gv->flags & gridview_FLAG_ORDERED) ||
         ((gv->flags & gridview_FLAG_SELECTABLE) &&
          (gv->press_button & wuss_BUTTON_ADJUST))))
    {
      if (gv->flags & gridview_FLAG_ORDERED)
        gridview_clear_selected(gv);
      (void) bitvec_set(gv->selected, (bitvec_index_t) index);
      gridview_invalidate_cell(gv, index);
    }
  }
}

/* The insertion marker's box for a drag of drag_index released at the
 * pointer, empty if the drop would move nothing. The marker runs along the
 * edge of the cell under the pointer that the selection would land at: across
 * it in one column, else down its side. */
static box_t gridview_marker_box(const wuss_gridview_t *gv)
{
  wuss_t *wuss;
  box_t   box;
  int     at;
  int     after;
  int     edge;

  box  = (box_t) BOX_POS_SIZE(0, 0, 0, 0);
  wuss = gv->window->task->wuss;
  if (wuss__window_at(wuss, wuss->pointer) != gv->window)
    return box;

  at = wuss_gridview_insertion(gv, gv->drag_index,
                               wuss__screen_to_doc(gv->window,
                                                   wuss->pointer));
  if (at < 0)
    return box;

  /* centred on the edge, but held inside the document */
  after = at > gv->drag_index;
  box   = gridview_cell_box(gv, after ? at - 1 : at);
  if (gv->columns == 1)
  {
    edge   = after ? box.y1 : box.y0;
    box.y0 = CLAMP(edge - GRIDVIEW_MARKER_REACH, 0,
                   gv->doc.h - GRIDVIEW_MARKER_THICK);
    box.y1 = box.y0 + GRIDVIEW_MARKER_THICK;
  }
  else
  {
    edge   = after ? box.x1 : box.x0;
    box.x0 = CLAMP(edge - GRIDVIEW_MARKER_REACH, 0,
                   gv->doc.w - GRIDVIEW_MARKER_THICK);
    box.x1 = box.x0 + GRIDVIEW_MARKER_THICK;
  }

  return box;
}

/* Once a frame: move the insertion marker to suit the pointer, or remove it
 * once the drag is over. A core drag sends its window no moves, so the
 * pointer is polled. */
static void gridview_marker_tick(wuss_gridview_t *gv)
{
  box_t marker;

  if (gv->drag_index < 0)
    return;

  if (gv->window->task->wuss->drag.window != gv->window)
    gv->drag_index = -1;

  marker = (box_t) BOX_POS_SIZE(0, 0, 0, 0);
  if ((gv->flags & gridview_FLAG_ORDERED) && gv->drag_index >= 0)
    marker = gridview_marker_box(gv);
  if (box_equal(&marker, &gv->marker))
    return;

  if (!box_is_empty(&gv->marker))
    wuss_window_invalidate(gv->window, &gv->marker);
  gv->marker = marker;
  if (!box_is_empty(&gv->marker))
    wuss_window_invalidate(gv->window, &gv->marker);
}

/* Draw the insertion marker over the cells: an I-beam, a line with a bar
 * across each end. A drop redraws the grid before the next tick, so a marker
 * whose drag has ended is left out. */
static void gridview_marker_draw(const wuss_gridview_t *gv,
                                 const wuss_event_t    *event)
{
  wuss_t *wuss;
  box_t   box;
  box_t   parts[3]; /* line, then end bars */

  wuss = gv->window->task->wuss;
  if (box_is_empty(&gv->marker) || wuss->drag.window != gv->window)
    return;

  wuss__icon_box_to_screen(event->data.redraw.bounds,
                           event->data.redraw.scroll, &gv->marker, &box);
  parts[0] = parts[1] = parts[2] = box;
  if (gv->columns == 1)
  {
    parts[0].y0 += GRIDVIEW_MARKER_REACH;
    parts[0].y1  = parts[0].y0 + 1;
    parts[1].x1  = box.x0 + 1;
    parts[2].x0  = box.x1 - 1;
  }
  else
  {
    parts[0].x0 += GRIDVIEW_MARKER_REACH;
    parts[0].x1  = parts[0].x0 + 1;
    parts[1].y1  = box.y0 + 1;
    parts[2].y0  = box.y1 - 1;
  }
  screen_fill_rects(event->data.redraw.scr, parts, NELEMS(parts),
                    wuss->palette[wuss->button.fg]);
}

/* Deselect everything, dirtying only the cells that were selected. */
static void gridview_clear_selected(wuss_gridview_t *gv)
{
  int i;

  for (i = bitvec_next(gv->selected, -1); i >= 0;
       i = bitvec_next(gv->selected, i))
    gridview_invalidate_cell(gv, i);

  bitvec_clear_all(gv->selected);
  gv->menu_index = -1;
}

/* A SHIFT click on item "index": act on every item from the cursor to it.
 * SELECT selects only those. ADJUST toggles "index" and gives the others its
 * new state, leaving items outside the range alone. The cursor stays put, so
 * a further SHIFT click measures from the same item. */
static void gridview_click_range(wuss_gridview_t *gv,
                                 int              index,
                                 wuss_button_t    button)
{
  int select, first, last, i;

  if (gv->cursor < 0 || gv->cursor >= gv->count)
    gv->cursor = index;

  select = 1;
  if (button & wuss_BUTTON_ADJUST)
    select = !bitvec_get(gv->selected, (bitvec_index_t) index);
  else
    gridview_clear_selected(gv);

  first = MIN(gv->cursor, index);
  last  = MAX(gv->cursor, index);
  for (i = first; i <= last; i++)
  {
    if (bitvec_get(gv->selected, (bitvec_index_t) i) == select)
      continue;

    (void) bitvec_toggle(gv->selected, (bitvec_index_t) i);
    gridview_invalidate_cell(gv, i);
  }
}

/* No pause zones: the band scrolls the grid only once past its edges. */
static const inset_t gridview_band_zones = INSET(0, 0, 0, 0);

/* The band is released: select every item whose hit area it touches. */
static void gridview_band_end(wuss_gridview_t *gv)
{
  int i;

  wuss_rubberband_end(&gv->band, gv->window);

  for (i = 0; i < gv->count; i++)
  {
    if (!bitvec_get(gv->selected, (bitvec_index_t) i) &&
        gridview_item_touches(gv, i, &gv->band.box))
    {
      (void) bitvec_set(gv->selected, (bitvec_index_t) i);
      gridview_invalidate_cell(gv, i);
      gv->cursor = i;
    }
  }
}

/* Scroll the window the least that brings cell "index" fully into view. */
static void gridview_scroll_to(wuss_gridview_t *gv, int index)
{
  box_t   cell;
  box_t   content;
  point_t scroll;
  int     h;

  cell = gridview_cell_box(gv, index);
  wuss_window_get_content_bounds(gv->window, &content);
  wuss_window_get_scroll(gv->window, &scroll);
  h = content.y1 - content.y0;

  if (cell.y0 < scroll.y)
    scroll.y = cell.y0;
  else if (cell.y1 > scroll.y + h)
    scroll.y = cell.y1 - h;
  else
    return;

  wuss_window_set_scroll(gv->window, scroll);
}

/* Return: activate the cursor item if selected, else the first selected one,
 * deselecting it first as a double-click does. Returns 1 if consumed. */
static int gridview_return(wuss_gridview_t *gv, result_t *out_result)
{
  int index;

  if (gv->activate == NULL)
    return 0;

  index = gv->cursor;
  if (index < 0 || index >= gv->count ||
      !bitvec_get(gv->selected, (bitvec_index_t) index))
    index = bitvec_next(gv->selected, -1);
  if (index < 0 || index >= gv->count)
    return 0;

  /* before the call: it may rescan or reorder the items */
  bitvec_clear(gv->selected, (bitvec_index_t) index);
  gridview_invalidate_cell(gv, index);

  *out_result = gv->activate(gv, index,
                             wuss_BUTTON_SELECT | wuss_BUTTON_DOUBLE,
                             gv->opaque);
  return 1;
}

/* An arrow key: select only the item beside the cursor, or the first selected
 * item (or item 0) if there is no cursor yet. Return activates. Returns 1 if
 * consumed. */
static int gridview_key(wuss_gridview_t *gv, int code, result_t *out_result)
{
  int index;

  if ((gv->flags & gridview_FLAG_SELECTABLE) == 0 || gv->count == 0 || gv->columns == 0)
    return 0;

  if (code == wuss_KEY_RETURN)
    return gridview_return(gv, out_result);

  if (code != wuss_KEY_LEFT && code != wuss_KEY_RIGHT &&
      code != wuss_KEY_UP && code != wuss_KEY_DOWN)
    return 0;

  index = gv->cursor;
  if (index < 0 || index >= gv->count)
  {
    index = bitvec_next(gv->selected, -1);
    if (index < 0 || index >= gv->count)
      index = 0;
  }
  else if (code == wuss_KEY_LEFT && index % gv->columns > 0)
  {
    index--;
  }
  else if (code == wuss_KEY_RIGHT && index % gv->columns < gv->columns - 1 &&
           index + 1 < gv->count)
  {
    index++;
  }
  else if (code == wuss_KEY_UP && index >= gv->columns)
  {
    index -= gv->columns;
  }
  else if (code == wuss_KEY_DOWN &&
           index / gv->columns < (gv->count - 1) / gv->columns)
  {
    /* into a short last row: the last item */
    index = MIN(index + gv->columns, gv->count - 1);
  }

  wuss_gridview_select(gv, index);
  return 1;
}

/* ----------------------------------------------------------------------- */

/* draw item index; returns the draw callback's result */
static result_t gridview_draw_cell(wuss_gridview_t    *gv,
                                   const wuss_event_t *event,
                                   int                 index)
{
  result_t             rc;
  wuss_t              *wuss;
  screen_t            *scr;
  bmfont_t            *font;
  wuss_gridview_item_t item;
  box_t                doc_box, screen_box, clipped_clip;
  screen_t             clipped;
  colour_t             fg, bg, cell_fg, cell_bg;
  point_t              at, pos;
  size2d_t             drawn;
  int                  ascent, height, end_w, info_x, j, len;
  char                 buf[GRIDVIEW_LABEL_BUF];
  box_t                capsule;

  wuss = gv->window->task->wuss;
  scr  = event->data.redraw.scr;
  font = wuss->fonts.fonts[wuss_FONT_SLOT_REGULAR];

  doc_box = gridview_cell_box(gv, index);
  wuss__icon_box_to_screen(event->data.redraw.bounds,
                          event->data.redraw.scroll, &doc_box, &screen_box);
  if (box_intersection(&scr->clip, &screen_box, &clipped_clip))
    return result_OK;
  if (gv->draw != NULL)
  {
    box_t saved;

    saved    = scr->clip;
    scr->clip = clipped_clip;
    rc = gv->draw(gv, event, index, &screen_box, gv->opaque);
    scr->clip = saved;
    return rc;
  }

  clipped      = *scr;
  clipped.clip = clipped_clip;

  gridview_get_item(gv, index, &item);

  cell_fg = wuss->palette[wuss->button.fg];
  cell_bg = wuss_gridview_is_selected(gv, index)
          ? wuss->palette[wuss->accent]
          : wuss->palette[wuss->body.window];
  if (wuss_gridview_is_selected(gv, index))
    wuss__fill_colour(wuss, &clipped, &screen_box, cell_bg,
                      gridview_origin(event));
  else
    wuss__fill_window_body(wuss, &clipped, &screen_box,
                           gridview_origin(event));

  /* a selected label is drawn inverted in its capsule */
  fg = cell_fg;
  bg = cell_bg;
  if (wuss_gridview_is_selected(gv, index))
  {
    fg = cell_bg;
    bg = cell_fg;
  }

  if (item.glyph != NULL)
  {
    at = gridview_glyph_at(gv, item.glyph,
                           POINT(screen_box.x0, screen_box.y0), &drawn);
    if (gv->mode == wuss_GRIDVIEW_LARGE)
    {
      screen_copy_bitmap(&clipped, at.x, at.y, item.glyph);
    }
    else
    {
      const bitmap_t *small;

      small = gridview_small_glyph(gv, item.glyph);
      if (small != NULL)
      {
        screen_copy_bitmap(&clipped, at.x, at.y, small);
      }
      else
      {
        static const screen_scale_t half = { 1, 1, 2, 2 };

        box_t dst;

        /* fails for a compressed glyph, which is then left out */
        dst = (box_t) BOX_POS_SIZE(at.x, at.y, drawn.w, drawn.h);
        (void) screen_copy_bitmap_scaled(&clipped, &dst, item.glyph, &half);
      }
    }
  }

  if (font == NULL)
    return result_OK;

  bmfont_get_info(font, NULL, &height, &ascent, NULL);

  /* the label sits in a capsule whose round ends are each half the font
   * height wide */
  end_w = height / 2;

  if (gv->mode == wuss_GRIDVIEW_FULL)
  {
    /* info columns, anchored to the cell's right, uninverted */
    info_x = screen_box.x1 - gv->pad_x - gridview_info_space(gv);
    for (j = 0; j < wuss_GRIDVIEW_MAX_INFO; j++)
    {
      if (gv->info_w[j] == 0)
        continue;

      info_x += gv->pad_x;
      if (item.info[j] != NULL && item.info[j][0] != '\0')
      {
        pos.x = info_x;
        pos.y = screen_box.y0 + (gv->cell.h - height) / 2 + ascent;
        (void) wuss__text_draw_str(wuss, font, &clipped, item.info[j],
                                   cell_fg, cell_bg, &pos, NULL);
      }
      info_x += gv->info_w[j];
    }
  }

  if (item.label != NULL)
  {
    gridview_label_layout(gv, font, item.label,
                          POINT(screen_box.x0, screen_box.y0), buf, &len,
                          &capsule);
    if (wuss_gridview_is_selected(gv, index))
      screen_fill_rounded_rect(&clipped,
                               capsule.x0 - GRIDVIEW_CAPSULE_OUTSET,
                               capsule.y0 - GRIDVIEW_CAPSULE_OUTSET,
                               SIZE2D(capsule.x1 - capsule.x0 +
                                      2 * GRIDVIEW_CAPSULE_OUTSET,
                                      height + 2 * GRIDVIEW_CAPSULE_OUTSET),
                               end_w -1, bg);

    pos.x = capsule.x0 + end_w;
    pos.y = capsule.y0 + ascent;
    wuss__text_draw(wuss, font, &clipped, buf, len, fg, bg, &pos, NULL);
  }

  return result_OK;
}

/* Undoes the selection a MENU click made, unless the menu's action changed
 * it. */
static void gridview_menu_undo(wuss_gridview_t *gv)
{
  if (gv->menu_index >= 0 && bitvec_count(gv->selected) == 1 &&
      bitvec_get(gv->selected, (bitvec_index_t) gv->menu_index))
    gridview_clear_selected(gv);

  gv->menu_index  = -1;
  gv->flags &= ~gridview_FLAG_MENU_CLOSED;
}

/* ----------------------------------------------------------------------- */

int wuss_gridview_handle_event(wuss_gridview_t    *gv,
                               const wuss_event_t *event,
                               result_t           *out_result)
{
  int index, i, first, last;

  *out_result = result_OK;

  if ((gv->flags & gridview_FLAG_MENU_CLOSED) && event->kind != wuss_EVENT_MENU_CLOSED)
    gridview_menu_undo(gv);

  switch (event->kind)
  {
  case wuss_EVENT_OPEN:
    gridview_reflow(gv);
    return 0; /* other listeners may care about OPEN too */

  case wuss_EVENT_PALETTE:
  case wuss_EVENT_RELAYOUT:
    wuss_gridview_remeasure(gv);
    return 0;

  case wuss_EVENT_REDRAW:
  {
    result_t rc;
    wuss_t  *wuss;
    box_t    content;
    int      clip_y0, clip_y1;

    wuss    = gv->window->task->wuss;
    content = *event->data.redraw.content;
    if (gv->flags & gridview_FLAG_HAS_BG)
      wuss__fill_colour(wuss, event->data.redraw.scr, &content, gv->bg,
                        gridview_origin(event));
    else
      wuss__fill_window_body(wuss, event->data.redraw.scr, &content,
                             gridview_origin(event));

    /* only the rows the clip reaches */
    clip_y0 = MAX(event->data.redraw.scr->clip.y0, content.y0);
    clip_y1 = MIN(event->data.redraw.scr->clip.y1, content.y1);
    if (clip_y1 <= clip_y0)
      return 1; /* empty clip: nothing to draw */

    first = (clip_y0 - event->data.redraw.bounds->y0 +
             event->data.redraw.scroll.y - gv->inset) / gv->cell.h;
    last  = (clip_y1 - event->data.redraw.bounds->y0 +
             event->data.redraw.scroll.y - gv->inset) / gv->cell.h;
    first = MAX(first, 0) * gv->columns;
    last  = MIN((last + 1) * gv->columns, gv->count);
    /* draw every cell, keeping the first failure */
    for (i = first; i < last; i++)
    {
      rc = gridview_draw_cell(gv, event, i);
      if (*out_result == result_OK)
        *out_result = rc;
    }
    gridview_marker_draw(gv, event);
    wuss_rubberband_draw(&gv->band, event, wuss->palette[wuss->button.fg]);
    return 1;
  }

  case wuss_EVENT_IDLE:
    gridview_marker_tick(gv);
    return 0;

  case wuss_EVENT_MOUSE:
    if (event->data.mouse.action == wuss_MOUSE_MOVE)
    {
      if (gv->band.active)
      {
        wuss_rubberband_to(&gv->band, gv->window, event->data.mouse.point);
        return 1;
      }
      gridview_drag_maybe(gv, event->data.mouse.point);
      return 0;
    }

    if (event->data.mouse.action == wuss_MOUSE_UP)
    {
      gv->press_index = -1;
      if (!gv->band.active)
        return 0;
      gridview_band_end(gv);
      return 1;
    }

    if (event->data.mouse.action != wuss_MOUSE_DOWN)
      return 0;

    gv->press_index = -1;
    wuss_rubberband_end(&gv->band, gv->window);

    if (event->data.mouse.button & wuss_BUTTON_MENU)
    {
      /* a MENU click over an unselected item, with nothing selected, selects
       * it until the menu closes; otherwise it leaves the selection alone */
      index = gridview_hit_item(gv, event->data.mouse.point);
      if ((gv->flags & gridview_FLAG_SELECTABLE) && index >= 0 && bitvec_count(gv->selected) == 0)
      {
        (void) bitvec_set(gv->selected, (bitvec_index_t) index);
        gv->menu_index = index;
        gridview_invalidate_cell(gv, index);
      }
      return 0;
    }

    if (!(event->data.mouse.button & WUSS_BUTTON_CLICK))
      return 0;

    index = gridview_hit_item(gv, event->data.mouse.point);

    if (index < 0)
    {
      /* a press on the background, a cell's padding included, starts a
       * rubber band; SELECT clears the selection first, ADJUST adds to it */
      if ((gv->flags & gridview_FLAG_SELECTABLE) == 0)
        return 0;
      if (event->data.mouse.button & wuss_BUTTON_SELECT)
        gridview_clear_selected(gv);
      wuss_rubberband_start(&gv->band, gv->window, event->data.mouse.point);
      /* scroll at once when the band is dragged past the top or bottom; the
       * cells reflow to the width, so never sideways */
      (void) wuss_autoscroll_start(gv->window, wuss_AUTOSCROLL_VERTICAL,
                                   &gridview_band_zones, 0);
      return 1;
    }

    if (gv->drag != NULL)
    {
      gv->press_index = index;
      gv->press_point  = event->data.mouse.point;
      gv->press_button = event->data.mouse.button;
    }

    if ((gv->flags & gridview_FLAG_SELECTABLE) == 0)
    {
      /* no selection state to change */
    }
    else if ((gv->flags & gridview_FLAG_RANGES) &&
             (gv->window->task->wuss->modifiers & wuss_KEY_MOD_SHIFT))
    {
      gridview_click_range(gv, index, event->data.mouse.button);
    }
    else if (event->data.mouse.button & wuss_BUTTON_ADJUST)
    {
      gv->cursor = index;
      (void) bitvec_toggle(gv->selected, (bitvec_index_t) index);
      gridview_invalidate_cell(gv, index);
    }
    else if (event->data.mouse.button & wuss_BUTTON_SELECT)
    {
      gv->cursor = index;
      /* a SELECT on an item already selected leaves the selection alone, so
       * all of it can still be dragged */
      if (!bitvec_get(gv->selected, (bitvec_index_t) index))
      {
        gridview_clear_selected(gv);
        (void) bitvec_set(gv->selected, (bitvec_index_t) index);
        gridview_invalidate_cell(gv, index);
      }
    }

    if ((event->data.mouse.button & wuss_BUTTON_DOUBLE) &&
        gv->activate != NULL)
    {
      /* before the call: it may rescan or reorder the items */
      if (bitvec_get(gv->selected, (bitvec_index_t) index))
      {
        bitvec_clear(gv->selected, (bitvec_index_t) index);
        gridview_invalidate_cell(gv, index);
      }

      *out_result = gv->activate(gv, index, event->data.mouse.button,
                                 gv->opaque);
    }

    return 1;

  case wuss_EVENT_MENU_CLOSED:
    /* a pick is closed before its wuss_EVENT_MENU_SELECT is delivered, and
     * the task's action needs the selection: undo at the next event */
    if (event->data.menu_closed.picked)
      gv->flags |= gridview_FLAG_MENU_CLOSED;
    else
      gridview_menu_undo(gv);
    return 0;

  case wuss_EVENT_POINTER_EXIT:
    /* no button state reaches a hover move, so a press the pointer leaves the
     * window during must end here or the next hover would start a drag */
    gv->press_index = -1;
    return 0;

  case wuss_EVENT_KEY:
    if (event->data.key.modifiers & (wuss_KEY_MOD_CTRL | wuss_KEY_MOD_ALT))
      return 0; /* leave chords to shortcuts */
    return gridview_key(gv, event->data.key.code, out_result);

  default:
    return 0;
  }
}

/* ----------------------------------------------------------------------- */

int wuss_gridview_is_selected(const wuss_gridview_t *gv, int index)
{
  return bitvec_get(gv->selected, (bitvec_index_t) index);
}

void wuss_gridview_clear_selection(wuss_gridview_t *gv)
{
  if (bitvec_count(gv->selected) == 0)
    return;

  gridview_clear_selected(gv);
}

void wuss_gridview_keep_menu_selection(wuss_gridview_t *gv)
{
  gv->menu_index  = -1;
  gv->flags &= ~gridview_FLAG_MENU_CLOSED;
}

void wuss_gridview_select_all(wuss_gridview_t *gv)
{
  int i;

  /* bitvec_set_all would also set the spare bits past count */
  for (i = 0; i < gv->count; i++)
  {
    if (bitvec_get(gv->selected, (bitvec_index_t) i))
      continue;

    (void) bitvec_set(gv->selected, (bitvec_index_t) i);
    gridview_invalidate_cell(gv, i);
  }
}

void wuss_gridview_select(wuss_gridview_t *gv, int index)
{
  if (index < 0 || index >= gv->count)
    return;

  gridview_clear_selected(gv);
  (void) bitvec_set(gv->selected, (bitvec_index_t) index);
  gridview_invalidate_cell(gv, index);
  gv->cursor = index;
  gridview_scroll_to(gv, index);
}

void wuss_gridview_select_range(wuss_gridview_t *gv, int first, int count)
{
  int i;

  if (count <= 0 || first < 0 || first >= gv->count)
    return;

  wuss_gridview_select(gv, first);
  for (i = first + 1; i < first + count && i < gv->count; i++)
  {
    (void) bitvec_set(gv->selected, (bitvec_index_t) i);
    gridview_invalidate_cell(gv, i);
  }
}

int wuss_gridview_selected_count(const wuss_gridview_t *gv)
{
  return (int) bitvec_count(gv->selected);
}

result_t wuss_gridview_set_count(wuss_gridview_t *gv, int count)
{
  bitvec_t *fresh;
  int       i;

  if (count < 0)
    return result_BAD_ARG;

  fresh = bitvec_create(&gv->alloc, (unsigned int) count);
  if (fresh == NULL)
  {
    wuss_oom(gv->window->task->wuss); /* callers drop the result */
    return result_OOM;
  }

  for (i = 0; i < count && i < gv->count; i++)
    if (bitvec_get(gv->selected, (bitvec_index_t) i))
      (void) bitvec_set(fresh, (bitvec_index_t) i);

  bitvec_destroy(gv->selected);
  gv->selected = fresh;
  gv->count    = count;

  /* the items behind the count may differ too (a directory rescan, say), so
   * their widest label is measured afresh.
   * ponytail: a text measure per item on every call (~78ms for 100k items in
   * the debug ASan build); add an items-unchanged flag if a large list calls
   * this often */
  if ((gv->flags & gridview_FLAG_FIXED_CELL) == 0)
  {
    gridview_measure_items(gv);
    gv->cell = gridview_cell_size(gv);
  }

  gridview_reflow(gv);
  wuss_window_invalidate_visible(gv->window);
  return result_OK;
}

void wuss_gridview_get_cell_size(const wuss_gridview_t *gv, size2d_t *cell)
{
  *cell = gv->cell;
}

void wuss_gridview_remeasure(wuss_gridview_t *gv)
{
  wuss_t *wuss;

  wuss = gv->window->task->wuss;

  /* the pool's glyphs may have been converted for a new screen format */
  gridview_free_smalls(gv);

  /* label widths only change with the font, so skip the item walk when the
   * font and its height are as they were when last measured */
  if (wuss->fonts.fonts[wuss_FONT_SLOT_REGULAR] != gv->measured_font ||
      wuss__fontset_height(&wuss->fonts, wuss_FONT_SLOT_REGULAR) !=
      gv->measured_height)
    gridview_measure_items(gv);
  if ((gv->flags & gridview_FLAG_FIXED_CELL) == 0)
    gv->cell = gridview_cell_size(gv);
  gridview_reflow(gv);
  wuss_window_invalidate_visible(gv->window);
}

void wuss_gridview_set_cell_size(wuss_gridview_t *gv, size2d_t cell)
{
  gv->cell       = SIZE2D(MAX(cell.w, 1), MAX(cell.h, 1));
  gv->flags |= gridview_FLAG_FIXED_CELL;

  gridview_reflow(gv);
  wuss_window_invalidate_visible(gv->window);
}

void wuss_gridview_set_empty_glyph_height(wuss_gridview_t *gv, int height)
{
  gv->empty_h = MAX(height, 0);

  gridview_measure_items(gv);
  if ((gv->flags & gridview_FLAG_FIXED_CELL) == 0)
    gv->cell = gridview_cell_size(gv);
  gridview_reflow(gv);
  wuss_window_invalidate_visible(gv->window);
}

void wuss_gridview_set_mode(wuss_gridview_t *gv, wuss_gridview_mode_t mode)
{
  if (mode == gv->mode)
    return;

  gv->mode = mode;

  /* the info columns are measured only in wuss_GRIDVIEW_FULL */
  gridview_measure_items(gv);
  if ((gv->flags & gridview_FLAG_FIXED_CELL) == 0)
    gv->cell = gridview_cell_size(gv);
  gridview_reflow(gv);
  wuss_window_invalidate_visible(gv->window);
}

wuss_gridview_mode_t wuss_gridview_get_mode(const wuss_gridview_t *gv)
{
  return gv->mode;
}

void wuss_gridview_set_background(wuss_gridview_t *gv, colour_t colour)
{
  gv->bg     = colour;
  gv->flags |= gridview_FLAG_HAS_BG;

  wuss_window_invalidate_visible(gv->window);
}

void wuss_gridview_set_layout(wuss_gridview_t *gv,
                              int              max_columns,
                              int              pow2,
                              int              inset)
{
  gv->max_columns = MAX(max_columns, 0);
  gv->inset       = MAX(inset, 0);
  if (pow2)
    gv->flags |= gridview_FLAG_POW2;
  else
    gv->flags &= ~gridview_FLAG_POW2;

  gridview_reflow(gv);
  wuss_window_invalidate_visible(gv->window);
}

void wuss_gridview_set_min_width(wuss_gridview_t *gv, int width)
{
  gv->min_w = MAX(width, 0);

  gridview_reflow(gv);
  wuss_window_invalidate_visible(gv->window);
}

void wuss_gridview_set_padding(wuss_gridview_t *gv,
                               int              pad_x,
                               int              pad_y,
                               int              spacing)
{
  gv->pad_x   = MAX(pad_x, 0);
  gv->pad_y   = MAX(pad_y, 0);
  gv->spacing = MAX(spacing, 0);

  /* items and font are unchanged, so the cached measurements still hold */
  if ((gv->flags & gridview_FLAG_FIXED_CELL) == 0)
    gv->cell = gridview_cell_size(gv);
  gridview_reflow(gv);
  wuss_window_invalidate_visible(gv->window);
}

void wuss_gridview_set_drag(wuss_gridview_t         *gv,
                            wuss_gridview_drag_fn_t *drag)
{
  gv->drag        = drag;
  gv->press_index = -1;
}

void wuss_gridview_set_ordered(wuss_gridview_t *gv, int ordered)
{
  if (ordered)
    gv->flags |= gridview_FLAG_ORDERED;
  else
    gv->flags &= ~gridview_FLAG_ORDERED;
}

void wuss_gridview_set_ranges(wuss_gridview_t *gv, int ranges)
{
  if (ranges)
    gv->flags |= gridview_FLAG_RANGES;
  else
    gv->flags &= ~gridview_FLAG_RANGES;
}

void wuss_gridview_set_draw(wuss_gridview_t         *gv,
                            wuss_gridview_draw_fn_t *draw,
                            int                      selectable)
{
  gv->draw = draw;
  if (selectable)
    gv->flags |= gridview_FLAG_SELECTABLE;
  else
    gv->flags &= ~gridview_FLAG_SELECTABLE;

  wuss_window_invalidate_visible(gv->window);
}

int wuss_gridview_get_columns(const wuss_gridview_t *gv)
{
  return gv->columns;
}

void wuss_gridview_cell_box(const wuss_gridview_t *gv, int index, box_t *box)
{
  *box = gridview_cell_box(gv, index);
}

int wuss_gridview_width_for_columns(const wuss_gridview_t *gv, int columns)
{
  return gridview_width_for_columns(gv, MAX(columns, 1));
}

size2d_t wuss_gridview_natural_size(const wuss_gridview_t *gv,
                                    int                    columns,
                                    int                    max_rows)
{
  int rows;

  columns = gridview_column_cap(gv, columns);
  rows    = DIVIDE_ROUNDING_UP(gv->count, columns);
  rows    = MIN(MAX(rows, 1), MAX(max_rows, 1));
  return SIZE2D(MAX(gridview_width_for_columns(gv, columns),
                    gridview_min_size(gv).w),
                rows * gv->cell.h + 2 * gv->inset);
}

int wuss_gridview_hit_test(const wuss_gridview_t *gv, point_t point)
{
  return gridview_hit_test(gv, point);
}

int wuss_gridview_insertion(const wuss_gridview_t *gv,
                            int                    index,
                            point_t                point)
{
  int target;

  target = gridview_hit_test(gv, point);
  if (target < 0 || target == index || bitvec_count(gv->selected) == 0 ||
      bitvec_get(gv->selected, (bitvec_index_t) target))
    return -1;

  return (target > index) ? target + 1 : target;
}

result_t wuss_gridview_window_create(wuss_task_t                 *task,
                                     const wuss_place_t          *place,
                                     const char                  *title,
                                     int                          count,
                                     wuss_gridview_item_fn_t     *item_fn,
                                     int                          label_chars,
                                     wuss_gridview_activate_fn_t *activate,
                                     void                        *opaque,
                                     wuss_window_flags_t          omit,
                                     wuss_gridview_t            **out,
                                     wuss_window_t              **window)
{
  static const wuss_place_t spare = { wuss_PLACE_SPARE, wuss_ALIGN_CENTRE,
                                       NULL, { 0, 0 }, { 0, 0, 0, 0 } };

  result_t       rc;
  wuss_window_t *win;

  if (out == NULL || window == NULL)
    return result_NULL_ARG;

  if (place == NULL)
    place = &spare;

  /* No horizontal scrollbar: the grid reflows to the width instead. */
  rc = wuss_window_create_at(task, place, SIZE2D(320, 240), title,
                             (wuss_WINDOW_DEFAULT & ~(wuss_WINDOW_HSCROLL | omit)) |
                             wuss_WINDOW_FOCUSABLE,
                             wuss_NO_BACKDROP, SIZE2D(320, 240),
                             SIZE2D(0, 0), &win);
  if (rc != result_OK)
    return rc;

  rc = wuss_gridview_create(win, count, item_fn, label_chars, activate, opaque,
                            out);
  if (rc != result_OK)
  {
    wuss_window_destroy(win);
    return rc;
  }

  *window = win;
  return result_OK;
}

void wuss_gridview_fit_window(wuss_gridview_t    *gv,
                              int                 columns,
                              int                 max_rows,
                              const wuss_place_t *place)
{
  box_t    content;
  int      cols;
  size2d_t size;

  /* placed afterwards anyway: start at the origin so the cap below leaves
   * the whole screen to grow into */
  if (place != NULL)
    wuss_window_move(gv->window, POINT(0, 0));

  (void) wuss_window_resize(gv->window,
                            wuss_gridview_natural_size(gv, columns, max_rows));

  /* The resize is capped to the screen from the window's top-left, so it may
   * have stopped part way across a column: drop to the columns that fit. */
  wuss_window_get_content_bounds(gv->window, &content);
  cols = (content.x1 - content.x0) / gv->cell.w;
  if (cols < gridview_column_cap(gv, columns))
  {
    size = wuss_gridview_natural_size(gv, MAX(cols, 1), max_rows);
    (void) wuss_window_resize(gv->window, size);
  }

  if (place != NULL)
    (void) wuss_window_place(gv->window, place);
}
