/* framing-frame-test.c -- Framing's frame drawing tests */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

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

/* Row y's pixel at x, as 0xRRGGBB */
static unsigned int pixel_at(const bitmap_t *bm, int x, int y)
{
  const unsigned char *p;

  p = (const unsigned char *) bm->base + y * bm->rowbytes + x * 4;
  return ((unsigned int) p[2] << 16) | (p[1] << 8) | p[0];
}

/* A half-opaque shadow on a screen that cannot blend covers half its pixels */
static int test_stipple(const box_t    *image,
                        const bitmap_t *picture,
                        framing_art_t  *art)
{
  result_t        rc;
  int             i;
  colour_t        palette[256]; /* white, then all black */
  bitmap_t        bm;
  screen_t        scr;
  framing_frame_t frame;
  int             x, y;
  int             set;

  for (i = 0; i < 256; i++)
    palette[i] = (i == 0) ? colour_rgb(255, 255, 255) : colour_rgb(0, 0, 0);
  rc = bitmap_create(NULL, &bm, SIZE2D(SIZE, SIZE), pixelfmt_p8, palette);
  if (rc != result_OK)
    return 0;
  screen_for_bitmap(&scr, &bm);
  memset(bm.base, 0, (size_t) bm.rowbytes * SIZE);

  memset(&frame, 0, sizeof(frame));
  frame.shadow         = 1;
  frame.shadow_offset  = 8;
  frame.shadow_opacity = 50;
  frame.shadow_colour  = colour_rgb(0, 0, 0);
  rc = framing_frame_draw(&scr, image, picture, screen_DITHER_NEAREST, &frame,
                          art);

  /* the 8 columns that show to the right of the image */
  set = 0;
  for (y = EDGE + 16; y < EDGE + 32; y++)
    for (x = image->x1; x < image->x1 + 8; x++)
      set += ((const unsigned char *) bm.base)[y * bm.rowbytes + x] != 0;

  free(bm.palette);
  free(bm.base);
  return rc == result_OK && set == 64;
}

/* The parts of a plain frame, from the outside in, then a shadow */
static int test_parts(screen_t       *scr,
                      bitmap_t       *bm,
                      const box_t    *image,
                      const bitmap_t *picture,
                      framing_art_t  *art)
{
  framing_frame_t frame;
  box_t           bounds;
  unsigned int    near, far;

  memset(&frame, 0, sizeof(frame));
  frame.kind     = framing_FRAME_PLAIN;
  frame.width    = 4;
  frame.offset   = 6;
  frame.radius   = 0;
  frame.interior = colour_rgb(0, 255, 0);
  frame.exterior = colour_rgb(255, 0, 0);
  bitmap_clear(bm, colour_rgb(255, 255, 255));
  if (framing_frame_draw(scr, image, picture, screen_DITHER_BAYER, &frame,
                         art) != result_OK)
    return 0;
  if (pixel_at(bm, EDGE - 11, EDGE - 11) != 0xFFFFFF ||
      pixel_at(bm, EDGE - 10, EDGE - 10) != 0xFF0000 ||
      pixel_at(bm, EDGE - 7, EDGE - 7) != 0xFF0000 ||
      pixel_at(bm, EDGE - 6, EDGE - 6) != 0x00FF00 ||
      pixel_at(bm, EDGE - 1, EDGE - 1) != 0x00FF00 ||
      pixel_at(bm, EDGE, EDGE) != 0x0000FF)
    return 0;

  /* a radius too large for the box cuts the image's corners, and no more */
  frame.radius = 1000;
  bitmap_clear(bm, colour_rgb(255, 255, 255));
  if (framing_frame_draw(scr, image, picture, screen_DITHER_BAYER, &frame,
                         art) != result_OK)
    return 0;
  if (pixel_at(bm, EDGE, EDGE) == 0x0000FF ||
      pixel_at(bm, SIZE / 2, EDGE) != 0x0000FF ||
      pixel_at(bm, SIZE / 2, SIZE / 2) != 0x0000FF)
    return 0;

  /* a shadow alone: below and to the right, fading, and inside its bounds */
  memset(&frame, 0, sizeof(frame));
  frame.shadow         = 1;
  frame.shadow_offset  = 4;
  frame.shadow_blur    = 4;
  frame.shadow_opacity = 100;
  frame.shadow_colour  = colour_rgb(0, 0, 0);
  bitmap_clear(bm, colour_rgb(255, 255, 255));
  if (framing_frame_draw(scr, image, picture, screen_DITHER_BAYER, &frame,
                         art) != result_OK)
    return 0;
  bounds = framing_frame_bounds(&frame, image);
  near   = pixel_at(bm, image->x1, SIZE / 2) & 0xFF;
  far    = pixel_at(bm, image->x1 + 5, SIZE / 2) & 0xFF;
  return near < far && far < 0xFF &&
         pixel_at(bm, SIZE / 2, image->y1) == pixel_at(bm, image->x1, SIZE / 2) &&
         pixel_at(bm, bounds.x1, SIZE / 2) == 0xFFFFFF &&
         pixel_at(bm, image->x0 - 1, SIZE / 2) == 0xFFFFFF &&
         pixel_at(bm, image->x1 - 1, SIZE / 2) == 0x0000FF;
}

