/* wuss/tasks/painting/painting-doc.c -- paint canvas, drawing and undo */

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#ifdef FORTIFY
#include "fortify/fortify.h"
#endif

#include "base/debug.h"
#include "base/utils.h"
#include "framebuf/colour.h"
#include "framebuf/composite.h"
#include "framebuf/effects.h"
#include "framebuf/palettes.h"
#include "framebuf/pixelfmt.h"
#include "framebuf/screen.h"
#include "geom/region.h"

#include "painting-doc.h"

/* ----------------------------------------------------------------------- */

/* a step's layer for one holding the mask rather than a layer */
#define STEP_MASK (-2)

/* an undo step: RLE-compressed copies of one layer, of them all or of the
 * mask */
typedef struct step
{
  paintingdoc_layer_t *layers;
  int                  n;     /* layers held: for STEP_MASK, 0 if no mask */
  int                  layer; /* the one layer held, -1 for every layer or
                               * STEP_MASK */
  int                  cur;   /* the current layer when taken */
}
step_t;

struct paintingdoc
{
  /* the layers, bottom first, and the current one */
  paintingdoc_layer_t layers[PAINTINGDOC_LAYERS_MAX];
  int                 nlayers;
  int                 cur;
  /* the id the next new layer gets */
  int                 nextid;
  /* entries in outline, below; here to pack with the ints above */
  int                 noutline;
  /* the current layer's bitmap, sharing its pixels, and a screen on it. every
   * drawing operation works on these */
  bitmap_t bm;
  screen_t scr;
  /* the visible layers composited, and the box of it out of date */
  bitmap_t flat;
  box_t    stale;
  /* the steps to undo, oldest first, and those undone, which a new
   * checkpoint drops */
  step_t   undo[PAINTINGDOC_UNDO_MAX];
  step_t   redo[PAINTINGDOC_UNDO_MAX];
  int      nundo;
  int      nredo;
  /* the selection, or NULL for none, and its boundary pixels for the ants.
   * pre is a raw copy of the canvas as of the last checkpoint, kept while
   * there is a selection so drawing outside it can be put back */
  region_t *sel;
  box_t    *outline;
  uint8_t  *pre;
  /* the soft selection: a y8 bitmap the canvas's size, 0 unselected to 255
   * selected, or base NULL for none, when sel alone is the selection. while
   * there is one, sel is its pixels at 128 and over, except during a mask
   * edit, which rebuilds sel as it ends */
  bitmap_t  mask;
  /* the selection as paintingdoc_lift found it, or NULL if not lifted. its
   * pixels are in pre */
  region_t *lifted;
  /* pasted pixels, or base NULL if none: while set they float, lifted
   * from here rather than pre, with their top left at origin as lifted. d
   * is how far the last place moved them */
  bitmap_t  floating;
  point_t   origin;
  point_t   d;
  /* changed since the last load or paintingdoc_set_saved */
  int       edited;
  /* paintingdoc_hold: 0 not held, 1 held, 2 held with its checkpoint taken */
  int       hold;
  /* paintingdoc_set_channels: the pixel bits drawing may change. while not ~0
   * pre is kept, as for a selection, to put the others back */
  uint32_t  channels;
  /* paintingdoc_set_depth: bits per pixel the colours are limited to */
  int       depth;
  /* paintingdoc_mask_edit: non-zero while drawing goes to the mask */
  int       maskedit;
  /* paintingdoc_set_oom: told when an operation runs out of memory */
  paintingdoc_oom_fn_t *oom;
  void                 *oom_opaque;
};

/* ----------------------------------------------------------------------- */

/* an operation ran out of memory, and carries on without what it lacked */
static void doc_oom(paintingdoc_t *doc, const char *what)
{
  logf_warning("painting: no memory %s", what);
  if (doc->oom != NULL)
    doc->oom(doc->oom_opaque);
}

void paintingdoc_set_oom(paintingdoc_t        *doc,
                         paintingdoc_oom_fn_t *fn,
                         void                 *opaque)
{
  doc->oom        = fn;
  doc->oom_opaque = opaque;
}

/* ----------------------------------------------------------------------- */

/* a bgra8888 bitmap of the given size and colour, with its own pixel store */
static result_t canvas_make(size2d_t size, colour_t colour, bitmap_t *bm)
{
  result_t rc;
  void    *pixels;

  pixels = malloc((size_t) size.w * (size_t) size.h * 4);
  if (pixels == NULL)
    return result_OOM;

  rc = bitmap_init(NULL, bm, size, pixelfmt_bgra8888, size.w * 4, NULL, pixels);
  if (rc != result_OK)
  {
    free(pixels);
    return rc;
  }

  bitmap_clear(bm, colour);

  return result_OK;
}

/* point bm and scr at the current layer, after it or its pixels change, or
 * scr at the mask during a mask edit. pre follows, so drawing clipped to the
 * selection puts back this layer's pixels outside it. callers end any lift
 * first: its pixels live in pre */
static void layer_sync(paintingdoc_t *doc)
{
  doc->bm = doc->layers[doc->cur].bm;
  screen_for_bitmap(&doc->scr, doc->maskedit ? &doc->mask : &doc->bm);

  if (doc->pre != NULL && doc->lifted == NULL)
    memcpy(doc->pre, doc->bm.base,
           (size_t) doc->bm.rowbytes * (size_t) doc->bm.size.h);
}

/* the canvas box */
static box_t canvas_box(const paintingdoc_t *doc)
{
  box_t box = BOX_POS_SIZE(0, 0, doc->bm.size.w, doc->bm.size.h);

  return box;
}

/* the canvas's bytes, per layer */
static size_t canvas_bytes(const paintingdoc_t *doc)
{
  return (size_t) doc->bm.rowbytes * (size_t) doc->bm.size.h;
}

/* row y of a bgra8888 bitmap */
static uint32_t *row_of(const bitmap_t *bm, int y)
{
  return (uint32_t *) ((uint8_t *) bm->base + (size_t) y * bm->rowbytes);
}

/* ----- colour depth ----- */

/* the colour of a limited depth nearest to px (bgra8888). Alpha under half
 * is transparent, else opaque. 8 bit is 3-3-2 rgb, 4 bit the Wimp 16 */
static uint32_t snap_pixel(int depth, uint32_t px)
{
  colour_t       wimp[palette_WIMP16__LENGTH];
  unsigned int   r, g, b;
  unsigned int   lum;
  pixelfmt_any_t n;

  if ((px >> 24) < 128)
    return 0;

  r   = (px >> 16) & 0xFF;
  g   = (px >> 8) & 0xFF;
  b   = px & 0xFF;
  lum = (r * 30 + g * 59 + b * 11) / 100;

  switch (depth)
  {
  case 1:
    lum = lum >= 128 ? 255 : 0;
    r = g = b = lum;
    break;

  case 2:
    lum = (lum * 3 + 127) / 255 * 85;
    r = g = b = lum;
    break;

  case 4:
    define_wimp16_palette(wimp);
    n = colour_to_pixel(wimp, palette_WIMP16__LENGTH, colour_rgb(r, g, b),
                        pixelfmt_p4);
    colour_get_rgb(&wimp[n], &r, &g, &b);
    break;

  case 8:
    r = (r * 7 + 127) / 255 * 255 / 7;
    g = (g * 7 + 127) / 255 * 255 / 7;
    b = (b * 3 + 127) / 255 * 255 / 3;
    break;

  default:
    return px;
  }

  return 0xFF000000u | (r << 16) | (g << 8) | b;
}

/* limit box of the current layer to the depth's colours */
static void snap_box(paintingdoc_t *doc, box_t box)
{
  box_t     canvas;
  uint32_t *row;
  int       x, y;

  canvas = canvas_box(doc);
  if (box_intersection(&box, &canvas, &box))
    return;

  for (y = box.y0; y < box.y1; y++)
  {
    row = row_of(&doc->bm, y);
    for (x = box.x0; x < box.x1; x++)
      row[x] = snap_pixel(doc->depth, row[x]);
  }
}

