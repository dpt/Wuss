/* wuss/furniture/scroll-box.c -- wuss - minimal window manager */

/* The vertical and horizontal scrollbars are the same layout transposed: a
 * fixed-breadth strip down the right / along the bottom of the visible box,
 * an arrow at each end and the well between them, with a proportional sausage
 * in the well. Everything here is written once against a "horizontal" flag;
 * the wuss__vscroll_ / wuss__hscroll_ entry points are thin wrappers that pin
 * the flag, for the furniture element table. */

#include "../core/types.h"
#include "../core/geometry.h"

/* The scrollbar strip: full breadth, running between the titlebar (v) or left
 * outline (h) and the resize corner. "long" axis is y when vertical, x when
 * horizontal.
 *
 * The far end stops short of the bottom-right corner (a seam then a
 * size x size square) only when something actually owns that corner: a
 * resize icon, or -- for the horizontal strip -- the vertical scrollbar it
 * would otherwise draw over. With neither present the strip runs to the
 * outline. This must match scroll_strip_hit's far-end rule so the drawn
 * strip and its hit region agree. */
static void scroll_strip(const wuss_window_t *window,
                         int                  horizontal,
                         box_t               *out)
{
  box_t titlebar;
  int   outline_px, size, has_resize, has_vscroll;

  outline_px  = wuss__outline_px(window);
  size        = wuss__button_size(window);
  has_resize  = (window->flags & wuss_WINDOW_RESIZE) != 0;
  has_vscroll = (window->flags & wuss_WINDOW_VSCROLL) != 0;

  if (horizontal)
  {
    out->y1 = window->visible.y1 - outline_px;
    out->y0 = out->y1 - size;
    out->x0 = window->visible.x0 + outline_px;
    out->x1 = (has_resize || has_vscroll)
            ? window->visible.x1 - outline_px - size - WUSS_DIVIDER_PX /* seam then resize corner */
            : window->visible.x1 - outline_px;
  }
  else
  {
    out->x1 = window->visible.x1 - outline_px;
    out->x0 = out->x1 - size;
    wuss__titlebar_box(window, &titlebar);
    out->y0 = titlebar.y1;
    out->y1 = has_resize
            ? window->visible.y1 - outline_px - size - WUSS_DIVIDER_PX /* seam then resize corner */
            : window->visible.y1 - outline_px;
  }
}

/* The scrollbar strip's HIT box: as scroll_strip, but grown so it tiles the
 * outline band and the divider seam that the drawn strip leaves for the
 * outline / interior rule.
 *
 *  - breadth (cross axis) grows out to the visible edge it hugs;
 *  - the content-facing inner edge moves in by WUSS_DIVIDER_PX to the content
 *    edge, swallowing the seam;
 *  - the far (resize-corner) end: the VERTICAL strip owns the bottom-right
 *    corner whenever there is no resize icon; the HORIZONTAL strip stops short
 *    of the corner whenever either a resize icon OR a vertical scrollbar is
 *    present, so the drawn-over-nothing overlap at the corner is avoided and
 *    the tiling stays gap-free. */
static void scroll_strip_hit(const wuss_window_t *window,
                             int                  horizontal,
                             box_t               *out)
{
  point_t carve;
  box_t   titlebar;
  int     outline_px, size, has_resize, has_vscroll;

  outline_px  = wuss__outline_px(window);
  size        = wuss__button_size(window);
  has_resize  = (window->flags & wuss_WINDOW_RESIZE) != 0;
  has_vscroll = (window->flags & wuss_WINDOW_VSCROLL) != 0;
  wuss__furniture_carve_for(window->flags, size, &carve);

  if (horizontal)
  {
    out->y1 = window->visible.y1;
    out->y0 = window->visible.y1 - outline_px - carve.y; /* = content bottom edge */
    out->x0 = window->visible.x0;
    out->x1 = (has_resize || has_vscroll)
            ? window->visible.x1 - outline_px - size
            : window->visible.x1;
  }
  else
  {
    out->x1 = window->visible.x1;
    out->x0 = window->visible.x1 - outline_px - carve.x; /* = content right edge */
    wuss__titlebar_box(window, &titlebar);
    out->y0 = titlebar.y1;
    out->y1 = has_resize
            ? window->visible.y1 - outline_px - size
            : window->visible.y1;
  }
}

