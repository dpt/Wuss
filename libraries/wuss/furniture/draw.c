/* wuss/furniture/draw.c -- wuss - minimal window manager */

/* Two-phase furniture paint. Phase 1 (wuss__furniture_layout_build, cached)
 * computes every filled rect from the window geometry. Phase 2 (here) walks
 * the cache clipping each rect to the redraw region "full" and filling it.
 * The two scrollbar sausages track window->scroll so they are recomputed
 * each paint rather than cached; the title string is font-dependent and
 * drawn live. */

#include <assert.h>
#include <limits.h>
#include <string.h>

#include "base/utils.h"
#include "geom/point.h"

#include <limits.h>

#include "../core/types.h"
#include "../core/geometry.h"
#include "../core/palette.h"

/* Titlebar text is drawn with a one-pixel drop shadow in the button-shadow
 * bevel colour, matching the existing bevel/relief look of furniture icons
 * rather than adding a separate configurable title-shadow colour. */
static const point_t WUSS_TITLE_SHADOW_OFFSET = { 1, 1 };

/* Paint one furniture rectangle "b" in "colour", clipped to the part of it
 * that falls inside "full" (the redraw region). A no-op when "b" is wholly
 * outside "full". Pins scr->clip to the clipped rect -- the caller's next
 * draw is expected to set its own clip. Phased against the window's corner
 * so dithered fills travel with it when a move blits the pixels. */
static void fill_furniture_rect(wuss_t              *wuss,
                                const wuss_window_t *window,
                                const box_t         *b,
                                const box_t         *full,
                                colour_t             colour)
{
  box_t clipped;

  if (box_intersection(b, full, &clipped))
    return; /* wholly outside the redraw region */

  wuss->scr->clip = clipped;
  wuss__fill_colour(wuss, wuss->scr, b, colour,
                    POINT(window->visible.x0, window->visible.y0));
}

/* The titlebar fill: the focus tint while "window", or one of its toolbars,
 * holds the input focus. */
static colour_t title_bg(const wuss_t *wuss, const wuss_window_t *window)
{
  const wuss_furniture_palette_t *fc;
  int                             focused;

  fc      = &wuss->furniture_colours;
  focused = wuss->focus != NULL &&
            (wuss->focus == window || wuss->focus->toolbar.parent == window);

  return wuss->palette[focused ? fc->title.focus_bg : fc->title.bg];
}

/* Resolve a cached piece's paint class to a concrete palette colour. */
static colour_t paint_colour(const wuss_t                 *wuss,
                             const wuss_window_t          *window,
                             wuss__furniture_paint_class_t paint)
{
  const wuss_furniture_palette_t *fc;

  fc = &wuss->furniture_colours;

  switch (paint)
  {
  case wuss__FURNITURE_PAINT_TITLE_BG:       return title_bg(wuss, window);
  case wuss__FURNITURE_PAINT_CLOSE:          return wuss->palette[fc->close];
  case wuss__FURNITURE_PAINT_BACK:           return wuss->palette[fc->back];
  case wuss__FURNITURE_PAINT_TOGGLE:         return wuss->palette[fc->toggle];
  case wuss__FURNITURE_PAINT_RESIZE:         return wuss->palette[fc->resize];
  case wuss__FURNITURE_PAINT_SCROLL_ARROWS:  return wuss->palette[fc->scroll.arrows];
  case wuss__FURNITURE_PAINT_SCROLL_WELLS:   return wuss->palette[fc->scroll.wells];
  case wuss__FURNITURE_PAINT_OUTLINE:
    return (fc->outline == wuss_NO_BACKGROUND) ? title_bg(wuss, window)
                                               : wuss->palette[fc->outline];
  }

  assert(!"unhandled furniture paint class");
  return title_bg(wuss, window);
}

/* Non-zero if the sausage of "kind" is lit: while this window drags it, or
 * while an ADJUST drag of either sausage moves both. */
static int sausage_active(const wuss_t              *wuss,
                          const wuss_window_t       *window,
                          wuss_furniture_drag_kind_t kind)
{
  wuss_furniture_drag_kind_t dragged;

  dragged = wuss->furniture.drag_kind;

  return wuss->furniture.dragging == window &&
         (dragged == kind ||
          (wuss->furniture.drag_both &&
           (dragged == wuss_FURNITURE_DRAG_VSCROLL_SAUSAGE ||
            dragged == wuss_FURNITURE_DRAG_HSCROLL_SAUSAGE)));
}

