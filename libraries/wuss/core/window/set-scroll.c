/* wuss/window/set-scroll.c -- wuss - minimal window manager */

#include "../impl.h"

void wuss__slide_content(wuss_window_t *window,
                         const box_t   *area,
                         int            dx,
                         int            dy)
{
  box_t stale[WUSS_MAX_DIRTY];
  box_t clean[WUSS_MAX_INVALIDATE_PIECES];
  box_t src[WUSS_MAX_INVALIDATE_PIECES];
  box_t copied[WUSS_MAX_INVALIDATE_PIECES];
  box_t dirty[WUSS_MAX_INVALIDATE_PIECES];
  int   nstale, nclean, nsrc, ncopied, ndirty, i, overflow;

  /* the pixels at a hidden window's place belong to other windows */
  if (window->flags & wuss_WINDOW_HIDDEN)
    return;

  wuss__drag_pre_blit(window->wuss, area);

  /* Any part of the area already sitting in the dirty list holds stale pixels
   * (e.g. the strip exposed by an earlier scroll this frame, not yet
   * redrawn): a wheel spin can deliver several scrolls before wuss_redraw_dirty
   * runs, and the blit below is a framebuffer memmove -- feeding it a stale
   * source would smear that stale content into the interior. Collect those
   * regions and exclude them from the blit source further down. */
  nstale = 0;
  for (i = 0; i < window->wuss->dirty.n; i++)
    if (box_intersects(&window->wuss->dirty.box[i], area))
      stale[nstale++] = window->wuss->dirty.box[i];

  /* The valid blit source is the area minus whatever windows above it
   * were covering (those areas hold occluder pixels, not this window's),
   * minus the stale regions collected above. wuss__blit_pieces then clips
   * each destination against the occluders too. Each subtract can split a
   * piece into up to four bands, so this can overflow the piece budget on a
   * badly fragmented window -- treat that as "no safe fast path". */
  nclean   = wuss__clip_to_visible(window, area, clean, 0);
  nsrc     = 0;
  overflow = 0;
  for (i = 0; i < nclean; i++)
  {
    box_t kept[WUSS_MAX_INVALIDATE_PIECES];
    int   nkept, k;

    nkept = wuss__subtract_boxes(&clean[i], stale, nstale, kept, 0);
    for (k = 0; k < nkept; k++)
    {
      if (nsrc == WUSS_MAX_INVALIDATE_PIECES)
      {
        overflow = 1;
        break;
      }
      src[nsrc++] = kept[k];
    }
    if (overflow)
      break;
  }

  if (!overflow &&
      wuss__blit_pieces(window, src, nsrc, dx, dy, area, copied, &ncopied))
  {
    /* Repaint the area minus what the blit reused, each survivor
     * clipped to this window's visible area: parts that were behind an
     * occluder still show the occluder's own correct pixels, so leaving
     * them out keeps the slide from redrawing the occluding window. */
    ndirty = wuss__subtract_boxes(area, copied, ncopied, dirty, 1);
    for (i = 0; i < ndirty; i++)
      wuss__invalidate_clipped(window, &dirty[i]);
    return;
  }

  /* fast path unavailable (piece budget overflowed, or wuss__blit_pieces
   * found no safe blit): repaint the whole area */
  logf_warning("wuss__slide_content: blit fast path failed, repainting the "
               "whole area (overflow=%d)", overflow);
  wuss__invalidate_clipped(window, area);
}

void wuss_window_set_scroll(wuss_window_t *window, point_t p)
{
  box_t content;
  int   dx, dy;

  dx = p.x - window->scroll.x;
  dy = p.y - window->scroll.y;
  if (dx == 0 && dy == 0)
    return;

  window->scroll = p;

  wuss__content_box(window, &content);
  wuss__slide_content(window, &content, -dx, -dy);
  wuss__overlay_repaint(window, &content, -dx, -dy);

  /* the scrollbar sausage position depends on scroll, so its well needs
   * redrawing too -- content invalidation alone never touches it */
  wuss__chrome_repaint_scroll(window, dx, dy);
}