/* Artwork that divides by 5 is a 17-patch, with a middle cell on each edge */
static int test_seventeen(screen_t       *scr,
                          bitmap_t       *bm,
                          const box_t    *image,
                          const bitmap_t *picture)
{
  result_t             rc;
  framing_artwork_t    artworks[2]; /* the first is not to be drawn */
  bitmap_t            *artwork;
  framing_art_t        art;
  pixelfmt_rgba8888_t *pixels;
  int                  x, y;
  framing_frame_t      frame;

  if (framing_art_cells(SIZE2D(48, 48)) != 3 ||
      framing_art_cells(SIZE2D(80, 80)) != 5 ||
      framing_art_cells(SIZE2D(49, 49)) != 0 ||
      framing_art_cells(SIZE2D(80, 40)) != 0)
    return 0;

  memset(artworks, 0, sizeof(artworks));
  memset(&art, 0, sizeof(art));
  art.artworks  = artworks;
  art.nartworks = NELEMS(artworks);
  artwork       = &artworks[1].bitmap;
  rc = bitmap_create(NULL, artwork, SIZE2D(20, 20), pixelfmt_rgba8888, NULL);
  if (rc != result_OK)
    return 0;

  /* red, but for green in the middle column and row of cells */
  for (y = 0; y < 20; y++)
  {
    pixels = (pixelfmt_rgba8888_t *) ((char *) artwork->base +
                                      y * artwork->rowbytes);
    for (x = 0; x < 20; x++)
      pixels[x] = ((x / 4 == 2 || y / 4 == 2) ? colour_rgb(0, 255, 0)
                                              : colour_rgb(255, 0, 0)).primary;
  }

  memset(&frame, 0, sizeof(frame));
  frame.kind    = framing_FRAME_BITMAP;
  frame.width   = 4;
  frame.artwork = 1;
  bitmap_clear(bm, colour_rgb(255, 255, 255));
  rc = framing_frame_draw(scr, image, picture, screen_DITHER_NEAREST, &frame,
                          &art);
  free(artwork->base);

  return rc == result_OK &&
         pixel_at(bm, EDGE - 4, EDGE - 4) == 0xFF0000 &&
         pixel_at(bm, SIZE / 2 - 3, EDGE - 1) == 0xFF0000 &&
         pixel_at(bm, SIZE / 2 - 2, EDGE - 1) == 0x00FF00 &&
         pixel_at(bm, SIZE / 2 + 1, EDGE - 1) == 0x00FF00 &&
         pixel_at(bm, SIZE / 2 + 2, EDGE - 1) == 0xFF0000 &&
         pixel_at(bm, image->x1, SIZE / 2) == 0x00FF00 &&
         pixel_at(bm, SIZE / 2, SIZE / 2) == 0x0000FF;
}

result_t framingframe_test(const char *resources)
{
  static const int widths[] = { 1, 2, 4, 8, 16 };

  result_t        rc;
  bitmap_t        bm;
  bitmap_t        picture;
  screen_t        scr;
  box_t           image = { EDGE, EDGE, SIZE - EDGE, SIZE - EDGE };
  framing_art_t   art;
  framing_frame_t frame;
  size_t          i;
  int             w;
  int             x, y;
  int             set;

  NOT_USED(resources);

  rc = bitmap_create(NULL, &bm, SIZE2D(SIZE, SIZE), pixelfmt_bgra8888, NULL);
  if (rc != result_OK)
    return rc;
  rc = bitmap_create(NULL, &picture, box_size(&image), pixelfmt_bgra8888,
                     NULL);
  if (rc != result_OK)
  {
    free(bm.base);
    return rc;
  }
  screen_for_bitmap(&scr, &bm);
  bitmap_clear(&picture, colour_rgb(0, 0, 0));
  memset(&art, 0, sizeof(art));

  memset(&frame, 0, sizeof(frame));
  frame.kind     = framing_FRAME_PLAIN;
  frame.exterior = colour_rgb(255, 255, 255);
  for (i = 0; i < NELEMS(widths); i++)
  {
    w            = widths[i];
    frame.width  = w;
    frame.radius = 3 * w;
    bitmap_clear(&bm, colour_rgb(0, 0, 0));
    if (framing_frame_draw(&scr, &image, &picture, screen_DITHER_BAYER, &frame,
                           &art) != result_OK)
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

  bitmap_clear(&picture, colour_rgb(0, 0, 255));
  rc = result_TEST_PASSED;
  if (!test_parts(&scr, &bm, &image, &picture, &art) ||
      !test_seventeen(&scr, &bm, &image, &picture) ||
      !test_stipple(&image, &picture, &art))
  {
    printf("framingframe: wrong parts\n");
    rc = result_TEST_FAILED;
  }
  goto Exit;

Failure:
  printf("framingframe: wrong at width %d\n", widths[i]);
  rc = result_TEST_FAILED;

Exit:
  free(art.shadow.base);
  free(picture.base);
  free(bm.base);
  return rc;
}
