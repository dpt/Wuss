/* wuss/tasks/framing/framing-frame.c -- frames around Framing's images */

#include <stdlib.h>
#include <string.h>

#ifdef FORTIFY
#include "fortify/fortify.h"
#endif

#include "base/utils.h"
#include "framebuf/effects.h"
#include "framebuf/pattern.h"
#include "framebuf/pixelfmt.h"

#include "framing-frame.h"

/* ----------------------------------------------------------------------- */

#define SHADOW_CELL 32 /* least size of a shadow's 9-patch cells */

int framing_frame_same(const framing_frame_t *a, const framing_frame_t *b)
{
  /* every member is an int's size, so there is no padding */
  return memcmp(a, b, sizeof(*a)) == 0;
}

int framing_art_cells(size2d_t size)
{
  if (size.w != size.h)
    return 0;

  return (size.w % 5 == 0) ? 5 : (size.w % 3 == 0) ? 3 : 0;
}

box_t framing_frame_outer(const framing_frame_t *frame, const box_t *image)
{
  return box_grown(image, frame->offset + frame->width);
}

/* The box of the shadow that outer casts */
static box_t shadow_box(const framing_frame_t *frame, const box_t *outer)
{
  box_t box;

  box_translated(outer, frame->shadow_offset, frame->shadow_offset, &box);
  box_grow(&box, frame->shadow_blur);
  return box;
}

box_t framing_frame_bounds(const framing_frame_t *frame, const box_t *image)
{
  box_t outer;
  box_t shadow;

  outer = framing_frame_outer(frame, image);
  if (frame->shadow)
  {
    shadow = shadow_box(frame, &outer);
    box_union(&outer, &shadow, &outer);
  }

  return outer;
}

/* ----------------------------------------------------------------------- */

/* How far in from each side a rounded rectangle's pixels start on row y,
 * which must be inside box */
static int rounded_inset(const box_t *box, int radius, int y)
{
  int dx, dy;
  int inset;

  radius = MIN(radius, MIN(box->x1 - box->x0, box->y1 - box->y0) / 2);

  y = MIN(y - box->y0, box->y1 - 1 - y); /* from the nearer edge */
  if (y >= radius)
    return 0;

  /* in half pixels, from the corner's centre to the pixel's */
  dy = 2 * (radius - y) - 1;
  for (inset = 0; inset < radius; inset++)
  {
    dx = 2 * (radius - inset) - 1;
    if (dx * dx + dy * dy <= 4 * radius * radius)
      break;
  }

  return inset;
}

/* As rounded_inset, for as many rows from y as share the same inset. Sets
 * *inset and returns the row after them. */
static int rounded_band(const box_t *box, int radius, int y, int *inset)
{
  *inset = rounded_inset(box, radius, y);
  do
    y++;
  while (y < box->y1 && rounded_inset(box, radius, y) == *inset);

  return y;
}

/* Draw the frame and the interior. radius is of outer's corners, hole_radius
 * of hole's. */
static void draw_plain(screen_t              *scr,
                       const box_t           *outer,
                       int                    radius,
                       const box_t           *hole,
                       int                    hole_radius,
                       const framing_frame_t *frame,
                       const box_t           *clip)
{
  colour_t interior;
  int      y;
  int      x0, x1; /* the frame's outside */
  int      inset;
  int      left, right; /* the hole */

  interior = frame->interior;
  for (y = MAX(outer->y0, clip->y0); y < MIN(outer->y1, clip->y1); y++)
  {
    inset = rounded_inset(outer, radius, y);
    x0    = outer->x0 + inset;
    x1    = outer->x1 - inset;
    left  = x1;
    right = x1;
    if (y >= hole->y0 && y < hole->y1)
    {
      inset = rounded_inset(hole, hole_radius, y);
      left  = hole->x0 + inset;
      right = hole->x1 - inset;
      if (colour_get_alpha(&interior) != 0)
        screen_fill_hline(scr, left, y, right - left, interior);
    }

    screen_fill_hline(scr, x0, y, left - x0, frame->exterior);
    screen_fill_hline(scr, right, y, x1 - right, frame->exterior);
  }
}

