/* wuss/backdrop.c -- shared fill/backdrop validation and fill */

#include "framebuf/pixelfmt.h"
#include "framebuf/screen.h"

#include "impl.h"

result_t wuss__validate_fill(const wuss_t      *wuss,
                             const wuss_fill_t *fill)
{
  if (fill->colour == wuss_NO_BACKGROUND)
    return result_OK;

  if (fill->colour >= wuss->npalette)
    return result_WUSS_BAD_COLOUR;

  if (fill->pattern >= screen_PATTERN__LIMIT)
    return result_WUSS_BAD_COLOUR;

  if (fill->pattern != screen_PATTERN_SOLID &&
      fill->pattern_bg >= wuss->npalette)
    return result_WUSS_BAD_COLOUR;

  return result_OK;
}

void wuss__rebuild_fills(wuss_t *wuss)
{
  const screen_t *scr;
  int             nphys;
  int             i;

  scr   = wuss->scr;
  nphys = (scr->palette != NULL) ?
          pixelfmt_paletted_nentries(scr->format) : 0;

  for (i = 0; i < wuss->npalette; i++)
  {
    pattern_t pat;

    if (nphys == 0)
    {
      pat = pattern_from_preset(screen_PATTERN_SOLID, wuss->palette[i],
                                wuss->palette[i]);
      wuss->autofill[i]  = pat;
      wuss->autosolid[i] = true;
      continue;
    }

    pat = pattern_from_colour(scr->palette, nphys, wuss->palette[i]);

    wuss->autosolid[i] = pattern_is_solid(&pat);
    if (wuss->autosolid[i] && pat.bits[0] == 0x00)
      pat.fg = pat.bg; /* solid colour always lives in fg */
    wuss->autofill[i] = pat;
  }
}

/* Fill area with fill's tile or pattern, phased to origin. Returns 0, having
 * drawn nothing, for a plain solid fill. */
static int wuss__fill_textured(const wuss_t      *wuss,
                               screen_t          *scr,
                               const wuss_fill_t *fill,
                               const box_t       *area,
                               int                origin_x,
                               int                origin_y)
{
  pattern_t pat;

  if (fill->tile != NULL)
  {
    (void) screen_copy_bitmap_tiled(scr, area, fill->tile,
                                    POINT(origin_x, origin_y));
    return 1;
  }

  if (fill->pattern == screen_PATTERN_SOLID)
    return 0;

  pat = pattern_from_preset(fill->pattern,
                            wuss->palette[fill->colour],
                            wuss->palette[fill->pattern_bg]);
  pat.origin = POINT(origin_x, origin_y);
  screen_fill_pattern(scr, area, &pat);
  return 1;
}

void wuss__fill_index(const wuss_t *wuss,
                      screen_t     *scr,
                      int           index,
                      const box_t  *area,
                      int           origin_x,
                      int           origin_y)
{
  const wuss_fill_t *user;
  pattern_t          pat;

  user = &wuss->fills[index];
  if (user->colour != wuss_NO_BACKGROUND)
  {
    if (wuss__fill_textured(wuss, scr, user, area, origin_x, origin_y))
      return;

    index = user->colour; /* one level only: its automatic fill */
  }

  if (wuss->autosolid[index])
  {
    screen_fill_rect(scr, area->x0, area->y0, box_size(area),
                     wuss->autofill[index].fg);
    return;
  }

  pat        = wuss->autofill[index];
  pat.origin = POINT(origin_x, origin_y);
  screen_fill_pattern(scr, area, &pat);
}

/* The desktop palette index whose RGB equals "colour", or -1 if none. */
static int wuss__palette_index(const wuss_t *wuss, colour_t colour)
{
  unsigned r, g, b;
  int      i;

  colour_get_rgb(&colour, &r, &g, &b);

  for (i = 0; i < wuss->npalette; i++)
  {
    unsigned pr, pg, pb;

    colour_get_rgb(&wuss->palette[i], &pr, &pg, &pb);
    if (pr == r && pg == g && pb == b)
      return i;
  }

  return -1;
}

void wuss__fill_colour(const wuss_t *wuss,
                       screen_t     *scr,
                       const box_t  *area,
                       colour_t      colour,
                       point_t       origin)
{
  int i;

  i = wuss__palette_index(wuss, colour);
  if (i >= 0)
    wuss__fill_index(wuss, scr, i, area, origin.x, origin.y);
  else
    screen_fill_rect(scr, area->x0, area->y0, box_size(area), colour);
}

void wuss__fill_window_body(const wuss_t *wuss,
                            screen_t     *scr,
                            const box_t  *area,
                            point_t       origin)
{
  if (wuss->body.window_tile != NULL)
    (void) screen_copy_bitmap_tiled(scr, area, wuss->body.window_tile,
                                    origin);
  else
    wuss__fill_index(wuss, scr, wuss->body.window, area, origin.x, origin.y);
}

colour_t wuss__text_ground(const wuss_t *wuss, colour_t colour)
{
  const wuss_fill_t *user;
  int                i;

  i = wuss__palette_index(wuss, colour);
  if (i < 0)
    return colour; /* wuss__fill_colour fills it solid */

  /* window backgrounds of this colour are tiled */
  if (i == wuss->body.window && wuss->body.window_tile != NULL)
    return colour_rgba(0, 0, 0, 0);

  /* mirror wuss__fill_index's choice of fill */
  user = &wuss->fills[i];
  if (user->colour != wuss_NO_BACKGROUND)
  {
    if (user->tile != NULL || user->pattern != screen_PATTERN_SOLID)
      return colour_rgba(0, 0, 0, 0);

    i = user->colour;
  }

  return wuss->autosolid[i] ? colour : colour_rgba(0, 0, 0, 0);
}

void wuss__fill_area(const wuss_t      *wuss,
                     const wuss_fill_t *fill,
                     const box_t       *area,
                     int                origin_x,
                     int                origin_y)
{
  if (fill->colour == wuss_NO_BACKGROUND)
    return;

  if (!wuss__fill_textured(wuss, wuss->scr, fill, area, origin_x, origin_y))
    wuss__fill_index(wuss, wuss->scr, fill->colour, area, origin_x, origin_y);
}

void wuss__fill_backdrop(const wuss_t          *wuss,
                         const wuss_backdrop_t *backdrop,
                         const box_t           *area,
                         int                    origin_x,
                         int                    origin_y)
{
  screen_t *scr;
  int       cx, cy;

  if (backdrop->fill.colour == wuss_NO_BACKGROUND)
    return;

  wuss__fill_area(wuss, &backdrop->fill, area, origin_x, origin_y);

  if (backdrop->image == NULL)
    return;

  /* centred on the whole screen, not "area" -- area is only whatever
   * piece of the backdrop this call is repainting (e.g. one exposed
   * sliver around a window), so the image must sit at a position fixed
   * relative to the screen for pieces to line back up into one picture.
   * scr->clip (set by the caller to "area") crops the blit to it. */
  scr = wuss->scr;
  cx  = (scr->size.w - backdrop->image->size.w) / 2;
  cy  = (scr->size.h - backdrop->image->size.h) / 2;
  screen_copy_bitmap(scr, cx, cy, backdrop->image);
}
