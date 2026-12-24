/* wuss/tasks/painting/painting-tools.c -- Painting's tools */

#ifdef WUSS_APP

#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "base/utils.h"
#include "framebuf/screen.h"
#include "geom/box.h"
#include "utils/array.h"
#include "utils/maths.h"
#include "utils/rng.h"

#include "painting.h"
#include "painting-bars.h"
#include "painting-tools.h"

/* the spray's radius in pixels per unit of the size slider */
#define PAINTING_SPRAY_SCALE 3

/* the ants' redraw: tiles a side of the finest grid over the selection, and
 * the most boxes to invalidate per step */
#define PAINTING_ANTS_GRID  16
#define PAINTING_ANTS_BOXES 8

/* the ellipse selection's polygon vertices. ponytail: a fixed count, under
 * a tenth of a pixel off round up to 1000 pixels across */
#define PAINTING_ELLIPSE_POINTS 256

/* rects and ellipses, outlined or filled */
static int painting_is_shape(const painting_task_t *pt)
{
  return pt->tool == painting_TOOL_RECT ||
         pt->tool == painting_TOOL_RECT_FILL ||
         pt->tool == painting_TOOL_ELLIPSE ||
         pt->tool == painting_TOOL_ELLIPSE_FILL;
}

/* line, the shapes, gradient and select are rubber-banded: shown on the
 * window, not drawn into the canvas, until the button is released */
int painting_is_rubber_band(const painting_task_t *pt)
{
  return pt->tool == painting_TOOL_LINE || painting_is_shape(pt) ||
         pt->tool == painting_TOOL_GRADIENT || pt->tool == painting_TOOL_SELECT ||
         pt->tool == painting_TOOL_SELECT_ELLIPSE;
}

/* the selects and lasso make a selection rather than paint */
int painting_is_selector(const painting_task_t *pt)
{
  return pt->tool == painting_TOOL_SELECT ||
         pt->tool == painting_TOOL_SELECT_ELLIPSE ||
         pt->tool == painting_TOOL_LASSO;
}

/* the paths, outlined or filled */
int painting_is_path(const painting_task_t *pt)
{
  return pt->tool == painting_TOOL_PATH || pt->tool == painting_TOOL_PATH_FILL;
}

/* the lasso and paths collect the points dragged through */
int painting_collects_points(const painting_task_t *pt)
{
  return pt->tool == painting_TOOL_LASSO || painting_is_path(pt);
}

/* the circle diameters that screen_fill_ellipse draws looking like hexagons */
static const unsigned char painting_bad_circles[] = { 9, 10, 11, 13, 14 };

/* whether diameter d is wanted: not a bad one, and odd if odd is set */
static int painting_good_circle(int d, int odd)
{
  size_t i;

  if (d < 1 || (odd && (d & 1) == 0))
    return 0;
  for (i = 0; i < NELEMS(painting_bad_circles); i++)
    if (d == painting_bad_circles[i])
      return 0;

  return 1;
}

/* the good circle diameter nearest to d, the smaller on a tie; odd ones only
 * if odd is set */
static int painting_nice_circle(int d, int odd)
{
  int k;

  for (k = 0; ; k++)
  {
    if (painting_good_circle(d - k, odd))
      return d - k;
    if (painting_good_circle(d + k, odd))
      return d + k;
  }
}

/* the rubber band's ends, a and b, given the keys held: for a shape or
 * gradient Ctrl makes the anchor the centre rather than an end, and Shift
 * squares a shape or turns a gradient to the nearest 22.5 degrees. With the
 * snap option, a Shift-squared ellipse takes the nearest nice diameter */