/* Draw the image, less what is outside the hole's rounded corners */
static result_t draw_image(screen_t       *scr,
                           const box_t    *image,
                           const bitmap_t *bm,
                           screen_dither_t dithering,
                           const box_t    *hole,
                           int             hole_radius,
                           const box_t    *clip)
{
  result_t rc;
  box_t    saved;
  int      y;
  int      end;
  int      inset;
  box_t    band;

  rc    = result_OK;
  saved = scr->clip;
  for (y = MAX(image->y0, clip->y0);
       y < MIN(image->y1, clip->y1) && rc == result_OK;
       y = end)
  {
    end  = rounded_band(hole, hole_radius, y, &inset);
    band = (box_t) { hole->x0 + inset, y, hole->x1 - inset, end };
    if (!box_intersection(&band, clip, &scr->clip))
      rc = screen_copy_bitmap_dithered(scr, image->x0, image->y0, bm,
                                       dithering);
  }

  scr->clip = saved;
  return rc;
}

/* ----------------------------------------------------------------------- */

/* Make the 9-patch for frame's shadow, with corners of radius, unless art has
 * it already. A paletted screen cannot blend, so needs it stippled.
 *
 * ponytail: keeps one shadow only. Images with different shadows make theirs
 * again on every redraw: keep several if that is slow. */
static result_t make_shadow(framing_art_t         *art,
                            const framing_frame_t *frame,
                            int                    radius,
                            int                    stippled)
{
  result_t             rc;
  framing_frame_t      want;
  int                  size;
  bitmap_t             mask;
  box_t                box;
  int                  y;
  int                  inset;
  unsigned int         r, g, b;
  int                  i;
  pixelfmt_rgba8888_t  pixels[256];
  const pixelfmt_y8_t *src;
  pixelfmt_rgba8888_t *dst;
  int                  x;
  int                  alpha;

  want         = *frame;
  want.kind    = framing_FRAME_NONE;
  want.width   = 0;
  want.artwork = 0;
  want.offset  = 0;
  want.radius  = radius;
  want.shadow_offset = 0;
  memset(&want.interior, 0, sizeof(want.interior));
  memset(&want.exterior, 0, sizeof(want.exterior));
  if (art->shadow.base != NULL && art->stippled == stippled &&
      framing_frame_same(&want, &art->shadow_for))
    return result_OK;

  free(art->shadow.base);
  art->shadow.base = NULL;

  /* a cell holds a corner, and the blur on both sides of its edge. It is a
   * multiple of 8, so that the stipple carries on from one to the next. */
  size = 3 * ((MAX(2 * frame->shadow_blur + radius, SHADOW_CELL) + 7) & ~7);
  rc   = bitmap_create(NULL, &mask, SIZE2D(size, size), pixelfmt_y8, NULL);
  if (rc != result_OK)
    return rc;

  box = (box_t) { 0, 0, size, size };
  box_grow(&box, -frame->shadow_blur);
  memset(mask.base, 0, (size_t) mask.rowbytes * size);
  for (y = box.y0; y < box.y1; y++)
  {
    inset = rounded_inset(&box, radius, y);
    memset((pixelfmt_y8_t *) mask.base + y * mask.rowbytes + box.x0 + inset,
           255, box.x1 - box.x0 - 2 * inset);
  }

  if (frame->shadow_blur > 0)
    rc = effects_blur_apply(NULL, &mask, &mask, effects_blur_GAUSSIAN,
                            frame->shadow_blur);
  if (rc == result_OK)
    rc = bitmap_create(NULL, &art->shadow, SIZE2D(size, size),
                       pixelfmt_rgba8888, NULL);
  if (rc != result_OK)
  {
    art->shadow.base = NULL;
    free(mask.base);
    return rc;
  }

  colour_get_rgb(&frame->shadow_colour, &r, &g, &b);
  for (i = 0; i < 256; i++)
    pixels[i] = colour_rgba(r, g, b, i * frame->shadow_opacity / 100).primary;

  for (y = 0; y < size; y++)
  {
    src = (const pixelfmt_y8_t *) mask.base + y * mask.rowbytes;
    dst = (pixelfmt_rgba8888_t *) ((char *) art->shadow.base +
                                   y * art->shadow.rowbytes);
    for (x = 0; x < size; x++)
    {
      i = src[x];
      if (stippled)
      {
        alpha = i * frame->shadow_opacity / 100;
        i     = (alpha * 64 > pattern_bayer_threshold(x, y) * 255 + 127) * 255;
      }
      dst[x] = pixels[i];
    }
  }

  free(mask.base);
  art->shadow_for = want;
  art->stippled   = stippled;
  return result_OK;
}

