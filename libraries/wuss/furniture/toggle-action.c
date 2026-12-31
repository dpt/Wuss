/* wuss/furniture/toggle-action.c -- wuss - minimal window manager */

#include "base/utils.h"

#include "../core/types.h"
#include "../core/dispatch.h"
#include "../core/geometry.h"
#include "../core/invalidate.h"
#include "../core/windows.h"

void wuss__furniture_toggle_size(wuss_window_t *window, int safe)
{
  box_t before, before_content, area, new_visible, dirty, blit_src;
  box_t src[WUSS_MAX_INVALIDATE_PIECES];
  box_t copied[WUSS_MAX_INVALIDATE_PIECES];
  int   grow, dx, dy, blitted, scroll_reclamped, nsrc, ncopied;

  before = window->visible;
  wuss__content_box(window, &before_content);
  scroll_reclamped = 0;

  /* the area to fill: the whole screen, or with "safe" the safe area that
   * wuss_window_create_at places windows in, clear of the icon bar */
  area.x0 = 0;
  area.y0 = 0;
  area.x1 = window->wuss->scr->size.w;
  area.y1 = window->wuss->scr->size.h;
  if (safe)
  {
    area.x0 += WUSS_SAFE_INSET;
    area.y0 += WUSS_SAFE_INSET;
    area.x1 -= WUSS_SAFE_INSET;
    area.y1 -= WUSS_SAFE_INSET_BOTTOM(window->wuss);
  }

  {
    int      outline_px, titlebar_height, target_w, target_h, vis_w, vis_h, x0, y0;
    point_t  carve;
    size2d_t screen_max, min;

    outline_px      = wuss__outline_px(window);
    titlebar_height = wuss__titlebar_height(window);
    wuss__chrome_carve(window, &carve);

    /* Toggle grows the window to the whole area (not just the space left
     * from its current top-left), capped per axis at the window's own doc
     * extent -- a doc of 0 on an axis means "no cap", fill the area.
     * screen_max is the area less the outline/titlebar/scrollbar furniture
     * sitting outside the content area, floored at WUSS_MIN_CONTENT as
     * wuss__max_content_anywhere_on_screen does. */
    screen_max.w = MAX(area.x1 - area.x0 - 2 * outline_px - carve.x,
                       WUSS_MIN_CONTENT);
    screen_max.h = MAX(area.y1 - area.y0 - 2 * outline_px - titlebar_height -
                       carve.y, WUSS_MIN_CONTENT);

    target_w = window->doc.w ? MIN(window->doc.w, screen_max.w) : screen_max.w;
    target_h = window->doc.h ? MIN(window->doc.h, screen_max.h) : screen_max.h;

    /* a window with a tiny doc still needs to end up big enough to grab;
     * floor the target like drag-resize.c does, or the toggled box could be
     * smaller than WUSS_MIN_CONTENT and awkward to un-toggle. */
    wuss__min_content(window, &min);
    target_w = MAX(target_w, min.w);
    target_h = MAX(target_h, min.h);

    /* Grow while the window is short of that extent on either axis, so a
     * window shrunk by hand after growing grows again. Once it is at (or
     * beyond, e.g. full screen under a safe-area toggle) the extent on both
     * axes, revert to the size it had before growing. One with no earlier
     * size to revert to "grows" in place, which still brings it on screen. */
    grow = before_content.x1 - before_content.x0 < target_w ||
           before_content.y1 - before_content.y0 < target_h ||
           !wuss__window_toggled(window);

    if (grow)
    {
      vis_w = target_w + 2 * outline_px + carve.x;
      vis_h = target_h + titlebar_height + 2 * outline_px + carve.y;
      window->pre_toggle = window->visible;
    }
    else
    {
      vis_w = window->pre_toggle.x1 - window->pre_toggle.x0;
      vis_h = window->pre_toggle.y1 - window->pre_toggle.y0;
    }

    /* nudge the top-left by the minimum needed to fit the new box in the
     * area; a window that already fits stays put. A reverting window starts
     * from where it was before growing. */
    x0 = grow ? window->visible.x0 : window->pre_toggle.x0;
    y0 = grow ? window->visible.y0 : window->pre_toggle.y0;
    if (x0 + vis_w > area.x1)
      x0 = area.x1 - vis_w;
    if (y0 + vis_h > area.y1)
      y0 = area.y1 - vis_h;
    x0 = MAX(x0, area.x0);
    y0 = MAX(y0, area.y0);

    new_visible.x0 = x0;
    new_visible.y0 = y0;
    new_visible.x1 = x0 + vis_w;
    new_visible.y1 = y0 + vis_h;
  }

  window->visible = new_visible;
  wuss__window_set_toggled(window, grow);

  /* tell the task the box changed, as wuss_window_resize does, so content
   * that reflows to its width (e.g. a gridview) can update the doc extent
   * before scroll is clamped against it */
  wuss__notify_open(window);

  /* A reflow can shrink the doc below the box sized from the old doc (a
   * gridview gains columns, so needs fewer rows): trim the grown box back to
   * the new doc, floored like the target above. */
  if (wuss__window_toggled(window))
  {
    box_t    content;
    size2d_t min;
    int      excess;

    wuss__content_box(window, &content);
    wuss__min_content(window, &min);

    if (window->doc.w)
    {
      excess = (content.x1 - content.x0) - MAX(window->doc.w, min.w);
      if (excess > 0)
        window->visible.x1 -= excess;
    }

    if (window->doc.h)
    {
      excess = (content.y1 - content.y0) - MAX(window->doc.h, min.h);
      if (excess > 0)
        window->visible.y1 -= excess;
    }
  }

  {
    point_t new_scroll;

    new_scroll = wuss__scroll_clamp(window, window->scroll);
    if (new_scroll.x != window->scroll.x || new_scroll.y != window->scroll.y)
    {
      box_t content;

      /* Don't route this through wuss_window_set_scroll: its topmost
       * live-blit-and-shift optimization assumes the screen already shows
       * this window's content at the old scroll offset, which holds for a
       * genuine scroll but not here -- the window has just been resized and
       * nothing below has repainted yet, so that blit would shift whatever
       * currently happens to be on screen (stale furniture/background
       * pixels included) into the new content area instead of the
       * document. Just store the clamped value and invalidate the content
       * box outright, so the redraw this triggers draws it correctly at
       * the new offset. */
      window->scroll = new_scroll;
      wuss__content_box(window, &content);
      wuss__invalidate_clipped(window, &content);
      scroll_reclamped = 1;
    }
  }

  /* Only the *content* pixels are anchored-position rendering that can just
   * be slid; the furniture (titlebar, outline, scrollbars) reflows to the
   * window's new size and position, so it must never be part of the blit --
   * blitting it would drag a stale titlebar/scrollbar strip into what is
   * now interior content. Blit the old content box to where it now sits
   * (shifted by the top-left delta; dx==dy==0 for a pure grow-in-place),
   * then repaint the newly-exposed content, the vacated region and all the
   * furniture. Topmost-among-visible-windows only (nothing above it that can
   * occlude, so no occluder pixels to preserve or step on) and only when the
   * screen format can blit. A hidden window (e.g. a borrowed dialogue leaf)
   * sitting above in z_order occludes nothing -- see zorder_get_cut in
   * invalidate.c -- so it must not block the fast path here either; skip
   * past any such window when looking for what is really on top. Skipped
   * when the toggle re-clamped scroll: the whole new content box is already
   * invalidated above at the corrected offset. */
  dx      = window->visible.x0 - before.x0;
  dy      = window->visible.y0 - before.y0;
  blitted = 0;

  if (!scroll_reclamped && !(window->flags & wuss_WINDOW_NO_RESIZE_BLIT))
  {
    wuss_window_t *above;

    /* the window's own toolbars and panes sit above it too, but are laid out
     * afresh below, so they don't block the blit either */
    for (above = wuss__z_first(window->wuss);
         above != window && ((above->flags & wuss_WINDOW_HIDDEN) ||
                             wuss__toolbar_root(above) == window);
         above = wuss__z_below(above))
      ;

    if (above == window)
    {
      box_t new_content, shifted;

      wuss__content_box(window, &new_content);

      /* the part of the old content box that, slid by (dx,dy), lands within
       * the new content box: its pixels are the valid source for that
       * overlap, less any covered by the window's own toolbars (one clamped
       * on screen over it) or not yet repainted. wuss__blit_pieces clips
       * the destinations clear of those toolbars where they still are. */
      box_translated(&new_content, -dx, -dy, &shifted);
      if (box_intersection(&before_content, &shifted, &blit_src) == 0)
      {
        nsrc = wuss__clip_to_visible(window, &blit_src, src, 0);
        nsrc = wuss__filter_settled(src, nsrc, window->wuss->dirty.box,
                                    window->wuss->dirty.n);
        blitted = nsrc > 0 &&
                  wuss__blit_pieces(window, src, nsrc, dx, dy, NULL, copied,
                                    &ncopied);
      }
    }
  }

  if (blitted)
  {
    box_t new_content;
    box_t exposed[WUSS_MAX_INVALIDATE_PIECES];
    int   nexposed, i;

    wuss__content_box(window, &new_content);

    /* the old visible footprint minus the new one: on a shrink, the strip
     * the window used to cover (old furniture and old content alike) but no
     * longer does at all -- nothing else touches this, so without it the
     * vacated old furniture/content strip was never repainted and just sat
     * there stale. A no-op on grow, where "before" is already inside the
     * new visible box. The whole footprint, not the content box: the vacated
     * furniture strips outside the new visible box are just as stale as the
     * content was, and this box sits entirely outside window->visible, so it
     * can't overlap wuss__furniture_invalidate below (which only marks inside
     * the *new* visible box). Clipped, as for the exposed content below. */
    nexposed = box_subtract(&before, &window->visible, exposed);
    for (i = 0; i < nexposed; i++)
      wuss__invalidate_clipped(window, &exposed[i]);
    /* the new content box minus what the blit filled: newly-exposed content.
     * Disjoint from the furniture invalidate below by construction (see
     * furniture/invalidate.c: its pieces are carved to exclude the content
     * box), and disjoint from the strip above since this box sits entirely
     * inside window->visible. Clipped clear of the window's own toolbars
     * where they still are: their moves below repaint what they vacate, and
     * marking their pixels stale would make those moves repaint them whole
     * rather than slide them. */
    nexposed = wuss__subtract_boxes(&new_content, copied, ncopied, exposed, 1);
    for (i = 0; i < nexposed; i++)
      wuss__invalidate_clipped(window, &exposed[i]);
    /* furniture always reflows -- repaint it at the new position outright. */
    wuss__furniture_invalidate(window);
    wuss__overlay_repaint(window, &before_content, dx, dy);
  }
  else
  {
    /* No blit: the window is not topmost, its content self-lays-out
     * (NO_RESIZE_BLIT), the old and new content boxes do not overlap,
     * screen_copy_rect declined, or the toggle re-clamped scroll. Repaint
     * the whole union of old and new footprint, and drop the cached
     * furniture layout so it rebuilds at the new geometry -- the blit path
     * above gets this via wuss__furniture_invalidate, this path otherwise
     * would not. */
    logf_info("%s", "wuss furniture toggle: no blit fast path, repainting the "
                    "whole old+new footprint");
    box_union(&before, &window->visible, &dirty);
    wuss__invalidate_clipped(window, &dirty);
    wuss__furniture_invalidate(window);
  }

  wuss__toolbars_layout(window, NULL);
}