int paintingdoc_depth_palette(int bits, colour_t *out)
{
  int i;

  switch (bits)
  {
  case 1:
    out[0] = colour_rgb(0, 0, 0);
    out[1] = colour_rgb(255, 255, 255);
    return 2;

  case 2:
    for (i = 0; i < 4; i++)
      out[i] = colour_rgb(i * 85, i * 85, i * 85);
    return 4;

  case 4:
    define_wimp16_palette(out);
    return palette_WIMP16__LENGTH;

  default:
    return 0;
  }
}

void paintingdoc_set_depth(paintingdoc_t *doc, int bits)
{
  doc->depth = bits;
  if (bits < 32)
    snap_box(doc, canvas_box(doc));
}

/* ----------------------------------------------------------------------- */

/* note that box of the canvas changed, to recomposite it */
static void touch(paintingdoc_t *doc, box_t box)
{
  if (doc->depth != 0 && doc->depth < 32)
    snap_box(doc, box);
  doc->edited = 1;
  box_union(&doc->stale, &box, &doc->stale);
}

result_t paintingdoc_create(size2d_t size, paintingdoc_t **doc)
{
  return paintingdoc_create_filled(size, colour_rgb(255, 255, 255), doc);
}

result_t paintingdoc_create_filled(size2d_t        size,
                                   colour_t        colour,
                                   paintingdoc_t **doc)
{
  result_t       rc;
  paintingdoc_t *d;

  if (size.w <= 0 || size.h <= 0)
    return result_BAD_ARG;

  d = calloc(1, sizeof(*d));
  if (d == NULL)
    return result_OOM;

  rc = canvas_make(size, colour, &d->layers[0].bm);
  if (rc != result_OK)
  {
    free(d);
    return rc;
  }

  d->layers[0].id      = d->nextid++;
  d->layers[0].visible = 1;
  d->layers[0].opacity = 255;
  d->layers[0].locked  = 0;
  d->nlayers           = 1;
  d->stale             = (box_t) BOX_INIT;
  d->channels          = 0xFFFFFFFFu;
  layer_sync(d);

  *doc = d;
  return result_OK;
}

/* free n layers' pixels */
static void layers_free(paintingdoc_layer_t *layers, int n)
{
  int i;

  for (i = 0; i < n; i++)
    free(layers[i].bm.base);
}

/* drop every step of a stack */
static void steps_clear(step_t *steps, int *n)
{
  int i;

  for (i = 0; i < *n; i++)
  {
    layers_free(steps[i].layers, steps[i].n);
    free(steps[i].layers);
  }

  *n = 0;
}

/* drop every undo and redo step */
static void undo_clear(paintingdoc_t *doc)
{
  steps_clear(doc->undo, &doc->nundo);
  steps_clear(doc->redo, &doc->nredo);
}

void paintingdoc_destroy(paintingdoc_t *doc)
{
  if (doc == NULL)
    return;

  undo_clear(doc);
  paintingdoc_select_none(doc);
  layers_free(doc->layers, doc->nlayers);
  free(doc->flat.base);
  free(doc);
}

/* free the pixels and palette of a bitmap that bitmap_load made */
static void bitmap_discard(bitmap_t *bm)
{
  free(bm->base);
  free(bm->palette);
}

result_t paintingdoc_load(paintingdoc_t *doc, const char *path)
{
  result_t rc;
  bitmap_t src;
  bitmap_t next;
  screen_t scr;

  rc = bitmap_load(NULL, &src, path);
  if (rc != result_OK)
    return rc;

  /* blended over a fully transparent canvas, each pixel lands with its own
   * colour and alpha, a fully transparent one as 0 */
  rc = canvas_make(src.size, colour_rgba(0, 0, 0, 0), &next);
  if (rc == result_OK)
  {
    screen_for_bitmap(&scr, &next);
    rc = screen_copy_bitmap(&scr, 0, 0, &src);
    if (rc != result_OK)
      free(next.base);
  }

  bitmap_discard(&src);

  if (rc != result_OK)
    return rc;

  undo_clear(doc);
  paintingdoc_select_none(doc);
  layers_free(doc->layers, doc->nlayers);
  doc->layers[0].bm      = next;
  doc->layers[0].id      = doc->nextid++;
  doc->layers[0].visible = 1;
  doc->layers[0].opacity = 255;
  doc->layers[0].locked  = 0;
  doc->nlayers           = 1;
  doc->cur               = 0;
  layer_sync(doc);
  touch(doc, canvas_box(doc));
  doc->edited = 0;

  return result_OK;
}

int paintingdoc_is_edited(const paintingdoc_t *doc)
{
  return doc->edited;
}

void paintingdoc_set_saved(paintingdoc_t *doc)
{
  doc->edited = 0;
}

const bitmap_t *paintingdoc_bitmap(paintingdoc_t *doc)
{
  const paintingdoc_layer_t *l;
  box_t                      b;
  box_t                      canvas;
  void                      *pixels;
  int                        i;
  int                        x, y;
  uint32_t                  *out;
  const uint32_t            *in;

  /* one opaque layer is the image as it stands */
  l = &doc->layers[0];
  if (doc->nlayers == 1 && l->visible && l->opacity == 255)
    return &doc->bm;

  canvas = canvas_box(doc);
  if (doc->flat.base == NULL || doc->flat.size.w != doc->bm.size.w ||
      doc->flat.size.h != doc->bm.size.h)
  {
    pixels = malloc(canvas_bytes(doc));
    if (pixels == NULL)
    {
      doc_oom(doc, "to composite the layers");
      return &doc->bm;
    }
    free(doc->flat.base);
    doc->flat      = doc->bm;
    doc->flat.base = pixels;
    doc->stale     = canvas;
  }

  if (box_intersection(&doc->stale, &canvas, &b))
    return &doc->flat;
  doc->stale = (box_t) BOX_INIT;

  for (y = b.y0; y < b.y1; y++)
    memset(row_of(&doc->flat, y) + b.x0, 0, (size_t) (b.x1 - b.x0) * 4);

  for (i = 0; i < doc->nlayers; i++)
  {
    l = &doc->layers[i];
    if (!l->visible || l->opacity == 0)
      continue;

    for (y = b.y0; y < b.y1; y++)
    {
      out = row_of(&doc->flat, y);
      in  = row_of(&l->bm, y);
      for (x = b.x0; x < b.x1; x++)
        out[x] = composite_over_pixel(out[x], in[x],
                                      (unsigned int) l->opacity);
    }
  }

  return &doc->flat;
}

/* ----------------------------------------------------------------------- */

/* end a lift, floating pixels included, leaving them where last placed */
static void lift_end(paintingdoc_t *doc)
{
  region_destroy(doc->lifted);
  free(doc->floating.base);
  doc->lifted        = NULL;
  doc->floating.base = NULL;
}

/* drop the mask, ending any mask edit */
static void mask_free(paintingdoc_t *doc)
{
  free(doc->mask.base);
  doc->mask.base = NULL;
  doc->maskedit  = 0;
  screen_for_bitmap(&doc->scr, &doc->bm);
}

void paintingdoc_select_none(paintingdoc_t *doc)
{
  lift_end(doc);
  mask_free(doc);
  region_destroy(doc->sel);
  free(doc->outline);
  free(doc->pre);
  doc->sel      = NULL;
  doc->outline  = NULL;
  doc->noutline = 0;
  doc->pre      = NULL;
}