void painting_band_ends(const painting_task_t *pt,
                               point_t               *a,
                               point_t               *b)
{
  int    dx, dy, s;
  double step, len, angle;

  *a = pt->anchor;
  *b = pt->last;

  if (!painting_is_shape(pt) && pt->tool != painting_TOOL_GRADIENT)
    return;

  dx = pt->last.x - pt->anchor.x;
  dy = pt->last.y - pt->anchor.y;

  if (pt->mods & wuss_KEY_MOD_SHIFT)
  {
    if (pt->tool == painting_TOOL_GRADIENT)
    {
      step  = atan(1.0) / 2; /* 22.5 degrees */
      len   = sqrt((double) dx * dx + (double) dy * dy);
      angle = floor(atan2(dy, dx) / step + 0.5) * step;
      dx    = (int) floor(len * cos(angle) + 0.5);
      dy    = (int) floor(len * sin(angle) + 0.5);
    }
    else
    {
      s  = MAX(abs(dx), abs(dy));
      if (pt->snap && (pt->tool == painting_TOOL_ELLIPSE ||
                       pt->tool == painting_TOOL_ELLIPSE_FILL))
      {
        /* the diameter is s + 1 from a corner, 2s + 1 from the centre */
        if (pt->mods & wuss_KEY_MOD_CTRL)
          s = (painting_nice_circle(2 * s + 1, 1) - 1) / 2;
        else
          s = painting_nice_circle(s + 1, 0) - 1;
      }
      dx = dx < 0 ? -s : s;
      dy = dy < 0 ? -s : s;
    }
  }

  if (pt->mods & wuss_KEY_MOD_CTRL)
    *a = POINT(pt->anchor.x - dx, pt->anchor.y - dy);
  *b = POINT(pt->anchor.x + dx, pt->anchor.y + dy);
}

/* the freehand tools, whose strokes the stabiliser smooths */
int painting_is_stabilised(const painting_task_t *pt)
{
  return painting_collects_points(pt) ||
         pt->tool == painting_TOOL_PENCIL ||
         pt->tool == painting_TOOL_PAINTBRUSH ||
         pt->tool == painting_TOOL_WOBBLE ||
         pt->tool == painting_TOOL_ERASER ||
         pt->tool == painting_TOOL_SPRAY;
}

/* start the stabiliser at p */
void painting_steady_reset(painting_task_t *pt, point_t p)
{
  pt->steady_x = p.x;
  pt->steady_y = p.y;
}

/* the stabilised point for the pointer at p: the stroke trails the pointer
 * as if pulled along on a string pt->stabilise pixels long, so it moves only
 * once the pointer is further away than that and wobbles shorter than the
 * string are dropped */
point_t painting_steady(painting_task_t *pt, point_t p)
{
  double dx, dy, d, pull;

  dx = p.x - pt->steady_x;
  dy = p.y - pt->steady_y;
  d  = sqrt(dx * dx + dy * dy);

  if (d > pt->stabilise)
  {
    pull          = (d - pt->stabilise) / d;
    pt->steady_x += dx * pull;
    pt->steady_y += dy * pull;
  }

  return POINT((int) floor(pt->steady_x + 0.5),
               (int) floor(pt->steady_y + 0.5));
}

/* the lasso's path grows by one point; false if out of memory, when the
 * point is dropped */
int painting_lasso_add(painting_task_t *pt, point_t p)
{
  if (pt->nlasso > 0 && pt->lasso[pt->nlasso - 1].x == p.x &&
      pt->lasso[pt->nlasso - 1].y == p.y)
    return 1;

  if (array_grow((void **) &pt->lasso, sizeof(*pt->lasso), pt->nlasso,
                 &pt->caplasso, 1, 256))
  {
    wuss_oom(pt->base.wuss);
    return 0;
  }

  pt->lasso[pt->nlasso++] = p;

  return 1;
}

/* the box covering a and b, with room for a line a few pixels wide */
box_t painting_span_box(const painting_task_t *pt, point_t a, point_t b)
{
  int   pad;
  box_t box;

  pad    = pt->scale < 100 ? 2 * DIVIDE_ROUNDING_UP(100, pt->scale) : 2;
  box.x0 = MIN(a.x, b.x) - pad;
  box.y0 = MIN(a.y, b.y) - pad;
  box.x1 = MAX(a.x, b.x) + pad + 1;
  box.y1 = MAX(a.y, b.y) + pad + 1;

  return box;
}

