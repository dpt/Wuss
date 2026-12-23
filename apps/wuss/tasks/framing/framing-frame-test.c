/* framing-frame-test.c -- Framing's frame drawing tests */

#include <stdio.h>
#include <stdlib.h>

#ifdef FORTIFY
#include "fortify/fortify.h"
#endif

#include "base/result.h"
#include "base/utils.h"

#include "wuss/test/all-tests.h"

#include "framing-frame.h"

/* ----------------------------------------------------------------------- */

#define SIZE 100 /* of the screen */
#define EDGE 20  /* of the image's box, from the screen's edges */

static int is_set(const bitmap_t *bm, int x, int y)
{
  const unsigned char *row;

  row = (const unsigned char *) bm->base + y * bm->rowbytes;
  return row[x * 4] != 0;
}

result_t framingframe_test(const char *resources)
{
  static const int widths[] = { 1, 2, 4, 8, 16 };

  result_t        rc;
  bitmap_t        bm;
  screen_t        scr;
  box_t           image = { EDGE, EDGE, SIZE - EDGE, SIZE - EDGE };
  framing_frame_t frame;
  size_t          i;
  int             w;
  int             x, y;
  int             set;

  NOT_USED(resources);

  rc = bitmap_create(NULL, &bm, SIZE2D(SIZE, SIZE), pixelfmt_bgra8888, NULL);
  if (rc != result_OK)
    return rc;
  screen_for_bitmap(&scr, &bm);

  frame.kind   = framing_FRAME_PLAIN;
  frame.colour = colour_rgb(255, 255, 255);
  for (i = 0; i < NELEMS(widths); i++)
  {
    w           = widths[i];
    frame.width = w;
    bitmap_clear(&bm, colour_rgb(0, 0, 0));
    if (framing_frame_draw(&scr, &image, &frame, NULL) != result_OK)
      goto Failure;

    for (y = 0; y < SIZE; y++)
      for (x = 0; x < SIZE; x++)
      {
        set = is_set(&bm, x, y);

        /* the same on all four sides */
        if (set != is_set(&bm, SIZE - 1 - x, y) ||
            set != is_set(&bm, x, SIZE - 1 - y))
          goto Failure;

        /* across the middle, exactly the frame's width beside the image */
        if (y == SIZE / 2 && x < SIZE / 2 &&
            set != (x >= EDGE - w && x < EDGE))
          goto Failure;
      }

    /* the image's corner is covered; the frame's own is cut off */
    if (!is_set(&bm, EDGE, EDGE) || is_set(&bm, EDGE - w, EDGE - w))
      goto Failure;
  }

  free(bm.base);
  return result_TEST_PASSED;

Failure:
  printf("framingframe: wrong at width %d\n", widths[i]);
  free(bm.base);
  return result_TEST_FAILED;
}
