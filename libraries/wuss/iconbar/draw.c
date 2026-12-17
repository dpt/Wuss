/* wuss/iconbar/draw.c -- icon bar geometry and painting */

#include <limits.h>
#include <string.h>

#include "base/utils.h"
#include "geom/box.h"
#include "framebuf/screen.h"

#include "../core/types.h"
#include "../core/geometry.h"
#include "../core/input.h"
#include "../core/invalidate.h"
#include "../core/palette.h"
#include "../font/font.h"

#ifdef WUSS_ICONBAR

void wuss__iconbar_box(const wuss_t *wuss, box_t *out)
{
  if (wuss->iconbar.window == NULL)
  {
    box_reset(out);
    return;
  }

  *out = wuss->iconbar.window->visible;
}

/* Width of icon "icon": the label's width if it has one (never narrower than
 * the image), else the image's width, else WUSS_ICONBAR_ICON. */
static int iconbar_icon_width(const wuss_t              *wuss,
                              const wuss_iconbar_icon_t *icon)
{
  bmfont_width_t width;
  int            w;

  w = (icon->spec.image != NULL) ? icon->spec.image->size.w : 0;

  if (icon->spec.text[0] != '\0' &&
      wuss->fonts.fonts[wuss_FONT_SLOT_REGULAR] != NULL)
  {
    width = wuss__text_width(wuss->fonts.fonts[wuss_FONT_SLOT_REGULAR],
                             icon->spec.text);
    w = MAX(w, (int) width);
  }

  return (w > 0) ? w : WUSS_ICONBAR_ICON;
}

/* Total packed width of the left-side and right-side icons, gaps included. */
static void iconbar_extent(const wuss_t *wuss, int *leftw, int *rightw)
{
  int i, w;

  *leftw  = WUSS_ICONBAR_GAP;
  *rightw = WUSS_ICONBAR_GAP;

  for (i = 0; i < wuss->iconbar.n; i++)
  {
    w = iconbar_icon_width(wuss, wuss->iconbar.icons[i]) + WUSS_ICONBAR_GAP;
    if (wuss->iconbar.icons[i]->spec.side == wuss_ICONBAR_RIGHT)
      *rightw += w;
    else
      *leftw += w;
  }
}

void wuss__iconbar_slot_box(const wuss_t *wuss, int index, box_t *out)
{
  box_t                      bar;
  const wuss_iconbar_icon_t *icon;
  int                        i, w, edge, leftw, rightw, origin, right_edge;

  wuss__iconbar_box(wuss, &bar);

  icon = wuss->iconbar.icons[index];
  w    = iconbar_icon_width(wuss, icon);

  /* when everything fits, each side packs from its own edge; when not, the
   * icons form one strip (left icons then right icons) scrolled by
   * iconbar.scroll */
  iconbar_extent(wuss, &leftw, &rightw);
  origin     = bar.x0;
  right_edge = bar.x1;
  if (leftw + rightw > bar.x1 - bar.x0)
  {
    origin     = bar.x0 - wuss->iconbar.scroll;
    right_edge = origin + leftw + rightw;
  }

  /* icons of one side pack from that side's edge in array order, with
   * WUSS_ICONBAR_GAP of bar between neighbours and at the edge */
  if (icon->spec.side == wuss_ICONBAR_RIGHT)
  {
    edge = right_edge - WUSS_ICONBAR_GAP;
    for (i = 0; i < index; i++)
    {
      if (wuss->iconbar.icons[i]->spec.side == wuss_ICONBAR_RIGHT)
        edge -= iconbar_icon_width(wuss, wuss->iconbar.icons[i]) +
                WUSS_ICONBAR_GAP;
    }
    out->x1 = edge;
    out->x0 = edge - w;
  }
  else
  {
    edge = origin + WUSS_ICONBAR_GAP;
    for (i = 0; i < index; i++)
    {
      if (wuss->iconbar.icons[i]->spec.side != wuss_ICONBAR_RIGHT)
        edge += iconbar_icon_width(wuss, wuss->iconbar.icons[i]) +
                WUSS_ICONBAR_GAP;
    }
    out->x0 = edge;
    out->x1 = edge + w;
  }

  out->y0 = bar.y0;
  out->y1 = bar.y1;
}