/* redraw a box of the canvas, which sits at pt->page on the stage */
void painting_invalidate_box(painting_task_t *pt, const box_t *box)
{
  const bitmap_t *bm;
  int             s;
  size2d_t        tile;
  int             nx0, ny0;
  int             x0, y0, x1, y1;
  int             t, tx, ty;
  box_t           b;

  if (box_is_empty(box))
    return;

  /* tiled, each of the nine copies of the canvas shown */
  bm   = paintingdoc_bitmap(pt->doc);
  s    = pt->scale;
  tile = displaymenu_scaled_size(bm->size, s);
  nx0  = box->x0 * s;
  ny0  = box->y0 * s;
  x0   = FLOOR_DIV(nx0, 100);
  y0   = FLOOR_DIV(ny0, 100);
  x1   = screen_scale_to_dst(box->x1, s, 100);
  y1   = screen_scale_to_dst(box->y1, s, 100);

  for (t = 0; t < 9; t++)
  {
    if (t != 4 && !(pt->symmetry & (1u << PAINTING_SYM_TILED)))
      continue;

    tx = pt->page.x + (t % 3 - 1) * tile.w;
    ty = pt->page.y + (t / 3 - 1) * tile.h;
    b  = (box_t) { x0 + tx, y0 + ty, x1 + tx, y1 + ty };
    wuss_window_invalidate(pt->base.window, &b);
  }

  painting_layer_thumb_changed(pt);
}

/* the colour a stroke in progress paints: the eraser always wipes to
 * transparent, the others use the colour of the button held */
colour_t painting_stroke_colour(const painting_task_t *pt)
{
  if (pt->tool == painting_TOOL_ERASER)
    return colour_rgba(0, 0, 0, 0);
  if (pt->held == wuss_BUTTON_ADJUST)
    return pt->bg;

  return pt->fg;
}

/* ----------------------------------------------------------------------- */

/* draw copy k of an op whose points, mapped for that copy, are a and b */
typedef box_t (painting_copy_fn_t)(painting_task_t *pt,
                                   int              k,
                                   point_t          a,
                                   point_t          b);

/* whether the mirrors on in symmetry make mirroring m: m's bit 4 swaps x and
 * y, then bit 1 flips across and bit 2 down. Mirrors on both an axis and a
 * diagonal make all eight */
static int painting_mirrored(unsigned int symmetry, unsigned int m)
{
  unsigned int axes;
  unsigned int diagonals;

  axes      = symmetry & ((1u << PAINTING_SYM_HORIZONTAL) |
                          (1u << PAINTING_SYM_VERTICAL));
  diagonals = symmetry & ((1u << PAINTING_SYM_DIAGONAL) |
                          (1u << PAINTING_SYM_ANTIDIAGONAL));

  if (axes != 0 && diagonals != 0)
    return 1;
  if (diagonals == ((1u << PAINTING_SYM_DIAGONAL) |
                    (1u << PAINTING_SYM_ANTIDIAGONAL)))
    return (m & 1) == ((m >> 1) & 1); /* both flips or none */
  if (diagonals == (1u << PAINTING_SYM_DIAGONAL))
    return m == 0 || m == 4;
  if (diagonals == (1u << PAINTING_SYM_ANTIDIAGONAL))
    return m == 0 || m == 7; /* swap, then flip both ways */

  return (m & ~axes) == 0;
}

/* map p to copy k of an op, or return false if the symmetry has that copy
 * off. k's low three bits mirror p as painting_mirrored has it, and k / 8
 * shifts it a canvas over either way, 4 being no shift */
static int painting_copy(const painting_task_t *pt, int k, point_t *p)
{
  const bitmap_t *bm;
  unsigned int    m;
  int             t;
  int             d;
  int             x;

  bm = paintingdoc_bitmap(pt->doc);
  m  = (unsigned int) k & 7;
  t  = k >> 3;

  if (!painting_mirrored(pt->symmetry, m) ||
      (t != 4 && !(pt->symmetry & (1u << PAINTING_SYM_TILED))))
    return 0;

  /* swap x and y about the canvas's centre. ponytail: on a canvas whose
   * sides differ by an odd number the centre falls between pixels, so the
   * swap lands half a pixel off; points swapped off the canvas clip */
  if (m & 4)
  {
    d    = (bm->size.w - bm->size.h) / 2;
    x    = p->x;
    p->x = p->y + d;
    p->y = x - d;
  }
  if (m & 1)
    p->x = bm->size.w - 1 - p->x;
  if (m & 2)
    p->y = bm->size.h - 1 - p->y;
  p->x += (t % 3 - 1) * bm->size.w;
  p->y += (t / 3 - 1) * bm->size.h;

  return 1;
}

/* draw every copy of an op from a to b that the symmetry has on, as one undo
 * step, each from the same stroke state, returning the box they dirtied */