/* The sausage of "kind"'s colour. */
static colour_t sausage_colour(const wuss_t              *wuss,
                               const wuss_window_t       *window,
                               wuss_furniture_drag_kind_t kind)
{
  const wuss_furniture_palette_t *fc;

  fc = &wuss->furniture_colours;

  return wuss->palette[sausage_active(wuss, window, kind)
                       ? fc->scroll.active : fc->scroll.sausages];
}

/* The title string, drawn into its titlebar slot. Split out of the main
 * routine only to keep the phase-2 loop readable; still runs every paint
 * because measurement depends on the current font. */
static void draw_title(wuss_t        *wuss,
                       wuss_window_t *window,
                       const box_t   *titlebar,
                       const box_t   *titlebar_clip)
{
  bmfont_t      *titlefont;
  point_t        pos;
  int            text_x0, text_x1, titlelen, split_point, ascent;
  bmfont_width_t width;
  box_t          text_box, text_clip;

  if (window->title[0] == '\0')
    return;

  /* window titles are drawn in the bold weight (wuss_FONT_SLOT_BOLD) when
   * one was supplied, falling back to the system font */
  titlefont = wuss__bold_font(wuss);
  if (titlefont == NULL)
    return;

  /* A title too wide for its slot mustn't bleed into a neighbouring icon:
   * clip drawing to the slot itself, not just the whole titlebar, so a
   * too-long title is cut off cleanly rather than overdrawing whatever
   * furniture the current redraw didn't happen to touch. */
  wuss__title_slot_box(window, &text_box);
  text_x0 = text_box.x0;
  text_x1 = text_box.x1;
  if (text_x1 <= text_x0 || box_intersection(&text_box, titlebar_clip, &text_clip))
    return;

  titlelen = (int) strlen(window->title);
  wuss__text_measure(titlefont, window->title, titlelen, text_x1 - text_x0, &split_point, &width);

  bmfont_get_info(titlefont, NULL, NULL, &ascent, NULL);

  /* baseline centred by ascender alone (not the descender too), matching
   * icon_text_baseline_y in icon/draw.c -- a fixed "+2" here measured the
   * gap for one specific font's ascent, and drifted off by a pixel for
   * others. */
  if (split_point < titlelen)
  {
    /* doesn't fit: right justify, so the end of the title (the leaf of a
     * path) stays visible and the start is clipped away */
    wuss__text_measure(titlefont, window->title, titlelen, INT_MAX / 2,
                       &split_point, &width);
    pos.x = text_x1 - (int) width;
  }
  else
  {
    pos.x = text_x0 + MAX(0, ((text_x1 - text_x0) - width) / 2);
  }
  pos.y = titlebar->y0 + (titlebar->y1 - titlebar->y0 - ascent) / 2 + ascent;
  wuss->scr->clip = text_clip;

  /* filled titlebar first, so the relief pass's transparent background
   * shows the fill rather than punching through to whatever was under the
   * slot before this redraw. Stops above the bottom divider rule (already
   * painted as its own cached piece, see furniture/layout.c) so the fill
   * doesn't cover it back over. Toolsprites have just drawn the slot. */
  if (wuss->toolsprites == NULL)
  {
    box_t fill;

    fill    = *titlebar;
    fill.x0 = text_x0;
    fill.x1 = text_x1;
    fill.y1 -= WUSS_DIVIDER_PX;
    wuss__fill_colour(wuss, wuss->scr, &fill, title_bg(wuss, window),
                      POINT(window->visible.x0, window->visible.y0));
  }

  bmfont_draw_relief(titlefont, wuss->scr, window->title, titlelen,
                     wuss->palette[wuss->furniture_colours.title.fg],
                     wuss->palette[wuss->bevel.dark],
                     NULL, &pos, &WUSS_TITLE_SHADOW_OFFSET, NULL);
}

/* ----- toolsprites ----------------------------------------------------- */

/* Draw "sprite" with its top-left at (x, y), clipped to "clip". */
static void put_sprite(wuss_t           *wuss,
                       const box_t      *clip,
                       wuss_toolsprite_t sprite,
                       int               x,
                       int               y)
{
  wuss->scr->clip = *clip;
  (void) screen_copy_bitmap(wuss->scr, x, y,
                            wuss_toolsprites_get(wuss->toolsprites, sprite));
}