/* make a freshly built region (NULL for none) the selection, keeping pre */
static result_t sel_replace(paintingdoc_t *doc, region_t *sel)
{
  result_t rc;

  region_destroy(doc->sel);
  free(doc->outline);
  doc->sel      = NULL;
  doc->outline  = NULL;
  doc->noutline = 0;

  if (sel == NULL)
    return result_OK;

  rc = region_outline(NULL, sel, &doc->outline, &doc->noutline);
  if (rc != result_OK)
  {
    region_destroy(sel);
    return rc;
  }

  doc->sel = sel;
  return result_OK;
}

/* set the mask's pixels in region r (NULL for none) to v */
static void mask_set_region(paintingdoc_t *doc, const region_t *r, int v)
{
  box_t      b;
  int        y;
  int        n, i;
  const int *runs;
  uint8_t   *row;

  b = region_bounds(r);
  for (y = b.y0; y < b.y1; y++)
  {
    n   = region_row(r, y, &runs);
    row = (uint8_t *) doc->mask.base + (size_t) y * doc->mask.rowbytes;
    for (i = 0; i < n; i++)
      memset(row + runs[i * 2], v, (size_t) (runs[i * 2 + 1] - runs[i * 2]));
  }
}

/* make a mask of the selection: 255 in it, 0 elsewhere */
static result_t mask_make(paintingdoc_t *doc)
{
  result_t rc;
  void    *pixels;

  pixels = calloc((size_t) doc->bm.size.w, (size_t) doc->bm.size.h);
  if (pixels == NULL)
    return result_OOM;

  rc = bitmap_init(NULL, &doc->mask, doc->bm.size, pixelfmt_y8, doc->bm.size.w,
                   NULL, pixels);
  if (rc != result_OK)
  {
    free(pixels);
    doc->mask.base = NULL;
    return rc;
  }

  mask_set_region(doc, doc->sel, 255);
  return result_OK;
}

/* rebuild the selection from the mask: its pixels at 128 and over */
static result_t mask_resel(paintingdoc_t *doc)
{
  result_t  rc;
  region_t *sel;

  rc = region_from_threshold(NULL, doc->mask.base, doc->mask.rowbytes,
                             doc->mask.size, 128, &sel);
  if (rc != result_OK)
    return rc;

  return sel_replace(doc, sel);
}

void paintingdoc_mask_drop(paintingdoc_t *doc)
{
  if (doc->mask.base == NULL)
    return;

  if (doc->maskedit && mask_resel(doc) != result_OK)
    doc_oom(doc, "to make the selection");
  mask_free(doc);
}

const bitmap_t *paintingdoc_mask(const paintingdoc_t *doc)
{
  return doc->mask.base != NULL ? &doc->mask : NULL;
}

int paintingdoc_mask_editing(const paintingdoc_t *doc)
{
  return doc->maskedit;
}

result_t paintingdoc_mask_edit(paintingdoc_t *doc, int on)
{
  result_t       rc;
  const uint8_t *p;
  size_t         i, n;

  on = on != 0;
  if (on == doc->maskedit)
    return result_OK;

  if (on)
  {
    /* nothing selected starts as a mask of nothing */
    lift_end(doc);
    if (doc->mask.base == NULL)
    {
      rc = mask_make(doc);
      if (rc != result_OK)
        return rc;
    }
    doc->maskedit = 1;
    screen_for_bitmap(&doc->scr, &doc->mask);
    return result_OK;
  }

  doc->maskedit = 0;
  screen_for_bitmap(&doc->scr, &doc->bm);

  /* a mask of nothing is no selection */
  p = doc->mask.base;
  n = (size_t) doc->mask.rowbytes * (size_t) doc->mask.size.h;
  for (i = 0; i < n && p[i] == 0; i++)
    ;
  if (i == n)
  {
    paintingdoc_select_none(doc);
    return result_OK;
  }

  return mask_resel(doc);
}

static result_t checkpoint(paintingdoc_t *doc, int layer);

result_t paintingdoc_feather(paintingdoc_t *doc, int radius)
{
  result_t rc;

  if (doc->sel == NULL && doc->mask.base == NULL)
    return result_BAD_ARG;

  /* the mask comes first, so undo puts back the selection it was made of */
  if (doc->mask.base == NULL)
  {
    rc = mask_make(doc);
    if (rc != result_OK)
      return rc;
  }

  rc = checkpoint(doc, STEP_MASK);
  if (rc != result_OK)
    return rc;

  rc = effects_blur_apply(NULL, &doc->mask, &doc->mask, effects_blur_GAUSSIAN,
                          radius);
  if (rc != result_OK)
    return rc;

  return doc->maskedit ? result_OK : mask_resel(doc);
}

/* take a freshly built region (NULL for none) as, into or out of the
 * selection, as op says */
static result_t sel_adopt(paintingdoc_t      *doc,
                          region_t           *sel,
                          paintingdoc_selop_t op)
{
  result_t  rc;
  region_t *combined;

  /* a soft selection keeps its levels outside the area */
  if (doc->mask.base != NULL)
  {
    lift_end(doc);
    if (op == paintingdoc_SELOP_REPLACE)
      memset(doc->mask.base, 0,
             (size_t) doc->mask.rowbytes * (size_t) doc->mask.size.h);
    mask_set_region(doc, sel, op == paintingdoc_SELOP_SUBTRACT ? 0 : 255);
    region_destroy(sel);
    return doc->maskedit ? result_OK : mask_resel(doc);
  }

  if (op != paintingdoc_SELOP_REPLACE)
  {
    if (op == paintingdoc_SELOP_ADD)
      rc = region_union(NULL, doc->sel, sel, &combined);
    else
      rc = region_subtract(NULL, doc->sel, sel, &combined);
    region_destroy(sel);
    if (rc != result_OK)
      return rc;

    sel = combined;
  }

  paintingdoc_select_none(doc);
  return sel_replace(doc, sel);
}

result_t paintingdoc_select_rect(paintingdoc_t      *doc,
                                 box_t               box,
                                 paintingdoc_selop_t op)
{
  result_t  rc;
  box_t     canvas, r;
  region_t *sel;

  canvas = canvas_box(doc);
  if (box_intersection(&box, &canvas, &r))
    r = (box_t) BOX_INIT;

  rc = region_from_box(NULL, &r, &sel);
  if (rc != result_OK)
    return rc;

  return sel_adopt(doc, sel, op);
}

result_t paintingdoc_select_all(paintingdoc_t *doc)
{
  return paintingdoc_select_rect(doc, canvas_box(doc),
                                 paintingdoc_SELOP_REPLACE);
}

result_t paintingdoc_select_invert(paintingdoc_t *doc)
{
  result_t  rc;
  box_t     canvas;
  region_t *sel;
  uint8_t  *p;
  size_t    i, n;

  if (doc->mask.base != NULL)
  {
    lift_end(doc);
    p = doc->mask.base;
    n = (size_t) doc->mask.rowbytes * (size_t) doc->mask.size.h;
    for (i = 0; i < n; i++)
      p[i] = (uint8_t) (255 - p[i]);
    return doc->maskedit ? result_OK : mask_resel(doc);
  }

  canvas = canvas_box(doc);
  rc     = region_invert(NULL, doc->sel, &canvas, &sel);
  if (rc != result_OK)
    return rc;

  return sel_adopt(doc, sel, paintingdoc_SELOP_REPLACE);
}

result_t paintingdoc_select_poly(paintingdoc_t      *doc,
                                 const point_t      *pts,
                                 int                 n,
                                 paintingdoc_selop_t op)
{
  result_t  rc;
  box_t     canvas;
  region_t *sel;

  canvas = canvas_box(doc);
  rc     = region_from_polygon(NULL, pts, n, &canvas, &sel);
  if (rc != result_OK)
    return rc;

  return sel_adopt(doc, sel, op);
}