static box_t painting_copies(painting_task_t    *pt,
                             painting_copy_fn_t *op,
                             point_t             a,
                             point_t             b)
{
  paint_wobble_t wobble;
  paint_pot_t    pot;
  rng_t          rng;
  box_t          dirty = BOX_INIT;
  int            k;
  point_t        ka, kb;
  box_t          box;

  wobble = pt->wobble;
  pot    = pt->pot;
  rng    = pt->rng;

  paintingdoc_hold(pt->doc, 1);
  for (k = 0; k < PAINTING_COPIES; k++)
  {
    ka = a;
    kb = b;
    if (!painting_copy(pt, k, &ka) || !painting_copy(pt, k, &kb))
      continue;

    pt->wobble = wobble;
    pt->pot    = pot;
    pt->rng    = rng;
    box        = op(pt, k, ka, kb);
    box_union(&dirty, &box, &dirty);
  }
  paintingdoc_hold(pt->doc, 0);

  return dirty;
}

/* painting_copy_fn_t: a freehand segment */
static box_t painting_segment_copy(painting_task_t *pt,
                                   int              k,
                                   point_t          a,
                                   point_t          b)
{
  if (pt->tool == painting_TOOL_PAINTBRUSH)
    return paintingdoc_brush(pt->doc, a, b, pt->nozzle, pt->size,
                             painting_stroke_colour(pt), &pt->pot);
  if (pt->tool == painting_TOOL_WOBBLE)
    return paintingdoc_wobble(pt->doc, a, b, pt->size, pt->edge, pt->wander,
                              painting_stroke_colour(pt), &pt->wobble);
  /* pixel-perfect only means anything one pixel wide. wider, the pencil
   * stamps the nozzle with paint that never runs out */
  if (pt->tool == painting_TOOL_PENCIL && pt->size > 1)
    return paintingdoc_brush(pt->doc, a, b, pt->nozzle, pt->size,
                             painting_stroke_colour(pt), NULL);
  if (pt->tool == painting_TOOL_PENCIL && !pt->perfect)
    return paintingdoc_stroke(pt->doc, a, b, 1, painting_stroke_colour(pt));
  if (pt->tool == painting_TOOL_PENCIL)
    return paintingdoc_pencil(pt->doc, a, b, painting_stroke_colour(pt),
                              &pt->trail[k]);

  return paintingdoc_stroke(pt->doc, a, b, pt->size,
                            painting_stroke_colour(pt));
}

/* paint the segment a to b of a freehand stroke, returning the dirty box */
box_t painting_stroke_segment(painting_task_t *pt, point_t a, point_t b)
{
  box_t dirty;

  dirty = painting_copies(pt, painting_segment_copy, a, b);
  if (pt->tool == painting_TOOL_PAINTBRUSH)
    painting_pot_gauge(pt);

  return dirty;
}

/* painting_copy_fn_t: a spray at a */
static box_t painting_spray_copy(painting_task_t *pt,
                                 int              k,
                                 point_t          a,
                                 point_t          b)
{
  NOT_USED(k);
  NOT_USED(b);

  return paintingdoc_spray(pt->doc, a, pt->size * PAINTING_SPRAY_SCALE,
                           pt->density, painting_stroke_colour(pt), &pt->rng);
}

/* spray at p on rate percent of the calls, made per move and idle while the
 * button is held, returning the dirty box */
box_t painting_spray(painting_task_t *pt, point_t p)
{
  pt->spray_tick += pt->rate;
  if (pt->spray_tick < 100)
    return (box_t) BOX_INIT;

  pt->spray_tick -= 100;

  return painting_copies(pt, painting_spray_copy, p, p);
}

/* painting_copy_fn_t: a flood fill at a */
static box_t painting_fill_copy(painting_task_t *pt,
                                int              k,
                                point_t          a,
                                point_t          b)
{
  NOT_USED(k);
  NOT_USED(b);

  return paintingdoc_fill(pt->doc, a, painting_stroke_colour(pt));
}

/* ponytail: tiled, a fill stops at the canvas's edge rather than flowing on
 * round to the far side; flood the tiled canvas if seams show */
box_t painting_fill(painting_task_t *pt, point_t p)
{
  return painting_copies(pt, painting_fill_copy, p, p);
}