/* Draw a bar across "box", clipped to "clip": "lo" at its left (or top) end,
 * "hi" at its right (or bottom) end and "mid" tiled between, phased from the
 * box's top-left so the texture travels with it. */
static void put_bar(wuss_t           *wuss,
                    const box_t      *clip,
                    int               horizontal,
                    wuss_toolsprite_t lo,
                    wuss_toolsprite_t mid,
                    wuss_toolsprite_t hi,
                    const box_t      *box)
{
  box_t           bar_clip;
  const bitmap_t *hi_bm;
  box_t           middle;

  if (box_intersection(box, clip, &bar_clip))
    return; /* wholly clipped away */

  hi_bm  = wuss_toolsprites_get(wuss->toolsprites, hi);
  middle = *box;
  if (horizontal)
  {
    middle.x0 += wuss_toolsprites_get(wuss->toolsprites, lo)->size.w;
    middle.x1 -= hi_bm->size.w;
  }
  else
  {
    middle.y0 += wuss_toolsprites_get(wuss->toolsprites, lo)->size.h;
    middle.y1 -= hi_bm->size.h;
  }

  wuss->scr->clip = bar_clip;
  if (!box_is_empty(&middle))
    (void) screen_copy_bitmap_tiled(wuss->scr, &middle,
                                    wuss_toolsprites_get(wuss->toolsprites, mid),
                                    POINT(box->x0, box->y0));

  put_sprite(wuss, &bar_clip, lo, box->x0, box->y0);
  if (horizontal)
    put_sprite(wuss, &bar_clip, hi, box->x1 - hi_bm->size.w, box->y0);
  else
    put_sprite(wuss, &bar_clip, hi, box->x0, box->y1 - hi_bm->size.h);
}

/* The sprite for the icon "region" of "window", or -1 if it has none. Its
 * pressed variant if "pressed"; -1 when pressed and the icon has no pressed
 * variant, so the flat pressed fill stands in for it. */
static int icon_sprite(const wuss_window_t    *window,
                       wuss_furniture_region_t region,
                       int                     pressed)
{
  wuss_toolsprite_t sprite;

  switch (region)
  {
  case wuss_FURNITURE_BACK:          sprite = wuss_TOOLSPRITE_BACK;   break;
  case wuss_FURNITURE_CLOSE:         sprite = wuss_TOOLSPRITE_CLOSE;  break;
  case wuss_FURNITURE_RESIZE:        sprite = wuss_TOOLSPRITE_RESIZE; break;
  case wuss_FURNITURE_VSCROLL_UP:    sprite = wuss_TOOLSPRITE_UP;     break;
  case wuss_FURNITURE_VSCROLL_DOWN:  sprite = wuss_TOOLSPRITE_DOWN;   break;
  case wuss_FURNITURE_HSCROLL_LEFT:  sprite = wuss_TOOLSPRITE_LEFT;   break;
  case wuss_FURNITURE_HSCROLL_RIGHT: sprite = wuss_TOOLSPRITE_RIGHT;  break;
  case wuss_FURNITURE_TOGGLE_SIZE:
    sprite = wuss__window_toggled(window) ? wuss_TOOLSPRITE_TOGGLE_SMALL
                                          : wuss_TOOLSPRITE_TOGGLE_BIG;
    break;
  default:
    return -1;
  }

  /* each pressed variant follows its normal one */
  return (int) sprite + (pressed != 0);
}

/* Non-zero if "region" of "window" is held down. */
static int region_pressed(const wuss_window_t    *window,
                          wuss_furniture_region_t region)
{
  return window->wuss->furniture.dragging == window &&
         window->wuss->furniture.pressed_region == region;
}

/* Draw the sprite furniture of "window" within "full", over the flat fills:
 * the titlebar between its icons, each icon, the wells and the blank corner
 * where two scrollbars meet. Each sprite is its element's box grown by its
 * outline, which overlies the window outline and the dividers. */