int paintingdoc_has_selection(const paintingdoc_t *doc)
{
  return doc->sel != NULL || doc->mask.base != NULL;
}

box_t paintingdoc_selection_bounds(const paintingdoc_t *doc)
{
  return region_bounds(doc->sel);
}

const box_t *paintingdoc_selection_outline(const paintingdoc_t *doc, int *n)
{
  *n = doc->noutline;
  return doc->outline;
}

/* v / 255, rounded, without a divide */
static unsigned int div255(unsigned int v)
{
  return (v + 128 + ((v + 128) >> 8)) >> 8;
}

/* blend the drawing in dirty (on the canvas) back towards pre by the mask:
 * pre + (now - pre) * m / 255 for each channel, alpha included */
static void mask_blend(paintingdoc_t *doc, const bitmap_t *pre, box_t dirty)
{
  int             x, y;
  uint32_t       *now;
  const uint32_t *was;
  const uint8_t  *m;
  unsigned int    k;
  uint32_t        out;
  int             shift;

  for (y = dirty.y0; y < dirty.y1; y++)
  {
    now = row_of(&doc->bm, y);
    was = row_of(pre, y);
    m   = (const uint8_t *) doc->mask.base + (size_t) y * doc->mask.rowbytes;
    for (x = dirty.x0; x < dirty.x1; x++)
    {
      k = m[x];
      if (k == 255)
        continue;
      if (k == 0)
      {
        now[x] = was[x];
        continue;
      }
      out = 0;
      for (shift = 0; shift < 32; shift += 8)
        out |= (uint32_t) div255(((was[x] >> shift) & 0xFF) * (255 - k) +
                                 ((now[x] >> shift) & 0xFF) * k) << shift;
      now[x] = out;
    }
  }
}

/* put back, from the last checkpoint, the pixels of dirty that lie outside the
 * selection and the channels not being edited. every drawing operation ends
 * here, so it also marks doc edited. a mask edit draws on the mask, which
 * nothing clips */
static void sel_clip(paintingdoc_t *doc, box_t dirty)
{
  bitmap_t  pre;
  box_t     canvas;
  uint32_t  keep;
  int       x, y;
  uint32_t *now;
  uint32_t *was;

  if (doc->maskedit)
    return;

  touch(doc, dirty);

  if (doc->pre == NULL)
    return;

  canvas = canvas_box(doc);
  if (box_intersection(&dirty, &canvas, &dirty))
    return; /* nothing on the canvas */

  pre      = doc->bm;
  pre.base = doc->pre;
  if (doc->mask.base != NULL)
    mask_blend(doc, &pre, dirty);
  else if (doc->sel != NULL)
    (void) bitmap_restore_outside_region(&doc->bm, &pre, doc->sel, &dirty);

  if (doc->channels == 0xFFFFFFFFu)
    return;

  keep = ~doc->channels;
  for (y = dirty.y0; y < dirty.y1; y++)
  {
    now = row_of(&doc->bm, y);
    was = row_of(&pre, y);
    for (x = dirty.x0; x < dirty.x1; x++)
      now[x] = (now[x] & doc->channels) | (was[x] & keep);
  }
}

void paintingdoc_set_channels(paintingdoc_t *doc, uint32_t mask)
{
  doc->channels = mask;
}

/* ----------------------------------------------------------------------- */

/* an RLE-compressed copy of a layer, with its own pixel store */
static result_t layer_snap(const paintingdoc_layer_t *l,
                           paintingdoc_layer_t       *snap)
{
  result_t rc;
  size_t   bytes;
  void    *pixels;

  bytes  = (size_t) l->bm.rowbytes * (size_t) l->bm.size.h;
  pixels = malloc(bytes);
  if (pixels == NULL)
    return result_OOM;

  memcpy(pixels, l->bm.base, bytes);

  *snap = *l;
  rc    = bitmap_init(NULL, &snap->bm, l->bm.size, l->bm.format,
                      l->bm.rowbytes, NULL, pixels);
  if (rc == result_OK)
    rc = bitmap_compress(NULL, &snap->bm);
  if (rc != result_OK)
    free(pixels);

  return rc;
}

/* push a copy of layer `layer`, of every layer if -1 or of the mask if
 * STEP_MASK onto a stack of steps, dropping its oldest step if full */
static result_t steps_push(paintingdoc_t *doc,
                           step_t        *steps,
                           int           *n,
                           int            layer)
{
  result_t                   rc;
  paintingdoc_layer_t        mask;
  const paintingdoc_layer_t *from;
  step_t                     step;
  int                        i;

  /* the mask goes as a layer of no id, which no layer's id matches */
  memset(&mask, 0, sizeof(mask));
  mask.bm = doc->mask;
  mask.id = -1;

  if (layer == STEP_MASK)
  {
    from   = &mask;
    step.n = doc->mask.base != NULL ? 1 : 0;
  }
  else
  {
    from   = &doc->layers[MAX(layer, 0)];
    step.n = layer < 0 ? doc->nlayers : 1;
  }
  step.layer  = layer;
  step.cur    = doc->cur;
  step.layers = malloc((size_t) MAX(step.n, 1) * sizeof(*step.layers));
  if (step.layers == NULL)
    return result_OOM;

  for (i = 0; i < step.n; i++)
  {
    rc = layer_snap(&from[i], &step.layers[i]);
    if (rc != result_OK)
    {
      layers_free(step.layers, i);
      free(step.layers);
      return rc;
    }
  }

  if (*n == PAINTINGDOC_UNDO_MAX)
  {
    layers_free(steps[0].layers, steps[0].n);
    free(steps[0].layers);
    memmove(&steps[0], &steps[1],
            (PAINTINGDOC_UNDO_MAX - 1) * sizeof(steps[0]));
    (*n)--;
  }

  steps[(*n)++] = step;
  return result_OK;
}

/* steps_pop for a decompressed mask step: the mask goes back as it was, and
 * the selection with it, unless the canvas has changed size since */
static box_t mask_pop(paintingdoc_t *doc, step_t *step, int *n)
{
  bitmap_t was;

  was.base = NULL;
  if (step->n > 0)
    was = step->layers[0].bm;
  free(step->layers);
  (*n)--;

  if (was.base == NULL)
  {
    paintingdoc_mask_drop(doc);
  }
  else if (was.size.w != doc->bm.size.w || was.size.h != doc->bm.size.h)
  {
    free(was.base);
    return (box_t) BOX_INIT;
  }
  else
  {
    free(doc->mask.base);
    doc->mask = was;
    if (!doc->maskedit && mask_resel(doc) != result_OK)
      doc_oom(doc, "to make the selection");
  }

  layer_sync(doc);
  return canvas_box(doc);
}

/* put the layers back to the top step of a stack, popping it, at the step's
 * size. returns the box that changed, or an empty box if it could not be
 * decompressed */
static box_t steps_pop(paintingdoc_t *doc, step_t *steps, int *n)
{
  step_t              *step;
  int                  i;
  int                  j;
  paintingdoc_layer_t *was;
  paintingdoc_layer_t *now;

  step = &steps[*n - 1];
  for (i = 0; i < step->n; i++)
    if (bitmap_decompress(NULL, &step->layers[i].bm) != result_OK)
      return (box_t) BOX_INIT;

  if (step->layer == STEP_MASK)
    return mask_pop(doc, step, n);

  /* the selection and pre fit only a canvas of the same size */
  if (step->layers[0].bm.size.w != doc->bm.size.w ||
      step->layers[0].bm.size.h != doc->bm.size.h)
    paintingdoc_select_none(doc);

  /* a layer gets back its pixels alone: its look is not undone. a layer
   * still here keeps its look; one the step brings back has its old look */
  for (i = 0; i < step->n; i++)
  {
    was = &step->layers[i];
    for (j = 0; j < doc->nlayers; j++)
    {
      now = &doc->layers[j];
      if (now->id != was->id)
        continue;
      was->visible = now->visible;
      was->opacity = now->opacity;
      was->locked  = now->locked;
    }
  }

  if (step->layer >= 0)
  {
    free(doc->layers[step->layer].bm.base);
    doc->layers[step->layer].bm = step->layers[0].bm;
    doc->cur                    = step->layer;
  }
  else
  {
    layers_free(doc->layers, doc->nlayers);
    memcpy(doc->layers, step->layers, (size_t) step->n * sizeof(*step->layers));
    doc->nlayers = step->n;
    doc->cur     = step->cur;
  }
  free(step->layers);
  (*n)--;

  layer_sync(doc);
  touch(doc, canvas_box(doc));
  return canvas_box(doc);
}