void wuss__iconbar_scroll_tick(wuss_t *wuss)
{
  box_t bar;
  int   leftw, rightw, max, old, zone;

  if (wuss->iconbar.window == NULL || wuss->capture != NULL)
    return;

  wuss__iconbar_box(wuss, &bar);
  iconbar_extent(wuss, &leftw, &rightw);
  max = leftw + rightw - (bar.x1 - bar.x0);
  old = wuss->iconbar.scroll;

  if (max <= 0)
  {
    wuss->iconbar.scroll = 0;
  }
  else
  {
    /* not when another window is over that part of the bar */
    if (wuss__window_at(wuss, wuss->pointer) == wuss->iconbar.window)
    {
      zone = WUSS_ICONBAR_SCROLL_ZONE;
      if (wuss->pointer.x < bar.x0 + zone)
        wuss->iconbar.scroll -= WUSS_ICONBAR_SCROLL_STEP;
      else if (wuss->pointer.x >= bar.x1 - zone)
        wuss->iconbar.scroll += WUSS_ICONBAR_SCROLL_STEP;
    }
    wuss->iconbar.scroll = CLAMP(wuss->iconbar.scroll, 0, max);
  }

  if (wuss->iconbar.scroll != old)
    wuss__invalidate_clipped(wuss->iconbar.window, &bar);
}

/* A press in progress owns the pointer: popping up over a window being moved,
 * resized or having its slider dragged would get in the way. A core drag may
 * pop the bar, as its icons are drop targets. */
static int iconbar_pointer_busy(const wuss_t *wuss)
{
  if (wuss->capture != NULL)
    return 1;
#ifdef WUSS_FURNITURE
  if (wuss->furniture.dragging != NULL)
    return 1;
#endif
#ifdef WUSS_ICONS
  if (wuss->pressed.icon != NULL)
    return 1;
#endif

  return 0;
}

void wuss__iconbar_pop_tick(wuss_t *wuss)
{
  wuss_window_t *bar;
  wuss_window_t *under;

  bar = wuss->iconbar.window;
  if (bar == NULL)
    return;

  under = wuss__window_at(wuss, wuss->pointer);

  if (bar->stack != wuss_STACK_BACK)
  {
    if (under != bar)
    {
      wuss_window_set_stack(bar, wuss_STACK_BACK);
      (void) wuss_mouse_move(wuss, wuss->pointer, NULL); /* settle hover */
    }
    return;
  }

  /* A top stack window under the pointer, such as a menu, stays in front of
   * the popped bar, so popping would only drop it straight back. */
  if (under == bar || iconbar_pointer_busy(wuss) ||
      wuss->pointer.y < wuss->scr->size.h - WUSS_ICONBAR_POP_ZONE ||
      (under != NULL && under->stack == wuss_STACK_TOP))
  {
    wuss->iconbar.pop_armed = 0;
    return;
  }

  if (!wuss->iconbar.pop_armed)
  {
    wuss->iconbar.pop_armed = 1;
    wuss->iconbar.pop_since = wuss->now_ms;
    return;
  }

  if (wuss->now_ms - wuss->iconbar.pop_since < WUSS_ICONBAR_POP_DELAY_MS)
    return;

  wuss->iconbar.pop_armed = 0;

  /* the back of the top stack: in front of every regular window, still behind
   * menus and error dialogues */
  wuss_window_set_stack(bar, wuss_STACK_TOP);
  wuss_window_restack(bar, wuss_ZORDER_BACK);
  (void) wuss_mouse_move(wuss, wuss->pointer, NULL); /* settle hover */
}