/* painting_copy_fn_t: the path through the lasso's points, a and b unused */
static box_t painting_path_copy(painting_task_t *pt,
                                int              k,
                                point_t          a,
                                point_t          b)
{
  point_t *points;
  int      i;
  box_t    dirty;

  NOT_USED(a);
  NOT_USED(b);

  points = malloc(sizeof(*points) * (size_t) pt->nlasso);
  if (points == NULL)
  {
    wuss_oom(pt->base.wuss);
    return (box_t) BOX_INIT;
  }

  for (i = 0; i < pt->nlasso; i++)
  {
    points[i] = pt->lasso[i];
    (void) painting_copy(pt, k, &points[i]);
  }

  dirty = paintingdoc_path(pt->doc, points, pt->nlasso, pt->size,
                           pt->tool == painting_TOOL_PATH_FILL,
                           painting_stroke_colour(pt));
  free(points);

  return dirty;
}

box_t painting_path_commit(painting_task_t *pt)
{
  return painting_copies(pt, painting_path_copy, pt->lasso[0], pt->lasso[0]);
}

/* the canvas box the rubber band at its current size may cover */
box_t painting_band_box(const painting_task_t *pt)
{
  int     pad;
  int     r;
  point_t a, b;
  box_t   box;

  pad = pt->scale < 100 ? DIVIDE_ROUNDING_UP(100, pt->scale) : 1;
  r   = pt->size / 2 + pad;
  painting_band_ends(pt, &a, &b);

  box.x0 = MIN(a.x, b.x) - r;
  box.y0 = MIN(a.y, b.y) - r;
  box.x1 = MAX(a.x, b.x) + r + 1;
  box.y1 = MAX(a.y, b.y) + r + 1;

  return box;
}

/* the canvas box the lasso or path's points, drawn as thin lines, cover */
box_t painting_points_box(const painting_task_t *pt)
{
  box_t drag = BOX_INIT;
  int   i;
  box_t box;

  for (i = 0; i < pt->nlasso; i++)
  {
    box = painting_span_box(pt, pt->lasso[i], pt->lasso[i]);
    box_union(&drag, &box, &drag);
  }

  return drag;
}

/* Shift adds the new area to the selection, Alt takes it away, otherwise it
 * replaces it */
paintingdoc_selop_t painting_selop(const painting_task_t *pt)
{
  if (pt->mods & wuss_KEY_MOD_SHIFT)
    return paintingdoc_SELOP_ADD;
  if (pt->mods & wuss_KEY_MOD_ALT)
    return paintingdoc_SELOP_SUBTRACT;
  return paintingdoc_SELOP_REPLACE;
}

/* finish a selection drag: the new area replaces, joins or leaves the
 * selection, and all that the ants and the drag's own outline covered is
 * repainted */
void painting_select_commit(painting_task_t *pt, point_t p)
{
  box_t               old, now, drag;
  paintingdoc_selop_t op;
  box_t               box;
  point_t             pts[PAINTING_ELLIPSE_POINTS];
  int                 i;
  double              a;

  old      = paintingdoc_selection_bounds(pt->doc);
  pt->last = p;
  op       = painting_selop(pt);

  if (pt->tool == painting_TOOL_SELECT ||
      pt->tool == painting_TOOL_SELECT_ELLIPSE)
  {
    drag = painting_band_box(pt);

    box.x0 = MIN(pt->anchor.x, p.x);
    box.y0 = MIN(pt->anchor.y, p.y);
    box.x1 = MAX(pt->anchor.x, p.x) + 1;
    box.y1 = MAX(pt->anchor.y, p.y) + 1;

    if (pt->anchor.x == p.x && pt->anchor.y == p.y)
    {
      /* a plain click drops the selection; one with a modifier, or during a
       * mask edit, is ignored */
      if (op == paintingdoc_SELOP_REPLACE &&
          !paintingdoc_mask_editing(pt->doc))
        paintingdoc_select_none(pt->doc);
    }
    else if (pt->tool == painting_TOOL_SELECT)
    {
      paintingdoc_select_rect(pt->doc, box, op);
    }
    else
    {
      /* the ellipse through the outer pixels' centres, as a polygon */
      for (i = 0; i < PAINTING_ELLIPSE_POINTS; i++)
      {
        a      = i * 8 * atan(1.0) / PAINTING_ELLIPSE_POINTS;
        pts[i] = POINT((int) floor((box.x0 + box.x1 - 1) / 2.0 +
                                   (box.x1 - 1 - box.x0) / 2.0 * cos(a) + 0.5),
                       (int) floor((box.y0 + box.y1 - 1) / 2.0 +
                                   (box.y1 - 1 - box.y0) / 2.0 * sin(a) + 0.5));
      }
      paintingdoc_select_poly(pt->doc, pts, PAINTING_ELLIPSE_POINTS, op);
    }
  }
  else
  {
    drag = painting_points_box(pt);
    paintingdoc_select_poly(pt->doc, pt->lasso, pt->nlasso, op);
    pt->nlasso = 0;
  }

  now = paintingdoc_selection_bounds(pt->doc);

  /* a mask reaches past the selection's bounds */
  if (paintingdoc_mask(pt->doc) != NULL)
    wuss_window_invalidate_visible(pt->base.window);

  painting_invalidate_box(pt, &old);
  painting_invalidate_box(pt, &now);
  painting_invalidate_box(pt, &drag);
}