/* save layer `layer`, every layer if -1 or the mask if STEP_MASK, as an undo
 * step */
static result_t checkpoint(paintingdoc_t *doc, int layer)
{
  result_t rc;

  /* pre is about to move on, so a lift or float must end on it */
  lift_end(doc);

  if (doc->sel != NULL || doc->mask.base != NULL ||
      doc->channels != 0xFFFFFFFFu)
  {
    if (doc->pre == NULL)
      doc->pre = malloc(canvas_bytes(doc));
    if (doc->pre != NULL)
      memcpy(doc->pre, doc->bm.base, canvas_bytes(doc));
    else
      doc_oom(doc, "to clip drawing");
  }

  rc = steps_push(doc, doc->undo, &doc->nundo, layer);
  if (rc == result_OK)
    steps_clear(doc->redo, &doc->nredo); /* a new edit forks the history */

  return rc;
}

result_t paintingdoc_checkpoint(paintingdoc_t *doc)
{
  return checkpoint(doc, doc->maskedit ? STEP_MASK : doc->cur);
}

/* as checkpoint_or_warn, for an operation on every layer */
static void checkpoint_all(paintingdoc_t *doc)
{
  if (checkpoint(doc, -1) != result_OK)
    doc_oom(doc, "for an undo step");
}

/* a drawing operation that takes its own checkpoint, but still draws if it
 * cannot: no undo for that step beats losing the user's edit */
static void checkpoint_or_warn(paintingdoc_t *doc)
{
  if (doc->hold == 2)
    return;
  if (doc->hold == 1)
    doc->hold = 2;

  if (paintingdoc_checkpoint(doc) != result_OK)
    doc_oom(doc, "for an undo step");
}

void paintingdoc_hold(paintingdoc_t *doc, int hold)
{
  doc->hold = hold ? MAX(doc->hold, 1) : 0;
}

int paintingdoc_can_undo(const paintingdoc_t *doc)
{
  return doc->nundo > 0;
}

box_t paintingdoc_undo(paintingdoc_t *doc)
{
  if (doc->nundo == 0)
    return (box_t) BOX_INIT;

  lift_end(doc);

  /* ponytail: no memory to keep the redo step undoes all the same */
  if (steps_push(doc, doc->redo, &doc->nredo,
                 doc->undo[doc->nundo - 1].layer) != result_OK)
    doc_oom(doc, "for a redo step");

  return steps_pop(doc, doc->undo, &doc->nundo);
}

int paintingdoc_can_redo(const paintingdoc_t *doc)
{
  return doc->nredo > 0;
}

box_t paintingdoc_redo(paintingdoc_t *doc)
{
  if (doc->nredo == 0)
    return (box_t) BOX_INIT;

  lift_end(doc);

  if (steps_push(doc, doc->undo, &doc->nundo,
                 doc->redo[doc->nredo - 1].layer) != result_OK)
    doc_oom(doc, "for an undo step");

  return steps_pop(doc, doc->redo, &doc->nredo);
}

/* ----------------------------------------------------------------------- */

box_t paintingdoc_stroke(paintingdoc_t *doc,
                         point_t        a,
                         point_t        b,
                         int            width,
                         colour_t       colour)
{
  box_t dirty;

  dirty = paint_stroke(&doc->scr, a, b, width, colour);
  sel_clip(doc, dirty);

  return dirty;
}

box_t paintingdoc_brush(paintingdoc_t *doc,
                        point_t        a,
                        point_t        b,
                        paint_nozzle_t nozzle,
                        int            size,
                        colour_t       colour,
                        paint_pot_t   *pot)
{
  box_t dirty;

  dirty = paint_brush(&doc->scr, a, b, nozzle, size, colour, pot);
  sel_clip(doc, dirty);

  return dirty;
}

box_t paintingdoc_wobble(paintingdoc_t  *doc,
                         point_t         a,
                         point_t         b,
                         int             width,
                         int             edge,
                         int             wander,
                         colour_t        colour,
                         paint_wobble_t *wobble)
{
  box_t dirty;

  dirty = paint_wobble(&doc->scr, a, b, width, edge, wander, colour, wobble);
  sel_clip(doc, dirty);

  return dirty;
}

box_t paintingdoc_spray(paintingdoc_t *doc,
                        point_t        p,
                        int            radius,
                        int            density,
                        colour_t       colour,
                        rng_t         *rng)
{
  box_t dirty;

  dirty = paint_spray(&doc->scr, p, radius, density, colour, rng);
  sel_clip(doc, dirty);

  return dirty;
}

box_t paintingdoc_rect(paintingdoc_t *doc,
                       point_t        a,
                       point_t        b,
                       int            width,
                       int            fill,
                       colour_t       colour)
{
  box_t dirty;

  checkpoint_or_warn(doc);

  dirty = paint_rect(&doc->scr, a, b, width, fill, colour);
  sel_clip(doc, dirty);

  return dirty;
}

box_t paintingdoc_ellipse(paintingdoc_t *doc,
                          point_t        a,
                          point_t        b,
                          int            width,
                          int            fill,
                          colour_t       colour)
{
  box_t dirty;

  checkpoint_or_warn(doc);

  dirty = paint_ellipse(&doc->scr, a, b, width, fill, colour);
  sel_clip(doc, dirty);

  return dirty;
}

box_t paintingdoc_path(paintingdoc_t *doc,
                       const point_t *pts,
                       int            n,
                       int            width,
                       int            fill,
                       colour_t       colour)
{
  box_t dirty = BOX_INIT;

  if (n < (fill ? 3 : 1))
    return dirty;

  checkpoint_or_warn(doc);

  if (paint_path(&doc->scr, pts, n, width, fill, colour, &dirty) !=
      result_OK)
    doc_oom(doc, "to fill path");

  sel_clip(doc, dirty);

  return dirty;
}

/* ----------------------------------------------------------------------- */

static uint32_t *pixel_row(const paintingdoc_t *doc, int y)
{
  return row_of(&doc->bm, y);
}

box_t paintingdoc_pencil(paintingdoc_t *doc,
                         point_t        a,
                         point_t        b,
                         colour_t       colour,
                         paint_trail_t *trail)
{
  box_t dirty;

  dirty = paint_pencil(&doc->scr, a, b, colour, trail);
  sel_clip(doc, dirty);

  return dirty;
}

box_t paintingdoc_fill(paintingdoc_t *doc, point_t p, colour_t colour)
{
  box_t          dirty = BOX_INIT;
  pixelfmt_any_t px;

  if (p.x < 0 || p.x >= doc->bm.size.w || p.y < 0 || p.y >= doc->bm.size.h)
    return dirty;

  /* a mask edit fills the mask's bytes */
  if (doc->maskedit)
    px = ((const uint8_t *) doc->mask.base)[(size_t) p.y * doc->mask.rowbytes +
                                            (size_t) p.x];
  else
    px = pixel_row(doc, p.y)[p.x];
  if (px == screen_colour_to_pixel(&doc->scr, colour))
    return dirty;

  checkpoint_or_warn(doc);

  if (paint_fill(&doc->scr, p, colour, &dirty) != result_OK)
    doc_oom(doc, "to finish fill");

  sel_clip(doc, dirty);
  return dirty;
}

