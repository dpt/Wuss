/* wuss/tasks/painting/painting-tools.h -- Painting's tools */

#ifndef TASKS_PAINTING_TOOLS_H
#define TASKS_PAINTING_TOOLS_H

#ifdef WUSS_APP

#include <stdint.h>

#include "base/utils.h"
#include "framebuf/screen.h"
#include "geom/box.h"
#include "geom/point.h"

#include "painting.h"

/* what the current tool does: rubber-band, select, draw a path or collect
 * the points dragged through */
int painting_is_rubber_band(const painting_task_t *pt);
int painting_is_selector(const painting_task_t *pt);
int painting_is_path(const painting_task_t *pt);
int painting_collects_points(const painting_task_t *pt);
int painting_is_stabilised(const painting_task_t *pt);

/* start the stabiliser at p, then the stabilised point for the pointer at p */
void painting_steady_reset(painting_task_t *pt, point_t p);
point_t painting_steady(painting_task_t *pt, point_t p);

/* the rubber band's ends, given the keys held */
void painting_band_ends(const painting_task_t *pt, point_t *a, point_t *b);

/* grow the lasso's path by p; false if out of memory */
int painting_lasso_add(painting_task_t *pt, point_t p);

/* the first window offset that samples canvas pixel c at scale percent:
 * ceil(c * scale / 100), matching screen_copy_bitmap_scaled's scale_map */
static inline int painting_to_view(int c, int scale)
{
  int64_t n;

  n = -((int64_t) c * scale);
  return (int) (-FLOOR_DIV(n, 100));
}

/* the canvas pixel sampled at window offset d at scale percent:
 * floor(d * 100 / scale), matching screen_copy_bitmap_scaled's scale_map */
static inline int painting_from_view(int d, int scale)
{
  int64_t n;

  n = (int64_t) d * 100;
  return (int) FLOOR_DIV(n, scale);
}

/* the window span [p0, p1) covering canvas pixel c at scale percent. below
 * 100% some canvas pixels are skipped by the blit, so each maps to one
 * window pixel and single-pixel features (such as marching ants) stay
 * visible */
static inline void painting_pixel_span(int  c,
                                       int  scale,
                                       int *p0,
                                       int *p1)
{
  if (scale >= 100)
  {
    *p0 = painting_to_view(c, scale);
    *p1 = painting_to_view(c + 1, scale);
  }
  else
  {
    *p0 = painting_to_view(c + 1, scale) - 1;
    *p1 = *p0 + 1;
  }
}

/* the window offset at the centre of canvas pixel c at scale percent */
static inline int painting_pixel_centre(int c, int scale)
{
  int p0, p1;

  painting_pixel_span(c, scale, &p0, &p1);
  return p0 + (p1 - p0) / 2;
}

/* the box covering a and b, with room for a line a few pixels wide */
box_t painting_span_box(const painting_task_t *pt, point_t a, point_t b);

/* redraw a box of the canvas */
void painting_invalidate_box(painting_task_t *pt, const box_t *box);

/* the colour a stroke in progress paints */
colour_t painting_stroke_colour(const painting_task_t *pt);

/* paint a freehand segment, or spray, returning the dirty box */
box_t painting_stroke_segment(painting_task_t *pt, point_t a, point_t b);
box_t painting_spray(painting_task_t *pt, point_t p);

/* flood fill at p, or draw the path through the lasso's points, returning
 * the dirty box. these, the freehand tools and the rubber band's shapes and
 * line paint every copy that symmetry has on */
box_t painting_fill(painting_task_t *pt, point_t p);
box_t painting_path_commit(painting_task_t *pt);

/* the canvas boxes the rubber band, and the lasso or path's points, cover */
box_t painting_band_box(const painting_task_t *pt);
box_t painting_points_box(const painting_task_t *pt);

/* the selection operation the keys held ask for */
paintingdoc_selop_t painting_selop(const painting_task_t *pt);

/* finish a selection drag at p */
void painting_select_commit(painting_task_t *pt, point_t p);

/* draw the marching ants round the selection, the canvas at (ox, oy) */
void painting_draw_ants(const painting_task_t *pt,
                        screen_t              *scr,
                        int                    ox,
                        int                    oy);

/* during a mask edit, tint red the canvas pixels the mask leaves out, the
 * more so the less selected, the canvas at (ox, oy) */
result_t painting_draw_mask(const painting_task_t *pt,
                            screen_t              *scr,
                            int                    ox,
                            int                    oy);

/* redraw where the ants march, for their next step */
void painting_invalidate_ants(painting_task_t *pt);

/* draw the finished rubber band into the canvas, returning the dirty box */
box_t painting_band_commit(painting_task_t *pt);

/* place the lifted selection under p, returning the dirty box */
box_t painting_place(painting_task_t *pt, point_t p);

#endif /* WUSS_APP */

#endif /* TASKS_PAINTING_TOOLS_H */