/* One "size"-long slice off an end of "strip" along its long axis: the near
 * end (up / left arrow) when far_end is 0, the far end (down / right arrow)
 * when far_end is 1. The cross axis spans the whole strip. */
static void scroll_end_slice(const box_t *strip,
                             int          horizontal,
                             int          far_end,
                             int          size,
                             box_t       *out)
{
  *out = *strip;

  if (horizontal)
  {
    if (far_end)
      out->x0 = strip->x1 - size;
    else
      out->x1 = strip->x0 + size;
  }
  else
  {
    if (far_end)
      out->y0 = strip->y1 - size;
    else
      out->y1 = strip->y0 + size;
  }
}

/* The well: "strip" with a "size"-long arrow slice removed from each end. */
static void scroll_middle_slice(const box_t *strip,
                                int          horizontal,
                                int          size,
                                box_t       *out)
{
  *out = *strip;

  if (horizontal)
  {
    out->x0 = strip->x0 + size;
    out->x1 = strip->x1 - size;
  }
  else
  {
    out->y0 = strip->y0 + size;
    out->y1 = strip->y1 - size;
  }
}

/* The well as a standalone call: strip, then middle slice, without the
 * caller threading "size" through. The middle slice is carved back by the
 * arrow size plus a one-pixel divider gap at each end, so the arrow keeps
 * its full size x size footprint and the dividing rule occupies its own row
 * rather than overpainting the arrow's last row. */
static void scroll_well(const wuss_window_t *window,
                        int                  horizontal,
                        box_t               *out)
{
  box_t strip;

  scroll_strip(window, horizontal, &strip);
  scroll_middle_slice(&strip, horizontal, wuss__button_size(window) + WUSS_DIVIDER_PX, out);
}

/* The sausage's travel: shared by the drawn sausage and the drag maths
 * (wuss__furniture_drag_sausage) so a drag follows the pointer 1:1. */
void wuss__scroll_track(const wuss_window_t  *window,
                        int                   horizontal,
                        wuss__scroll_track_t *out)
{
  box_t content;
  int   well_px;

  scroll_well(window, horizontal, &out->well);
  wuss__content_box(window, &content);

  if (horizontal)
  {
    well_px      = out->well.x1 - out->well.x0;
    out->content = content.x1 - content.x0;
    out->doc     = window->doc.w;
  }
  else
  {
    well_px      = out->well.y1 - out->well.y0;
    out->content = content.y1 - content.y0;
    out->doc     = window->doc.h;
  }

  /* Leave a cosmetic gap at each end of the well; drop it if the well is
   * too short to spare two gaps plus a minimum sausage. */
  out->end_gap  = (well_px > 2 * WUSS_SCROLL_END_GAP + WUSS_MIN_SAUSAGE) ? WUSS_SCROLL_END_GAP : 0;
  out->track_px = well_px - 2 * out->end_gap;

  out->doc = MAX(out->doc, out->content);
}

/* The sausage: a proportional handle in the well, offset by the scroll
 * position. */