/* what select_similar's flood compares each pixel against */
typedef struct
{
  const paintingdoc_t *doc;
  uint32_t             seed;
  int                  tolerance;
}
similar_t;

/* every channel, alpha included, within tolerance of the seed's */
static int similar_inside(void *opaque, int x, int y)
{
  const similar_t *s = opaque;
  uint32_t         px;
  int              shift;
  int              d;

  px = pixel_row(s->doc, y)[x];
  for (shift = 0; shift < 32; shift += 8)
  {
    d = (int) ((px >> shift) & 0xFF) - (int) ((s->seed >> shift) & 0xFF);
    if (abs(d) > s->tolerance)
      return 0;
  }

  return 1;
}

result_t paintingdoc_select_similar(paintingdoc_t      *doc,
                                    point_t             p,
                                    int                 tolerance,
                                    paintingdoc_selop_t op)
{
  result_t  rc;
  box_t     canvas;
  similar_t s;
  region_t *sel;

  canvas = canvas_box(doc);
  if (p.x < 0 || p.x >= doc->bm.size.w || p.y < 0 || p.y >= doc->bm.size.h)
    return sel_adopt(doc, NULL, op);

  s.doc       = doc;
  s.seed      = pixel_row(doc, p.y)[p.x];
  s.tolerance = tolerance;

  rc = region_from_flood(NULL, p, &canvas, similar_inside, &s, &sel);
  if (rc != result_OK)
    return rc;

  return sel_adopt(doc, sel, op);
}

box_t paintingdoc_gradient(paintingdoc_t    *doc,
                           point_t           a,
                           point_t           b,
                           const colour_t   *ramp,
                           screen_gradient_t shape)
{
  box_t dirty = BOX_INIT;

  if (a.x == b.x && a.y == b.y)
    return dirty;

  /* a soft selection reaches past sel, and a mask edit draws on the mask */
  if (doc->sel != NULL && doc->mask.base == NULL && !doc->maskedit)
    dirty = paintingdoc_selection_bounds(doc);
  else
    dirty = canvas_box(doc);

  checkpoint_or_warn(doc);

  screen_fill_gradient_ramp(&doc->scr, &dirty, a, b, shape, ramp);

  sel_clip(doc, dirty);
  return dirty;
}

int paintingdoc_pick(const paintingdoc_t *doc, point_t p, colour_t *colour)
{
  uint32_t px;

  if (p.x < 0 || p.x >= doc->bm.size.w || p.y < 0 || p.y >= doc->bm.size.h)
    return 0;

  px      = pixel_row(doc, p.y)[p.x];
  *colour = colour_rgba((px >> 16) & 0xFF, (px >> 8) & 0xFF, px & 0xFF,
                        px >> 24);

  return 1;
}

/* ----------------------------------------------------------------------- */

/* far enough to keep floating pixels anywhere they can be dragged, off the
 * canvas included */
static const box_t unbounded = { -0x1000000, -0x1000000,
                                 0x1000000, 0x1000000 };

result_t paintingdoc_lift(paintingdoc_t *doc)
{
  result_t rc;
  box_t    canvas;

  /* floating pixels are lifted already */
  if (doc->floating.base != NULL)
    return result_OK;

  if (doc->maskedit)
    return result_BAD_ARG;

  /* moved pixels go as a hard selection */
  paintingdoc_mask_drop(doc);
  if (doc->sel == NULL)
    return result_BAD_ARG;

  /* the checkpoint copies the canvas, the lifted pixels included, into pre,
   * and ends any lift before */
  rc = paintingdoc_checkpoint(doc);
  if (rc != result_OK)
    return rc;
  if (doc->pre == NULL)
    return result_OOM;

  canvas = canvas_box(doc);
  doc->d = POINT(0, 0);
  return region_translate(NULL, doc->sel, 0, 0, &canvas, &doc->lifted);
}

int paintingdoc_lifted(const paintingdoc_t *doc, point_t *d)
{
  if (doc->lifted == NULL)
    return 0;

  *d = doc->d;
  return doc->floating.base != NULL ? 2 : 1;
}

void paintingdoc_commit(paintingdoc_t *doc)
{
  lift_end(doc);
}

box_t paintingdoc_place(paintingdoc_t  *doc,
                        int             dx,
                        int             dy,
                        const colour_t *leave)
{
  box_t           dirty;
  box_t           canvas;
  region_t       *moved;
  box_t           from, to, was;
  uint32_t        fill;
  int             y;
  int             n, i;
  const int      *runs;
  uint32_t       *row;
  int             x;
  const uint8_t  *base;
  size_t          rowbytes;
  point_t         o;
  const uint32_t *src;
  int             x0, x1;

  dirty = (box_t) BOX_INIT;
  if (doc->lifted == NULL)
    return dirty;

  /* floating pixels leave nothing behind and come from their own bitmap */
  if (doc->floating.base != NULL)
  {
    leave    = NULL;
    base     = doc->floating.base;
    rowbytes = (size_t) doc->floating.rowbytes;
    o        = doc->origin;
  }
  else
  {
    base     = doc->pre;
    rowbytes = (size_t) doc->bm.rowbytes;
    o        = POINT(0, 0);
  }
  doc->d = POINT(dx, dy);

  canvas = canvas_box(doc);
  if (region_translate(NULL, doc->lifted, dx, dy, &canvas, &moved) != result_OK)
  {
    doc_oom(doc, "to move the selection");
    return dirty;
  }

  /* everything the lifted pixels have covered since the lift */
  from = region_bounds(doc->lifted);
  to   = region_bounds(moved);
  was  = region_bounds(doc->sel);
  box_union(&from, &to, &dirty);
  box_union(&dirty, &was, &dirty);
  if (box_intersection(&dirty, &canvas, &dirty))
    dirty = (box_t) BOX_INIT;

  memcpy(doc->bm.base, doc->pre,
         (size_t) doc->bm.rowbytes * (size_t) doc->bm.size.h);

  /* a copy leaves the lifted pixels as they were */
  if (leave == NULL)
    from = (box_t) BOX_INIT;
  else
    fill = screen_colour_to_pixel(&doc->scr, *leave);
  for (y = from.y0; y < from.y1; y++)
  {
    n   = region_row(doc->lifted, y, &runs);
    row = pixel_row(doc, y);
    for (i = 0; i < n; i++)
      for (x = runs[i * 2]; x < runs[i * 2 + 1]; x++)
        row[x] = fill;
  }

  /* the moved selection is the lifted one clipped to the canvas, so copy
   * its runs from where they were lifted */
  for (y = to.y0; y < to.y1; y++)
  {
    n   = region_row(moved, y, &runs);
    row = pixel_row(doc, y);
    src = (const uint32_t *) (base + (size_t) (y - dy - o.y) * rowbytes);
    for (i = 0; i < n; i++)
    {
      x0 = runs[i * 2];
      x1 = runs[i * 2 + 1];
      memcpy(row + x0, src + (x0 - dx - o.x),
             (size_t) (x1 - x0) * sizeof(*row));
    }
  }

  if (sel_replace(doc, moved) != result_OK)
    doc_oom(doc, "to outline the selection");

  touch(doc, dirty);
  return dirty;
}

void paintingdoc_drop(paintingdoc_t *doc)
{
  region_t *moved;

  /* floating pixels stay lifted, from where they were placed */
  if (doc->floating.base != NULL &&
      region_translate(NULL, doc->lifted, doc->d.x, doc->d.y, &unbounded,
                       &moved) == result_OK)
  {
    region_destroy(doc->lifted);
    doc->lifted    = moved;
    doc->origin.x += doc->d.x;
    doc->origin.y += doc->d.y;
    doc->d         = POINT(0, 0);
    return;
  }

  lift_end(doc);
}