result_t painting_draw_mask(const painting_task_t *pt,
                            screen_t              *scr,
                            int                    ox,
                            int                    oy)
{
  result_t        rc;
  const bitmap_t *mask;
  int             s;
  box_t           b;
  box_t           canvas;
  int             step;
  size2d_t        size;
  bitmap_t        tint;
  uint32_t       *pixels;
  int             y;
  const uint8_t  *m;
  int             x;
  screen_scale_t  scale;
  size2d_t        dst_sz;
  box_t           dst;

  mask = paintingdoc_mask(pt->doc);
  if (mask == NULL || box_is_empty(&scr->clip))
    return result_OK;

  /* the canvas pixels under the clip */
  s      = pt->scale;
  b.x0   = screen_scale_to_src(scr->clip.x0 - ox, s, 100);
  b.y0   = screen_scale_to_src(scr->clip.y0 - oy, s, 100);
  b.x1   = screen_scale_to_src(scr->clip.x1 - 1 - ox, s, 100) + 1;
  b.y1   = screen_scale_to_src(scr->clip.y1 - 1 - oy, s, 100) + 1;
  canvas = (box_t) BOX_POS_SIZE(0, 0, mask->size.w, mask->size.h);
  if (box_intersection(&b, &canvas, &b))
    return result_OK;

  /* align the origin down so b.x0 * s and b.y0 * s are exact multiples of
   * 100 and the scaled blit stays in phase with the canvas */
  step  = 100 / gcd(s, 100);
  b.x0 -= b.x0 % step;
  b.y0 -= b.y0 % step;

  /* ponytail: a tint bitmap per redraw; keep one if mask edits drag */
  size = SIZE2D(b.x1 - b.x0, b.y1 - b.y0);
  rc   = bitmap_create(NULL, &tint, size, pixelfmt_bgra8888, NULL);
  if (rc != result_OK)
    return rc;

  /* red, at half strength where nothing is selected */
  pixels = tint.base;
  for (y = 0; y < size.h; y++)
  {
    m = (const uint8_t *) mask->base + (size_t) (b.y0 + y) * mask->rowbytes +
        b.x0;
    for (x = 0; x < size.w; x++)
      pixels[(size_t) y * size.w + x] = ((uint32_t) (255 - m[x]) >> 1) << 24 |
                                        0x00FF0000u;
  }

  scale.xmul = scale.ymul = s;
  scale.xdiv = scale.ydiv = 100;
  dst_sz     = displaymenu_scaled_size(size, s);
  dst        = (box_t) BOX_POS_SIZE(ox + b.x0 * s / 100,
                                    oy + b.y0 * s / 100,
                                    dst_sz.w, dst_sz.h);
  rc         = screen_copy_bitmap_scaled(scr, &dst, &tint, &scale);

  free(pixels);
  return rc;
}

/* the marching ants: a one canvas pixel outline of black and white dashes
 * round the selection, drawn over the canvas and shifted along by ants_phase.
 * Zoomed in, each outline pixel is a block with dashes phased in canvas
 * pixels; zoomed out, dashes are phased in window pixels so they stay crisp */