void wuss__iconbar_icon_box(const wuss_t *wuss, int index, box_t *out)
{
  box_t                      slot;
  const wuss_iconbar_icon_t *icon;
  int                        h, font_h, label_y0;

  wuss__iconbar_slot_box(wuss, index, &slot);

  icon = wuss->iconbar.icons[index];
  h    = (icon->spec.image != NULL) ? icon->spec.image->size.h
                                    : WUSS_ICONBAR_ICON;

  /* the top of the label row, which iconbar_draw_icon fills */
  font_h   = wuss__system_font_height(wuss);
  label_y0 = slot.y1 - WUSS_ICONBAR_BELOW - font_h;

  out->x0 = slot.x0;
  out->x1 = slot.x1;
  if (icon->spec.text[0] != '\0' &&
      wuss->fonts.fonts[wuss_FONT_SLOT_REGULAR] != NULL)
  {
    out->y1 = label_y0 - WUSS_ICONBAR_TEXT_PAD;
    out->y0 = out->y1 - h;
  }
  else
  {
    out->y0 = label_y0 + font_h / 2 - WUSS_ICONBAR_ICON +
              (WUSS_ICONBAR_ICON - h) / 2;
    out->y1 = out->y0 + h;
  }
}

/* ----------------------------------------------------------------------- */

static void iconbar_draw_icon(wuss_t                    *wuss,
                              const wuss_iconbar_icon_t *icon,
                              const box_t               *icon_box)
{
  colour_t bg, ink;

  /* RISC OS style: no border and no pressed look -- the image and label sit
   * straight on the bar's backdrop */
  bg  = wuss->palette[wuss__resolve_colour(wuss, wuss_COLOUR_WINDOW)];
  ink = wuss->palette[wuss__resolve_colour(wuss, wuss_COLOUR_BLACK)];

  if (icon->spec.image != NULL)
  {
    screen_t clipped;
    int      x, y;

    /* an empty intersection only skips the image: the label lies below
     * icon_box, so it may still be inside the clip */
    clipped = *wuss->scr;
    if (!box_intersection(&wuss->scr->clip, icon_box, &clipped.clip))
    {
      x = icon_box->x0 +
          ((icon_box->x1 - icon_box->x0) - icon->spec.image->size.w) / 2;
      y = icon_box->y0 +
          ((icon_box->y1 - icon_box->y0) - icon->spec.image->size.h) / 2;
      screen_copy_bitmap(&clipped, x, y, icon->spec.image);
    }
  }

  if (icon->spec.text[0] != '\0' &&
      wuss->fonts.fonts[wuss_FONT_SLOT_REGULAR] != NULL)
  {
    bmfont_t      *font;
    bmfont_width_t width;
    int            ascent;
    point_t        pos;

    font  = wuss->fonts.fonts[wuss_FONT_SLOT_REGULAR];
    width = wuss__text_width(font, icon->spec.text);
    bmfont_get_info(font, NULL, NULL, &ascent, NULL);

    pos.x = icon_box->x0 + ((icon_box->x1 - icon_box->x0) - (int) width) / 2;
    pos.y = icon_box->y1 + WUSS_ICONBAR_TEXT_PAD + ascent;
    wuss__text_draw_str(wuss, font, wuss->scr, icon->spec.text, ink, bg, &pos,
                        NULL);
  }
}

void wuss__iconbar_draw_icons(wuss_t *wuss, const box_t *piece)
{
  int i;

  for (i = 0; i < wuss->iconbar.n; i++)
  {
    box_t slot, icon_box, clipped;

    wuss__iconbar_slot_box(wuss, i, &slot);
    if (slot.x0 >= wuss->scr->size.w)
      continue;

    if (box_intersection(piece, &slot, &clipped))
      continue;

    /* earlier drawing (client redraw, window icons) may have changed it */
    wuss->scr->clip = *piece;

    wuss__iconbar_icon_box(wuss, i, &icon_box);
    iconbar_draw_icon(wuss, wuss->iconbar.icons[i], &icon_box);
  }
}

#endif /* WUSS_ICONBAR */