box_t paintingdoc_nudge(paintingdoc_t  *doc,
                        int             dx,
                        int             dy,
                        const colour_t *leave)
{
  box_t dirty;

  if (doc->lifted == NULL)
  {
    if (paintingdoc_lift(doc) != result_OK)
      return (box_t) BOX_INIT;
  }

  dirty = paintingdoc_place(doc, doc->d.x + dx, doc->d.y + dy, leave);

  /* floating pixels rebase so a later drag starts from here; lifted ones
   * stay lifted from where they began */
  if (doc->floating.base != NULL)
    paintingdoc_drop(doc);

  return dirty;
}

/* ----------------------------------------------------------------------- */

void paintingdoc_clip_free(paintingdoc_clip_t *clip)
{
  free(clip->bm.base);
  region_destroy(clip->mask);
  clip->bm.base = NULL;
  clip->mask    = NULL;
}

result_t paintingdoc_copy(const paintingdoc_t *doc, paintingdoc_clip_t *clip)
{
  result_t  rc;
  box_t     b;
  box_t     to;
  size2d_t  size;
  uint8_t  *pixels;
  region_t *mask;
  bitmap_t  bm;
  int       y;

  if (doc->sel == NULL)
    return result_BAD_ARG;

  b      = region_bounds(doc->sel);
  size   = SIZE2D(b.x1 - b.x0, b.y1 - b.y0);
  to     = (box_t) BOX_POS_SIZE(0, 0, size.w, size.h);
  pixels = malloc((size_t) size.w * (size_t) size.h * 4);
  if (pixels == NULL)
    return result_OOM;

  rc = region_translate(NULL, doc->sel, -b.x0, -b.y0, &to, &mask);
  if (rc == result_OK)
    rc = bitmap_init(NULL, &bm, size, pixelfmt_bgra8888, size.w * 4, NULL,
                     pixels);
  if (rc != result_OK)
  {
    region_destroy(mask);
    free(pixels);
    return rc;
  }

  for (y = 0; y < size.h; y++)
    memcpy(pixels + (size_t) y * size.w * 4, pixel_row(doc, b.y0 + y) + b.x0,
           (size_t) size.w * 4);

  paintingdoc_clip_free(clip);
  clip->bm   = bm;
  clip->mask = mask;
  clip->at   = POINT(b.x0, b.y0);

  return result_OK;
}

box_t paintingdoc_paste(paintingdoc_t            *doc,
                        const paintingdoc_clip_t *clip,
                        point_t                   p)
{
  box_t     canvas;
  region_t *lifted;
  region_t *sel;
  size_t    bytes;
  void     *pixels;

  if (clip->mask == NULL)
    return (box_t) BOX_INIT;

  /* the pasted pixels become the selection, so the checkpoint keeps the
   * canvas beneath them in pre */
  canvas = canvas_box(doc);
  if (region_translate(NULL, clip->mask, p.x, p.y, &canvas, &sel) !=
      result_OK)
  {
    doc_oom(doc, "to paste");
    return (box_t) BOX_INIT;
  }
  if (sel == NULL)
    return (box_t) BOX_INIT;

  paintingdoc_select_none(doc);
  if (sel_replace(doc, sel) != result_OK)
  {
    doc_oom(doc, "to paste");
    return (box_t) BOX_INIT;
  }
  /* a step of its own even mid-stroke: checkpoint_or_warn would skip it when
   * held, leaving pre unmade */
  if (checkpoint(doc, doc->cur) != result_OK)
    doc_oom(doc, "for an undo step");

  bytes  = (size_t) clip->bm.rowbytes * (size_t) clip->bm.size.h;
  pixels = malloc(bytes);
  if (doc->pre == NULL || pixels == NULL ||
      region_translate(NULL, clip->mask, p.x, p.y, &unbounded, &lifted) !=
      result_OK)
  {
    free(pixels);
    doc_oom(doc, "to paste");
    return (box_t) BOX_INIT;
  }

  memcpy(pixels, clip->bm.base, bytes);
  doc->floating      = clip->bm;
  doc->floating.base = pixels;
  doc->origin        = p;
  doc->lifted        = lifted;

  return paintingdoc_place(doc, 0, 0, NULL);
}

/* ----------------------------------------------------------------------- */

/* replace every layer's pixels with next's, which have their own stores */
static box_t layers_replace(paintingdoc_t *doc, const bitmap_t *next)
{
  int i;

  for (i = 0; i < doc->nlayers; i++)
  {
    free(doc->layers[i].bm.base);
    doc->layers[i].bm = next[i];
  }

  layer_sync(doc);
  touch(doc, canvas_box(doc));
  return canvas_box(doc);
}

box_t paintingdoc_transform_selection(paintingdoc_t *doc,
                                      orient_t       orient,
                                      colour_t       leave)
{
  result_t           rc;
  int                floating;
  paintingdoc_clip_t clip;
  bitmap_t           bm;
  region_t          *mask;
  size2d_t           size;
  point_t            o;
  region_t          *lifted;
  uint32_t           fill;
  box_t              b;
  int                y;
  int                n, i;
  const int         *runs;
  uint32_t          *row;
  int                x;

  if (doc->maskedit)
    return (box_t) BOX_INIT;

  paintingdoc_mask_drop(doc);
  if (doc->sel == NULL)
    return (box_t) BOX_INIT;

  /* floating pixels turn in their own bitmap; others are copied out first */
  floating     = doc->floating.base != NULL;
  clip.bm.base = NULL;
  clip.mask    = NULL;
  if (floating)
  {
    clip.bm = doc->floating;
    clip.at = POINT(doc->origin.x + doc->d.x, doc->origin.y + doc->d.y);
    rc      = region_translate(NULL, doc->lifted, -doc->origin.x,
                               -doc->origin.y, &unbounded, &clip.mask);
  }
  else
  {
    rc = paintingdoc_copy(doc, &clip);
  }

  mask    = NULL;
  bm.base = NULL;
  if (rc == result_OK)
    rc = bitmap_orient(NULL, &clip.bm, orient, &bm);
  if (rc == result_OK)
    rc = region_orient(NULL, clip.mask, orient, clip.bm.size, &mask);

  /* turn about the centre of the selection's bounds. clip is unset if the
   * copy failed */
  lifted = NULL;
  if (rc == result_OK)
  {
    size = orient_size(orient, clip.bm.size);
    o.x  = clip.at.x + (clip.bm.size.w - size.w) / 2;
    o.y  = clip.at.y + (clip.bm.size.h - size.h) / 2;
    rc   = region_translate(NULL, mask, o.x, o.y, &unbounded, &lifted);
  }

  region_destroy(mask);
  region_destroy(clip.mask);
  if (!floating)
    free(clip.bm.base);

  /* the transformed pixels float, so the checkpoint keeps the canvas, with
   * the selection's pixels cleared to leave, in pre */
  if (rc == result_OK && !floating)
  {
    checkpoint_or_warn(doc);
    if (doc->pre == NULL)
      rc = result_OOM;
  }
  if (rc != result_OK || lifted == NULL)
  {
    free(bm.base);
    region_destroy(lifted);
    doc_oom(doc, "to transform the selection");
    return (box_t) BOX_INIT;
  }

  if (!floating)
  {
    fill = screen_colour_to_pixel(&doc->scr, leave);
    b    = region_bounds(doc->sel);
    for (y = b.y0; y < b.y1; y++)
    {
      n   = region_row(doc->sel, y, &runs);
      row = (uint32_t *) (doc->pre + (size_t) y * (size_t) doc->bm.rowbytes);
      for (i = 0; i < n; i++)
        for (x = runs[i * 2]; x < runs[i * 2 + 1]; x++)
          row[x] = fill;
    }
  }

  lift_end(doc);
  doc->floating = bm;
  doc->lifted   = lifted;
  doc->origin   = o;

  return paintingdoc_place(doc, 0, 0, NULL);
}