void painting_draw_ants(const painting_task_t *pt,
                        screen_t              *scr,
                        int                    ox,
                        int                    oy)
{
  const box_t   *spans;
  int            n;
  pixelfmt_any_t black, white;
  int            s;
  int            lo, hi, mid;
  int            wy0, wy1;
  int            i;
  int            py0, py1, y0, y1;
  int            cx;
  int            wx0, wx1;
  int            px0, px1, x0, x1;
  int            phase;
  pixelfmt_any_t ant;
  int            y, x;

  spans = paintingdoc_selection_outline(pt->doc, &n);

  /* resolve the colours once: per pixel it is a palette search on a
   * paletted screen */
  black = screen_colour_to_pixel(scr, colour_rgb(0x00, 0x00, 0x00));
  white = screen_colour_to_pixel(scr, colour_rgb(0xFF, 0xFF, 0xFF));

  s = pt->scale;

  /* the spans run down the rows, so skip straight to the first in the clip */
  lo = 0;
  hi = n;
  while (lo < hi)
  {
    mid = (lo + hi) / 2;
    screen_scale_span(spans[mid].y0, s, 100, &wy0, &wy1);
    if (oy + wy1 <= scr->clip.y0)
      lo = mid + 1;
    else
      hi = mid;
  }

  for (i = lo; i < n; i++)
  {
    screen_scale_span(spans[i].y0, s, 100, &wy0, &wy1);
    py0 = oy + wy0;
    if (py0 >= scr->clip.y1)
      break;

    py1 = oy + wy1;
    y0  = MAX(py0, scr->clip.y0);
    y1  = MIN(py1, scr->clip.y1);

    /* ponytail: steps every canvas pixel of the span, clipped or not;
     * start from the clip's edge if wide zoomed selections crawl */
    for (cx = spans[i].x0; cx < spans[i].x1; cx++)
    {
      screen_scale_span(cx, s, 100, &wx0, &wx1);
      px0 = ox + wx0;
      px1 = ox + wx1;
      x0  = MAX(px0, scr->clip.x0);
      x1  = MIN(px1, scr->clip.x1);
      if (x0 >= x1)
        continue;

      phase = s < 100 ? wx0 + wy0 : cx + spans[i].y0;
      ant   = ((phase - pt->ants_phase) & 7) < 4 ? black : white;
      for (y = y0; y < y1; y++)
        for (x = x0; x < x1; x++)
          screen_set_pixel_value(scr, x, y, ant);
    }
  }
}

/* redraw where the ants march. the canvas under them needs no repaint, so
 * rather than the selection's whole bounds this redraws the tiles of a grid
 * laid over it that the outline crosses: the tiles in each grid row are
 * joined into runs and a run stretched down over the rows below with the
 * same run. the grid coarsens until that fits in PAINTING_ANTS_BOXES, as
 * wuss tracks only a few dirty boxes */
void painting_invalidate_ants(painting_task_t *pt)
{
  box_t         bounds;
  const box_t  *spans;
  int           n, nboxes, g, tw, th;
  unsigned int  rtw, rth;
  unsigned char hit[PAINTING_ANTS_GRID][PAINTING_ANTS_GRID];
  int           i, r, cn, c, c1, j;
  box_t         run;
  box_t         boxes[PAINTING_ANTS_BOXES + 1];

  bounds = paintingdoc_selection_bounds(pt->doc);
  spans  = paintingdoc_selection_outline(pt->doc, &n);
  nboxes = 0;

  for (g = PAINTING_ANTS_GRID; g > 1; g /= 2)
  {
    tw = DIVIDE_ROUNDING_UP(bounds.x1 - bounds.x0, g);
    th = DIVIDE_ROUNDING_UP(bounds.y1 - bounds.y0, g);

    /* every span shares these divisors, so divide by reciprocal */
    rtw = DIV_RECIP(tw);
    rth = DIV_RECIP(th);

    memset(hit, 0, sizeof(hit));
    for (i = 0; i < n; i++)
    {
      r  = div_recip(spans[i].y0 - bounds.y0, th, rth);
      cn = div_recip(spans[i].x1 - 1 - bounds.x0, tw, rtw);
      for (c = div_recip(spans[i].x0 - bounds.x0, tw, rtw); c <= cn; c++)
        hit[r][c] = 1;
    }

    nboxes = 0;
    for (r = 0; r < g && nboxes <= PAINTING_ANTS_BOXES; r++)
      for (c = 0; c < g && nboxes <= PAINTING_ANTS_BOXES; c = c1)
      {
        for (c1 = c; c1 < g && hit[r][c1] == hit[r][c]; c1++)
          ;
        if (!hit[r][c])
          continue;

        run.x0 = bounds.x0 + c * tw;
        run.y0 = bounds.y0 + r * th;
        run.x1 = MIN(bounds.x0 + c1 * tw, bounds.x1);
        run.y1 = MIN(bounds.y0 + (r + 1) * th, bounds.y1);

        for (j = 0; j < nboxes; j++)
          if (boxes[j].x0 == run.x0 && boxes[j].x1 == run.x1 &&
              boxes[j].y1 == run.y0)
            break;

        if (j < nboxes)
          boxes[j].y1 = run.y1;
        else
          boxes[nboxes++] = run; /* one past the limit means too many */
      }

    if (nboxes <= PAINTING_ANTS_BOXES)
      break;
  }

  if (g == 1)
  {
    painting_invalidate_box(pt, &bounds);
    return;
  }

  for (j = 0; j < nboxes; j++)
    painting_invalidate_box(pt, &boxes[j]);
}