/* Draw the shadow of outer, except inside cut, whose corners are of
 * cut_radius */
static result_t draw_shadow(screen_t              *scr,
                            const box_t           *outer,
                            int                    radius,
                            const box_t           *cut,
                            int                    cut_radius,
                            const framing_frame_t *frame,
                            framing_art_t         *art,
                            const box_t           *clip)
{
  result_t rc;
  box_t    shadow;
  box_t    saved;
  int      y;
  int      end;
  int      inset;
  int      left, right; /* the part of these rows to leave out */
  int      i;
  box_t    piece;

  shadow = shadow_box(frame, outer);
  if (!box_intersects(&shadow, clip))
    return result_OK;

  rc = make_shadow(art, frame, radius,
                   pixelfmt_paletted_nentries(scr->format) != 0);
  if (rc != result_OK)
    return rc;

  saved = scr->clip;
  for (y = MAX(shadow.y0, clip->y0);
       y < MIN(shadow.y1, clip->y1) && rc == result_OK;
       y = end)
  {
    left  = shadow.x1;
    right = shadow.x1;
    if (y < cut->y0)
    {
      end = MIN(cut->y0, shadow.y1);
    }
    else if (y >= cut->y1)
    {
      end = shadow.y1;
    }
    else
    {
      end   = rounded_band(cut, cut_radius, y, &inset);
      left  = cut->x0 + inset;
      right = cut->x1 - inset;
    }

    for (i = 0; i < 2 && rc == result_OK; i++)
    {
      piece = (box_t) { (i == 0) ? shadow.x0 : right, y,
                        (i == 0) ? left : shadow.x1, end };
      if (piece.x0 < piece.x1 && !box_intersection(&piece, clip, &scr->clip))
        rc = screen_copy_ninepatch(scr, &shadow, &art->shadow, 0);
    }
  }

  scr->clip = saved;
  return rc;
}

/* ----------------------------------------------------------------------- */

result_t framing_frame_draw(screen_t              *scr,
                            const box_t           *image,
                            const bitmap_t        *bm,
                            screen_dither_t        dithering,
                            const framing_frame_t *frame,
                            framing_art_t         *art)
{
  result_t        rc;
  box_t           clip;
  box_t           outer;
  box_t           hole;
  int             radius;
  int             hole_radius;
  int             bitmap;
  const bitmap_t *artwork;
  unsigned int    flags;

  if (screen_get_clip(scr, &clip))
    return result_OK;

  outer       = framing_frame_outer(frame, image);
  hole        = box_grown(image, frame->offset);
  radius      = MIN(frame->radius,
                    MIN(outer.x1 - outer.x0, outer.y1 - outer.y0) / 2);
  hole_radius = MAX(radius - frame->width, 0);

  if (frame->shadow)
  {
    /* artwork can have see-through parts, so its shadow goes under it */
    bitmap = frame->kind == framing_FRAME_BITMAP;
    rc     = draw_shadow(scr, &outer, radius, bitmap ? image : &outer,
                         bitmap ? 0 : radius, frame, art, &clip);
    if (rc != result_OK)
      return rc;
  }

  if (frame->kind == framing_FRAME_PLAIN)
    draw_plain(scr, &outer, radius, &hole, hole_radius, frame, &clip);

  rc = draw_image(scr, image, bm, dithering, &hole, hole_radius, &clip);
  if (rc == result_OK && frame->kind == framing_FRAME_BITMAP)
  {
    artwork = &art->artworks[frame->artwork].bitmap;
    flags   = screen_NINEPATCH_NO_CENTRE;
    if (framing_art_cells(artwork->size) == 5)
      flags |= screen_NINEPATCH_17;
    rc = screen_copy_ninepatch(scr, &outer, artwork, flags);
  }

  return rc;
}