/* the area box of src into *next, with its own pixel store, filled with fill
 * where box lies beyond src */
static result_t layer_resize(const bitmap_t *src,
                             box_t           box,
                             colour_t        fill,
                             bitmap_t       *next)
{
  result_t rc;
  box_t    canvas;
  box_t    keep;
  int      y;

  rc = canvas_make(SIZE2D(box.x1 - box.x0, box.y1 - box.y0), fill, next);
  if (rc != result_OK)
    return rc;

  /* copy across the part of src that box covers */
  canvas = (box_t) BOX_POS_SIZE(0, 0, src->size.w, src->size.h);
  if (!box_intersection(&box, &canvas, &keep))
    for (y = keep.y0; y < keep.y1; y++)
      memcpy(row_of(next, y - box.y0) + (keep.x0 - box.x0),
             row_of(src, y) + keep.x0,
             (size_t) (keep.x1 - keep.x0) * 4);

  return result_OK;
}

box_t paintingdoc_transform(paintingdoc_t *doc, orient_t orient)
{
  bitmap_t next[PAINTINGDOC_LAYERS_MAX];
  int      i, j;

  for (i = 0; i < doc->nlayers; i++)
  {
    if (bitmap_orient(NULL, &doc->layers[i].bm, orient, &next[i]) != result_OK)
    {
      for (j = 0; j < i; j++)
        free(next[j].base);
      doc_oom(doc, "to transform the canvas");
      return (box_t) BOX_INIT;
    }
  }

  paintingdoc_select_none(doc);
  checkpoint_all(doc);
  return layers_replace(doc, next);
}

box_t paintingdoc_resize(paintingdoc_t *doc, box_t box, colour_t fill)
{
  bitmap_t next[PAINTINGDOC_LAYERS_MAX];
  int      i, j;

  if (box.x1 <= box.x0 || box.y1 <= box.y0)
    return (box_t) BOX_INIT;

  /* the bottom layer takes fill; those above stay clear */
  for (i = 0; i < doc->nlayers; i++)
  {
    if (layer_resize(&doc->layers[i].bm, box,
                     i == 0 ? fill : colour_rgba(0, 0, 0, 0),
                     &next[i]) != result_OK)
    {
      for (j = 0; j < i; j++)
        free(next[j].base);
      doc_oom(doc, "to resize the canvas");
      return (box_t) BOX_INIT;
    }
  }

  paintingdoc_select_none(doc);
  checkpoint_all(doc);
  return layers_replace(doc, next);
}

box_t paintingdoc_scale(paintingdoc_t *doc, size2d_t size)
{
  bitmap_t  next[PAINTINGDOC_LAYERS_MAX];
  bitmap_t *scaled;
  int       i, j;

  if (size.w <= 0 || size.h <= 0)
    return (box_t) BOX_INIT;

  for (i = 0; i < doc->nlayers; i++)
  {
    if (bitmap_resize(NULL, &doc->layers[i].bm, size, bitmap_resample_NEAREST,
                      0, &scaled) != result_OK)
    {
      for (j = 0; j < i; j++)
        free(next[j].base);
      doc_oom(doc, "to scale the canvas");
      return (box_t) BOX_INIT;
    }
    next[i] = *scaled; /* keep its pixels, which canvas_make's match */
    free(scaled);
  }

  paintingdoc_select_none(doc);
  checkpoint_all(doc);
  return layers_replace(doc, next);
}

box_t paintingdoc_trim_bounds(const paintingdoc_t *doc)
{
  box_t           box;
  int             i;
  const bitmap_t *bm;
  box_t           b;

  /* the bottom layer against its corner, those above against clear */
  box = (box_t) BOX_INIT;
  for (i = 0; i < doc->nlayers; i++)
  {
    bm = &doc->layers[i].bm;
    b  = i == 0 ? bitmap_content_bounds(bm, row_of(bm, 0)[0], 0xFFFFFFFFu)
                : bitmap_content_bounds(bm, 0, 0xFF000000u);
    box.x0 = MIN(box.x0, b.x0);
    box.y0 = MIN(box.y0, b.y0);
    box.x1 = MAX(box.x1, b.x1);
    box.y1 = MAX(box.y1, b.y1);
  }

  return box;
}

/* ----------------------------------------------------------------------- */

int paintingdoc_layers(const paintingdoc_t *doc)
{
  return doc->nlayers;
}

int paintingdoc_layer(const paintingdoc_t *doc)
{
  return doc->cur;
}

const paintingdoc_layer_t *paintingdoc_layer_get(const paintingdoc_t *doc,
                                                 int                  i)
{
  return &doc->layers[i];
}

void paintingdoc_layer_select(paintingdoc_t *doc, int i)
{
  if (i < 0 || i >= doc->nlayers)
    return;

  lift_end(doc);
  doc->cur = i;
  layer_sync(doc);
}

result_t paintingdoc_layer_add(paintingdoc_t *doc)
{
  result_t             rc;
  bitmap_t             bm;
  int                  i;
  paintingdoc_layer_t *l;

  if (doc->nlayers == PAINTINGDOC_LAYERS_MAX)
    return result_TOO_BIG;

  rc = canvas_make(doc->bm.size, colour_rgba(0, 0, 0, 0), &bm);
  if (rc != result_OK)
    return rc;

  rc = checkpoint(doc, -1);
  if (rc != result_OK)
  {
    free(bm.base);
    return rc;
  }

  i = doc->cur + 1;
  memmove(&doc->layers[i + 1], &doc->layers[i],
          (size_t) (doc->nlayers - i) * sizeof(doc->layers[0]));
  l          = &doc->layers[i];
  l->bm      = bm;
  l->id      = doc->nextid++;
  l->visible = 1;
  l->opacity = 255;
  l->locked  = 0;
  doc->nlayers++;
  doc->cur = i;
  layer_sync(doc);
  touch(doc, canvas_box(doc));

  return result_OK;
}

result_t paintingdoc_layer_delete(paintingdoc_t *doc)
{
  result_t rc;
  int      i;

  if (doc->nlayers == 1)
    return result_BAD_ARG;

  rc = checkpoint(doc, -1);
  if (rc != result_OK)
    return rc;

  i = doc->cur;
  free(doc->layers[i].bm.base);
  memmove(&doc->layers[i], &doc->layers[i + 1],
          (size_t) (doc->nlayers - i - 1) * sizeof(doc->layers[0]));
  doc->nlayers--;
  doc->cur = MAX(i - 1, 0);
  layer_sync(doc);
  touch(doc, canvas_box(doc));

  return result_OK;
}

result_t paintingdoc_layer_move(paintingdoc_t *doc, int dir)
{
  result_t rc;
  int      j;

  j = doc->cur + dir;
  if (j < 0 || j >= doc->nlayers)
    return result_BAD_ARG;

  rc = checkpoint(doc, -1);
  if (rc != result_OK)
    return rc;

  SWAP(doc->layers[doc->cur], doc->layers[j]);
  doc->cur = j;
  layer_sync(doc);
  touch(doc, canvas_box(doc));

  return result_OK;
}

box_t paintingdoc_layer_show(paintingdoc_t *doc,
                             int            i,
                             int            visible,
                             int            opacity)
{
  doc->layers[i].visible = visible;
  doc->layers[i].opacity = CLAMP(opacity, 0, 255);
  touch(doc, canvas_box(doc));

  return canvas_box(doc);
}

void paintingdoc_layer_lock(paintingdoc_t *doc, int i, int locked)
{
  doc->layers[i].locked = locked;
}