/* painting_copy_fn_t: a rect, ellipse or line from a to b */
static box_t painting_band_copy(painting_task_t *pt,
                                int              k,
                                point_t          a,
                                point_t          b)
{
  colour_t colour;

  NOT_USED(k);

  colour = painting_stroke_colour(pt);

  if (pt->tool == painting_TOOL_RECT || pt->tool == painting_TOOL_RECT_FILL)
    return paintingdoc_rect(pt->doc, a, b, pt->size,
                         pt->tool == painting_TOOL_RECT_FILL, colour);

  if (pt->tool == painting_TOOL_ELLIPSE ||
      pt->tool == painting_TOOL_ELLIPSE_FILL)
    return paintingdoc_ellipse(pt->doc, a, b, pt->size,
                               pt->tool == painting_TOOL_ELLIPSE_FILL, colour);

  return paintingdoc_stroke(pt->doc, a, b, pt->size, colour);
}

/* draw the finished rubber band into the canvas */
box_t painting_band_commit(painting_task_t *pt)
{
  point_t                a, b;
  colour_t               ramp[256];
  int                    i;
  colour_t               base[256];
  const tonemap_table_t *tables[4];
  int                    k;
  colour_t               c;

  painting_band_ends(pt, &a, &b);

  /* SELECT runs from fg to bg, or along the ramp, ADJUST the other way. the
   * tone map moves each channel's position along it. reflected, it runs
   * there in the first half and back in the second. it fills the whole
   * selection, so has no copies */
  if (pt->tool == painting_TOOL_GRADIENT)
  {
    if (pt->use_ramp)
      colourspace_ramp(pt->ramp, pt->nramp, ramp, 256, pt->blend);
    else
      for (i = 0; i < 256; i++)
        ramp[i] = colour_mix_rgba(pt->fg, pt->bg, i, 255);

    if (pt->use_tone && pt->tone != NULL)
    {
      memcpy(base, ramp, sizeof(base));
      tonemap_get_tables(pt->tone, &tables[0], &tables[1], &tables[2],
                         &tables[3]);
      for (i = 0; i < 256; i++)
      {
        ramp[i].primary = 0;
        for (k = 0; k < 4; k++)
          ramp[i].primary |= base[tables[k]->level[i]].primary &
                             (0xffu << (8 * k));
      }
    }

    /* reverse before reflecting, as a reflected ramp is symmetric */
    if (pt->held == wuss_BUTTON_ADJUST)
      for (i = 0; i < 128; i++)
      {
        c             = ramp[i];
        ramp[i]       = ramp[255 - i];
        ramp[255 - i] = c;
      }

    if (pt->reflect)
    {
      memcpy(base, ramp, sizeof(base));
      for (i = 0; i < 128; i++)
      {
        ramp[i]       = base[i * 255 / 127];
        ramp[255 - i] = ramp[i];
      }
    }

    return paintingdoc_gradient(pt->doc, a, b, ramp, pt->gradient);
  }

  if (pt->tool == painting_TOOL_LINE &&
      paintingdoc_checkpoint(pt->doc) != result_OK)
    return (box_t) BOX_INIT; /* no undo step, so no line */

  return painting_copies(pt, painting_band_copy, a, b);
}

/* place the lifted selection under p: a SELECT drag moves it, leaving bg
 * behind, and an ADJUST drag copies it */
box_t painting_place(painting_task_t *pt, point_t p)
{
  return paintingdoc_place(pt->doc, p.x - pt->anchor.x, p.y - pt->anchor.y,
                           pt->held == wuss_BUTTON_ADJUST ? NULL : &pt->bg);
}

#endif /* WUSS_APP */
