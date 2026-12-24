/* wuss/tasks/framing/framing-frame.h -- frames around Framing's images */

#ifndef TASKS_FRAMING_FRAME_H
#define TASKS_FRAMING_FRAME_H

#include "base/result.h"
#include "framebuf/bitmap.h"
#include "framebuf/colour.h"
#include "framebuf/screen.h"
#include "geom/box.h"
#include "geom/size.h"

typedef enum framing_frame_kind
{
  framing_FRAME_NONE,
  framing_FRAME_PLAIN, /* a rounded rectangle */
  framing_FRAME_BITMAP /* 9- or 17-patch artwork */
}
framing_frame_kind_t;

/* a frame around an image, outside its edges, and a shadow that either casts.
 * All zero for neither. Distances are in pixels. */
typedef struct framing_frame
{
  framing_frame_kind_t kind;
  int                  width;    /* for a bitmap, its cell size */
  int                  artwork;  /* for framing_FRAME_BITMAP, an index into
                                  * framing_art_t's, else zero */

  /* for framing_FRAME_PLAIN, else zero */
  int                  offset;   /* gap between the image and the frame */
  int                  radius;   /* of the outer corners */
  colour_t             interior; /* fills the gap; can be transparent */
  colour_t             exterior; /* the frame itself */

  /* zero if there is no shadow */
  int                  shadow;
  int                  shadow_offset; /* down and to the right */
  int                  shadow_blur;
  int                  shadow_opacity; /* percent */
  colour_t             shadow_colour;
}
framing_frame_t;

/* artwork for framing_FRAME_BITMAP */
typedef struct framing_artwork
{
  bitmap_t bitmap;   /* 9- or 17-patch, with square cells */
  char     name[64]; /* for the menu */
}
framing_artwork_t;

/* what frames are drawn with. Free the artworks, their bases and the shadow's
 * base when done */
typedef struct framing_art
{
  framing_artwork_t *artworks;
  int                nartworks;
  bitmap_t           shadow;     /* 9-patch, kept from the last shadow drawn */
  framing_frame_t    shadow_for; /* the settings it was made for */
  int                stippled;   /* the shadow has no partial alpha */
}
framing_art_t;

int framing_frame_same(const framing_frame_t *a, const framing_frame_t *b);

/* How many cells along each side of frame artwork of this size: 5 (a 17-patch)
 * if it divides by 5, else 3 (a 9-patch). Zero if it is neither, or if its
 * cells are not square. */
int framing_art_cells(size2d_t size);

/* The box of an image with its frame */
box_t framing_frame_outer(const framing_frame_t *frame, const box_t *image);

/* As framing_frame_outer, but with the shadow too */
box_t framing_frame_bounds(const framing_frame_t *frame, const box_t *image);

/* Draw bm at image, its box, with its frame and shadow */
result_t framing_frame_draw(screen_t              *scr,
                            const box_t           *image,
                            const bitmap_t        *bm,
                            screen_dither_t        dithering,
                            const framing_frame_t *frame,
                            framing_art_t         *art);

#endif /* TASKS_FRAMING_FRAME_H */
