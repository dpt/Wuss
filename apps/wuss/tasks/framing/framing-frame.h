/* wuss/tasks/framing/framing-frame.h -- frames around Framing's images */

#ifndef TASKS_FRAMING_FRAME_H
#define TASKS_FRAMING_FRAME_H

#include "base/result.h"
#include "framebuf/bitmap.h"
#include "framebuf/colour.h"
#include "framebuf/screen.h"
#include "geom/box.h"

typedef enum framing_frame_kind
{
  framing_FRAME_NONE,
  framing_FRAME_PLAIN, /* a rounded rectangle of one colour */
  framing_FRAME_BITMAP /* 9-patch artwork */
}
framing_frame_kind_t;

/* a frame around an image, outside its edges. All zero for none */
typedef struct framing_frame
{
  framing_frame_kind_t kind;
  int                  width;  /* pixels; for a bitmap, its cell size */
  colour_t             colour; /* for framing_FRAME_PLAIN, else zero */
}
framing_frame_t;

int framing_frame_same(const framing_frame_t *a, const framing_frame_t *b);

/* Draw frame around image, the box of the image it goes on. Draw it after the
 * image, as it covers the image's corners. art is the 9-patch for
 * framing_FRAME_BITMAP, with square cells. */
result_t framing_frame_draw(screen_t              *scr,
                            const box_t           *image,
                            const framing_frame_t *frame,
                            const bitmap_t        *art);

#endif /* TASKS_FRAMING_FRAME_H */