static void draw_sprites(wuss_t        *wuss,
                         wuss_window_t *window,
                         const box_t   *full)
{
  box_t clip;
  box_t bar;
  box_t box;
  int   i;
  int   sprite;
  int   size;

  if (box_intersection(&window->visible, full, &clip))
    return; /* offscreen */

  if (window->furniture_layout.flags & wuss_FURNITURE_LAYOUT__HAS_TITLEBAR)
  {
    bar    = window->visible;
    bar.y1 = window->furniture_layout.titlebar.y1;
    if (window->flags & wuss_WINDOW_CLOSE)
    {
      wuss__close_box(window, &box);
      bar.x0 = box.x1; /* share the icon's right outline */
    }
    else if (window->flags & wuss_WINDOW_BACK)
    {
      wuss__back_box(window, &box);
      bar.x0 = box.x1;
    }
    if (window->flags & wuss_WINDOW_TOGGLE_SIZE)
    {
      wuss__toggle_box(window, &box);
      bar.x1 = box.x0;
    }
    put_bar(wuss, &clip, 1, wuss_TOOLSPRITE_TITLE_LEFT,
            wuss_TOOLSPRITE_TITLE_MIDDLE, wuss_TOOLSPRITE_TITLE_RIGHT, &bar);
  }

  for (i = 0; i < wuss__furniture_nelements; i++)
  {
    const wuss__furniture_element_t *element;

    element = &wuss__furniture_elements[i];
    if (element->box == NULL || !wuss__furniture_element_present(window, element))
      continue;

    element->box(window, &box);
    box_grow(&box, 1);

    if (element->region == wuss_FURNITURE_VSCROLL_WELL)
    {
      put_bar(wuss, &clip, 0, wuss_TOOLSPRITE_VWELL_TOP,
              wuss_TOOLSPRITE_VWELL_MIDDLE, wuss_TOOLSPRITE_VWELL_BOTTOM, &box);
    }
    else if (element->region == wuss_FURNITURE_HSCROLL_WELL)
    {
      put_bar(wuss, &clip, 1, wuss_TOOLSPRITE_HWELL_LEFT,
              wuss_TOOLSPRITE_HWELL_MIDDLE, wuss_TOOLSPRITE_HWELL_RIGHT, &box);
    }
    else
    {
      sprite = icon_sprite(window, element->region,
                           region_pressed(window, element->region));
      if (sprite >= 0)
        put_sprite(wuss, &clip, (wuss_toolsprite_t) sprite, box.x0, box.y0);
    }
  }

  /* resize without scrollbars: a blank vertical bar where the well and arrows
   * would be, down to the resize icon. Matches the band in layout.c. */
  if ((window->flags & wuss_WINDOW_RESIZE) &&
      !(window->flags & (wuss_WINDOW_VSCROLL | wuss_WINDOW_HSCROLL)))
  {
    /* the column of the resize icon, as a vertical scroll strip would run:
     * from the titlebar down to the icon, less a divider */
    wuss__resize_box(window, &box);
    wuss__titlebar_box(window, &bar);
    bar.x0 = box.x0;
    bar.x1 = box.x1;
    bar.y0 = bar.y1;
    bar.y1 = box.y0 - WUSS_DIVIDER_PX;
    box_grow(&bar, 1);
    put_bar(wuss, &clip, 0, wuss_TOOLSPRITE_VBLANK_TOP,
            wuss_TOOLSPRITE_VBLANK_MIDDLE, wuss_TOOLSPRITE_VBLANK_BOTTOM, &bar);
  }

  if ((window->flags & wuss_WINDOW_VSCROLL) &&
      (window->flags & wuss_WINDOW_HSCROLL) &&
      !(window->flags & wuss_WINDOW_RESIZE))
  {
    size = wuss__button_size(window) + 2 * WUSS_DIVIDER_PX;
    put_sprite(wuss, &clip, wuss_TOOLSPRITE_BLANK,
               window->visible.x1 - size, window->visible.y1 - size);
  }
}

/* Draw the sausage of "window"'s vertical (or "horizontal") scrollbar from
 * sprites, across the full breadth of the well and its outlines. */
static void draw_sausage_sprite(wuss_t        *wuss,
                                wuss_window_t *window,
                                const box_t   *full,
                                int            horizontal,
                                int            active)
{
  box_t             clip;
  box_t             well;
  box_t             bar;
  wuss_toolsprite_t first;

  if (box_intersection(&window->visible, full, &clip))
    return; /* offscreen */

  wuss__scroll_sausage_box(window, horizontal, &bar);
  if (horizontal)
  {
    wuss__hscroll_well_box(window, &well);
    bar.y0 = well.y0 - 1;
    bar.y1 = well.y1 + 1;
    first  = active ? wuss_TOOLSPRITE_HACTIVE_LEFT : wuss_TOOLSPRITE_HSAUSAGE_LEFT;
  }
  else
  {
    wuss__vscroll_well_box(window, &well);
    bar.x0 = well.x0 - 1;
    bar.x1 = well.x1 + 1;
    first  = active ? wuss_TOOLSPRITE_VACTIVE_TOP : wuss_TOOLSPRITE_VSAUSAGE_TOP;
  }

  /* each sausage's ends and middle are consecutive */
  put_bar(wuss, &clip, horizontal, first,
          (wuss_toolsprite_t) (first + 1), (wuss_toolsprite_t) (first + 2), &bar);
}

