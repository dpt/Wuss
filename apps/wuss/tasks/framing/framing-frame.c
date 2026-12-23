/* wuss/tasks/framing/framing-frame.c -- frames around Framing's images */

#include <string.h>

#ifdef FORTIFY
#include "fortify/fortify.h"
#endif

#include "base/utils.h"

#include "framing-frame.h"

/* ----------------------------------------------------------------------- */

/* A plain frame's corner radii, in frame widths. The outer one must be under
 * 3.41, or the image's square corners poke out past the frame. */
#define OUTER_RADIUS 3
#define INNER_RADIUS (OUTER_RADIUS - 1)

int framing_frame_same(const framing_frame_t *a, const framing_frame_t *b)
{
  return a->kind == b->kind && a->width == b->width &&
         memcmp(&a->colour, &b->colour, sizeof(a->colour)) == 0;
}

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

static void draw_plain(screen_t              *scr,
                       const box_t           *image,
                       const box_t           *outer,
                       const framing_frame_t *frame,
                       const box_t           *clip)
{
  int y;
  int x0, x1; /* the frame's outside */
  int inset;
  int left, right; /* the hole */

  for (y = MAX(outer->y0, clip->y0); y < MIN(outer->y1, clip->y1); y++)
  {
    inset = rounded_inset(outer, OUTER_RADIUS * frame->width, y);
    x0    = outer->x0 + inset;
    x1    = outer->x1 - inset;
    left  = x1;
    right = x1;
    if (y >= image->y0 && y < image->y1)
    {
      inset = rounded_inset(image, INNER_RADIUS * frame->width, y);
      left  = image->x0 + inset;
      right = image->x1 - inset;
    }

    screen_fill_hline(scr, x0, y, left - x0, frame->colour);
    screen_fill_hline(scr, right, y, x1 - right, frame->colour);
  }
}

result_t framing_frame_draw(screen_t              *scr,
                            const box_t           *image,
                            const framing_frame_t *frame,
                            const bitmap_t        *art)
{
  box_t outer;
  box_t clip;

  outer = *image;
  box_grow(&outer, frame->width);
  if (screen_get_clip(scr, &clip) || !box_intersects(&outer, &clip))
    return result_OK;

  switch (frame->kind)
  {
  case framing_FRAME_PLAIN:
    draw_plain(scr, image, &outer, frame, &clip);
    return result_OK;

  case framing_FRAME_BITMAP:
    return screen_copy_ninepatch(scr, &outer, art,
                                 screen_NINEPATCH_NO_CENTRE);

  default:
    return result_OK;
  }
}