void wuss__scroll_sausage_box(const wuss_window_t *window,
                              int                  horizontal,
                              box_t               *out)
{
  wuss__scroll_track_t t;
  int                  sausage_px, sausage_lo, inset, scroll;

  wuss__scroll_track(window, horizontal, &t);

  sausage_px = (t.doc > 0) ? t.track_px * t.content / t.doc : t.track_px;
  sausage_px = CLAMP(sausage_px, WUSS_MIN_SAUSAGE, MAX(WUSS_MIN_SAUSAGE, t.track_px));

  scroll = horizontal ? window->scroll.x : window->scroll.y;

  if (t.doc > t.content && t.track_px > sausage_px)
    sausage_lo = t.end_gap + (t.track_px - sausage_px) * scroll / (t.doc - t.content);
  else
    sausage_lo = t.end_gap;

  if (horizontal)
  {
    /* Inset the sausage from the well's long edges, but only while that
     * leaves something to draw: a tiny titlebar font can make the well
     * narrower than two insets, which would invert the box. */
    inset = (t.well.y1 - t.well.y0 > 2 * WUSS_SCROLL_INSET) ? WUSS_SCROLL_INSET : 0;
    out->y0 = t.well.y0 + inset;
    out->y1 = t.well.y1 - inset;
    out->x0 = t.well.x0 + sausage_lo;
    out->x1 = out->x0 + sausage_px;
  }
  else
  {
    inset = (t.well.x1 - t.well.x0 > 2 * WUSS_SCROLL_INSET) ? WUSS_SCROLL_INSET : 0;
    out->x0 = t.well.x0 + inset;
    out->x1 = t.well.x1 - inset;
    out->y0 = t.well.y0 + sausage_lo;
    out->y1 = out->y0 + sausage_px;
  }
}

/* ----- vertical scrollbar ------------------------------------------------ */

void wuss__vscroll_up_box(const wuss_window_t *window, box_t *out)
{
  box_t strip;

  scroll_strip(window, 0, &strip);
  scroll_end_slice(&strip, 0, 0, wuss__button_size(window), out);
}

void wuss__vscroll_down_box(const wuss_window_t *window, box_t *out)
{
  box_t strip;

  scroll_strip(window, 0, &strip);
  scroll_end_slice(&strip, 0, 1, wuss__button_size(window), out);
}

void wuss__vscroll_well_box(const wuss_window_t *window, box_t *out)
{
  scroll_well(window, 0, out);
}

void wuss__vscroll_up_hit_box(const wuss_window_t *window, box_t *out)
{
  box_t strip;

  scroll_strip_hit(window, 0, &strip);
  scroll_end_slice(&strip, 0, 0, wuss__button_size(window), out);
}

void wuss__vscroll_down_hit_box(const wuss_window_t *window, box_t *out)
{
  box_t strip;

  scroll_strip_hit(window, 0, &strip);
  scroll_end_slice(&strip, 0, 1, wuss__button_size(window), out);
}

void wuss__vscroll_well_hit_box(const wuss_window_t *window, box_t *out)
{
  box_t strip;

  scroll_strip_hit(window, 0, &strip);
  scroll_middle_slice(&strip, 0, wuss__button_size(window), out);
}

/* ----- horizontal scrollbar -------------------------------------------- */

void wuss__hscroll_left_box(const wuss_window_t *window, box_t *out)
{
  box_t strip;

  scroll_strip(window, 1, &strip);
  scroll_end_slice(&strip, 1, 0, wuss__button_size(window), out);
}

void wuss__hscroll_right_box(const wuss_window_t *window, box_t *out)
{
  box_t strip;

  scroll_strip(window, 1, &strip);
  scroll_end_slice(&strip, 1, 1, wuss__button_size(window), out);
}

void wuss__hscroll_well_box(const wuss_window_t *window, box_t *out)
{
  scroll_well(window, 1, out);
}

void wuss__hscroll_left_hit_box(const wuss_window_t *window, box_t *out)
{
  box_t strip;

  scroll_strip_hit(window, 1, &strip);
  scroll_end_slice(&strip, 1, 0, wuss__button_size(window), out);
}

void wuss__hscroll_right_hit_box(const wuss_window_t *window, box_t *out)
{
  box_t strip;

  scroll_strip_hit(window, 1, &strip);
  scroll_end_slice(&strip, 1, 1, wuss__button_size(window), out);
}

void wuss__hscroll_well_hit_box(const wuss_window_t *window, box_t *out)
{
  box_t strip;

  scroll_strip_hit(window, 1, &strip);
  scroll_middle_slice(&strip, 1, wuss__button_size(window), out);
}