/* ----------------------------------------------------------------------- */

void wuss__furniture_pressed_box(const wuss_window_t    *window,
                                 wuss_furniture_region_t region,
                                 box_t                  *out)
{
  const wuss__furniture_element_t *element;

  element = wuss__furniture_element(region);
  if (element == NULL || element->box == NULL)
  {
    assert(!"wuss__furniture_pressed_box: region is not pressable");
    out->x0 = out->y0 = out->x1 = out->y1 = 0;
    return;
  }

  element->box(window, out);
}

void wuss__furniture_draw(wuss_t        *wuss,
                          wuss_window_t *window,
                          const box_t   *full)
{
  box_t visible_clipped;
  box_t sausage;
  int   i;

  if (box_intersection(&window->visible, full, &visible_clipped))
    return; /* offscreen */

  if (!(window->furniture_layout.flags & wuss_FURNITURE_LAYOUT__VALID))
    wuss__furniture_layout_build(window);

  /* phase 2: clip-and-fill every cached rect */
  for (i = 0; i < window->furniture_layout.npieces; i++)
  {
    const wuss__furniture_piece_t *piece;

    piece = &window->furniture_layout.pieces[i];
    fill_furniture_rect(wuss, window, &piece->rect, full,
                        paint_colour(wuss, window, piece->paint));
  }

  /* ponytail: sprites draw over the flat fills, which their holes need under
   * the titlebar only; skip the rest if the double paint ever shows */
  if (wuss->toolsprites != NULL)
    draw_sprites(wuss, window, full);

  /* the two scrollbar sausages: geometry depends on window->scroll, so they
   * are computed live rather than cached */
  if (window->flags & wuss_WINDOW_VSCROLL)
  {
    if (wuss->toolsprites != NULL)
    {
      draw_sausage_sprite(wuss, window, full, 0,
                          sausage_active(wuss, window, wuss_FURNITURE_DRAG_VSCROLL_SAUSAGE));
    }
    else
    {
      wuss__scroll_sausage_box(window, 0, &sausage);
      fill_furniture_rect(wuss, window, &sausage, full,
                          sausage_colour(wuss, window, wuss_FURNITURE_DRAG_VSCROLL_SAUSAGE));
    }
  }

  if (window->flags & wuss_WINDOW_HSCROLL)
  {
    if (wuss->toolsprites != NULL)
    {
      draw_sausage_sprite(wuss, window, full, 1,
                          sausage_active(wuss, window, wuss_FURNITURE_DRAG_HSCROLL_SAUSAGE));
    }
    else
    {
      wuss__scroll_sausage_box(window, 1, &sausage);
      fill_furniture_rect(wuss, window, &sausage, full,
                          sausage_colour(wuss, window, wuss_FURNITURE_DRAG_HSCROLL_SAUSAGE));
    }
  }

  /* RESIZE or a scroll arrow held down on this window: painted live, over the
   * cached fill just laid down, same as the sausages above and for the same
   * reason -- press state isn't part of the geometry the cache tracks. An
   * icon with a pressed sprite has drawn it already. */
  if (window->wuss->furniture.dragging == window &&
      window->wuss->furniture.pressed_region != wuss_FURNITURE_NONE &&
      (wuss->toolsprites == NULL ||
       icon_sprite(window, window->wuss->furniture.pressed_region, 1) < 0))
  {
    box_t pressed;

    wuss__furniture_pressed_box(window, window->wuss->furniture.pressed_region, &pressed);
    fill_furniture_rect(wuss, window, &pressed, full,
                        wuss->palette[wuss->furniture_colours.pressed]);
  }

  /* the title string, drawn live over its (already-filled) titlebar slot */
  if (window->furniture_layout.flags & wuss_FURNITURE_LAYOUT__HAS_TITLEBAR)
  {
    box_t titlebar_clip;

    if (!box_intersection(&window->furniture_layout.titlebar, full, &titlebar_clip))
      draw_title(wuss, window, &window->furniture_layout.titlebar, &titlebar_clip);
  }
}
