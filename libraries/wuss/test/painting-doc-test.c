/* wuss/test/painting-doc-test.c -- paint canvas drawing and undo tests */

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#ifdef FORTIFY
#include "fortify/fortify.h"
#endif

#include "base/result.h"
#include "framebuf/bitmap.h"
#include "framebuf/colour.h"
#include "geom/box.h"
#include "geom/point.h"
#include "geom/size.h"

#include "../../../apps/wuss/tasks/common/zxscreen.h"
#include "../../../apps/wuss/tasks/painting/painting-doc.h"

#include "wuss/test/all-tests.h"
#include "test/tmpdir.h"

/* ----------------------------------------------------------------------- */

#define WHITE 0xFFFFFFFFu
#define BLACK 0xFF000000u
#define RED   0xFFFF0000u
#define CLEAR 0x00000000u

#define CHECK(cond) \
  do \
  { \
    if (!(cond)) \
    { \
      printf("paintingdoc: line %d: %s\n", __LINE__, #cond); \
      paintingdoc_destroy(doc); \
      return result_TEST_FAILED; \
    } \
  } \
  while (0)

#ifdef WUSS_ZXGAME
/* write the first length bytes of a ZX Spectrum screen with two pixels set:
 * (0,0), flashing bright red on blue, and (15,65), green on black. Returns
 * zero on failure */
static int write_zxscreen(const char *path, int length)
{
  FILE *fp;
  int   i;
  int   c;
  int   ok;

  fp = fopen(path, "wb");
  if (fp == NULL)
    return 0;

  for (i = 0; i < length; i++)
  {
    switch (i)
    {
    case 0:
      c = 0x80;
      break;
    case 0x0800 + 0x0100 + 1: /* second third, second line, column 1 */
      c = 0x01;
      break;
    case 6144:
      c = 0x80 | 0x40 | (1 << 3) | 2;
      break;
    case 6144 + 8 * 32 + 1:
      c = 4;
      break;
    default:
      c = 0;
      break;
    }
    putc(c, fp);
  }

  ok = !ferror(fp);
  return fclose(fp) == 0 && ok;
}

/* load write_zxscreen's file with its flash phase: only the flashing cell
 * swaps ink and paper. Returns zero on failure */
static int test_zxscreen_flash(const char *path)
{
  bitmap_t        bm;
  bitmap_t        flash;
  const uint32_t *a;
  const uint32_t *b;
  int             ok;

  if (zxscreen_load(&bm, &flash, path) != result_OK)
    return 0;

  a  = bm.base;
  b  = flash.base;
  ok = b != NULL &&
       a[0] != a[1] && b[0] == a[1] && b[1] == a[0] &&
       b[65 * 256 + 15] == a[65 * 256 + 15] &&
       b[65 * 256 + 14] == a[65 * 256 + 14];

  free(bm.base);
  free(flash.base);
  return ok;
}
#endif

static uint32_t px(paintingdoc_t *doc, int x, int y)
{
  const bitmap_t *bm;

  bm = paintingdoc_bitmap(doc);

  return ((const uint32_t *) ((const uint8_t *) bm->base +
                              (size_t) y * bm->rowbytes))[x];
}

/* the mask's byte x of row 0, or -1 if no mask */
static int mb(paintingdoc_t *doc, int x)
{
  const bitmap_t *m;

  m = paintingdoc_mask(doc);

  return m != NULL ? ((const uint8_t *) m->base)[x] : -1;
}

static colour_t black(void)
{
  return colour_rgb(0, 0, 0);
}

static colour_t red(void)
{
  return colour_rgb(255, 0, 0);
}

static colour_t clear(void)
{
  return colour_rgba(0, 0, 0, 0);
}

/* ----------------------------------------------------------------------- */

result_t paintingdoc_test(const char *resources)
{
  paintingdoc_t *doc = NULL;
  box_t          dirty;
  char           path[256];
  int            i, n, x, y;
  uint32_t       before, after;
  paint_wobble_t wobble;
  int            lo, hi;
  colour_t       leave;
  colour_t       ramp[256];

  printf("test: create makes a white bgra8888 canvas; a bad size is "
         "rejected\n");

  CHECK(paintingdoc_create(SIZE2D(0, 10), &doc) == result_BAD_ARG);
  CHECK(paintingdoc_create(SIZE2D(10, -1), &doc) == result_BAD_ARG);
  CHECK(paintingdoc_create(SIZE2D(20, 10), &doc) == result_OK);
  CHECK(paintingdoc_bitmap(doc)->size.w == 20);
  CHECK(paintingdoc_bitmap(doc)->size.h == 10);
  CHECK(paintingdoc_bitmap(doc)->format == pixelfmt_bgra8888);
  CHECK(px(doc, 0, 0) == WHITE);
  CHECK(px(doc, 19, 9) == WHITE);
  CHECK(!paintingdoc_can_undo(doc));
  paintingdoc_destroy(doc);

  printf("test: create_filled fills the canvas with the colour\n");

  CHECK(paintingdoc_create_filled(SIZE2D(0, 10), red(), &doc) == result_BAD_ARG);
  CHECK(paintingdoc_create_filled(SIZE2D(4, 3), red(), &doc) == result_OK);
  CHECK(px(doc, 0, 0) == RED);
  CHECK(px(doc, 3, 2) == RED);
  paintingdoc_destroy(doc);

  printf("test: a transparent canvas takes paint, and transparent paint, "
         "fill and pick keep the alpha\n");

  CHECK(paintingdoc_create_filled(SIZE2D(8, 8), clear(), &doc) == result_OK);
  CHECK(px(doc, 0, 0) == CLEAR);
  CHECK(px(doc, 7, 7) == CLEAR);

  paintingdoc_stroke(doc, POINT(0, 3), POINT(7, 3), 1, red());
  CHECK(px(doc, 4, 3) == RED);
  CHECK(px(doc, 4, 2) == CLEAR);

  paintingdoc_stroke(doc, POINT(4, 3), POINT(4, 3), 1, clear());
  CHECK(px(doc, 4, 3) == CLEAR); /* an eraser on a clear canvas cuts a hole */
  CHECK(px(doc, 5, 3) == RED);

  {
    colour_t c;

    CHECK(paintingdoc_pick(doc, POINT(0, 0), &c));
    CHECK(colour_get_alpha(&c) == 0);
    CHECK(paintingdoc_pick(doc, POINT(5, 3), &c));
    CHECK(colour_get_alpha(&c) == 255);
  }

  /* the hole at (4, 3) joins the clear halves, so the fill reaches both,
   * but the red line either side of it is not clear and stays */
  dirty = paintingdoc_fill(doc, POINT(0, 0), black());
  CHECK(!box_is_empty(&dirty));
  CHECK(px(doc, 0, 0) == BLACK);
  CHECK(px(doc, 7, 7) == BLACK);
  CHECK(px(doc, 4, 3) == BLACK);
  CHECK(px(doc, 5, 3) == RED);

  /* filling clear over the red line undoes to it exactly */
  paintingdoc_fill(doc, POINT(5, 3), clear());
  CHECK(px(doc, 5, 3) == CLEAR);
  paintingdoc_undo(doc);
  CHECK(px(doc, 5, 3) == RED);

  printf("test: a transparent canvas saves and loads back with its alpha\n");

  CHECK(test_tmppath(path, sizeof(path), "wuss-paintingdoc-alpha.png"));
  paintingdoc_fill(doc, POINT(0, 0), clear());
  CHECK(bitmap_save_png(NULL, paintingdoc_bitmap(doc), path) == result_OK);
  paintingdoc_destroy(doc);

  CHECK(paintingdoc_create(SIZE2D(2, 2), &doc) == result_OK);
  CHECK(paintingdoc_load(doc, path) == result_OK);
  remove(path);
  CHECK(paintingdoc_bitmap(doc)->size.w == 8);
  CHECK(px(doc, 0, 0) == CLEAR);
  CHECK(px(doc, 4, 3) == CLEAR);
  CHECK(px(doc, 5, 3) == RED);
  paintingdoc_destroy(doc);
  CHECK(paintingdoc_create(SIZE2D(20, 10), &doc) == result_OK);

  printf("test: a width 1 stroke sets just its pixels and reports its box\n");

  dirty = paintingdoc_stroke(doc, POINT(2, 5), POINT(8, 5), 1, black());
  CHECK(px(doc, 2, 5) == BLACK);
  CHECK(px(doc, 5, 5) == BLACK);
  CHECK(px(doc, 8, 5) == BLACK);
  CHECK(px(doc, 5, 4) == WHITE);
  CHECK(px(doc, 5, 6) == WHITE);
  CHECK(px(doc, 9, 5) == WHITE);
  CHECK(dirty.x0 <= 2 && dirty.x1 >= 9 && dirty.y0 <= 5 && dirty.y1 >= 6);

  printf("test: a wide dab is a round brush; one off the canvas is clipped, "
         "not fatal\n");

  dirty = paintingdoc_stroke(doc, POINT(10, 3), POINT(10, 3), 5, red());
  CHECK(px(doc, 10, 3) == RED);
  CHECK(px(doc, 12, 3) == RED);
  CHECK(px(doc, 8, 3) == RED);
  CHECK(px(doc, 13, 3) == WHITE);
  CHECK(px(doc, 12, 1) == WHITE); /* corner of the 5x5 square: not round */

  dirty = paintingdoc_stroke(doc, POINT(-30, -30), POINT(-20, -25), 3, red());
  CHECK(box_is_empty(&dirty));

  dirty = paintingdoc_stroke(doc, POINT(-2, 0), POINT(1, 0), 1, red());
  CHECK(px(doc, 0, 0) == RED);
  CHECK(px(doc, 1, 0) == RED);
  CHECK(dirty.x0 >= 0 && dirty.y0 >= 0);

  paintingdoc_destroy(doc);
  doc = NULL;

  printf("test: a wobbly stroke keeps its spine but its edge wanders, "
         "inside the dirty box\n");

  CHECK(paintingdoc_create(SIZE2D(80, 30), &doc) == result_OK);
  wobble.seed = 1;
  wobble.step = 0;
  dirty = paintingdoc_wobble(doc, POINT(10, 15), POINT(70, 15), 12, 100, 100,
                             black(), &wobble);
  CHECK(wobble.step == 60);
  lo = 30;
  hi = -1;
  for (x = 0; x < 80; x++)
  {
    for (y = 0; y < 30; y++)
    {
      if (px(doc, x, y) != BLACK)
        continue;
      CHECK(box_contains_point(&dirty, x, y));
    }
    if (x < 10 || x > 70)
      continue;
    CHECK(px(doc, x, 15) == BLACK);
    for (y = 0; px(doc, x, y) != BLACK; y++)
      ;
    lo = MIN(lo, y);
    hi = MAX(hi, y);
  }
  CHECK(hi - lo >= 2); /* the top edge is not straight */

  paintingdoc_destroy(doc);
  doc = NULL;

  printf("test: rect fills, outlines inside its corners in either order, and "
         "clips\n");

  CHECK(paintingdoc_create(SIZE2D(20, 20), &doc) == result_OK);

  dirty = paintingdoc_rect(doc, POINT(6, 6), POINT(2, 2), 1, 0, black());
  CHECK(px(doc, 2, 2) == BLACK);
  CHECK(px(doc, 6, 6) == BLACK);
  CHECK(px(doc, 6, 2) == BLACK);
  CHECK(px(doc, 4, 4) == WHITE);
  CHECK(px(doc, 7, 7) == WHITE);
  CHECK(px(doc, 1, 4) == WHITE);
  CHECK(dirty.x0 == 2 && dirty.y0 == 2 && dirty.x1 == 7 && dirty.y1 == 7);

  paintingdoc_rect(doc, POINT(10, 10), POINT(14, 14), 1, 1, red());
  CHECK(px(doc, 12, 12) == RED);
  CHECK(px(doc, 10, 10) == RED);
  CHECK(px(doc, 14, 14) == RED);
  CHECK(px(doc, 15, 14) == WHITE);

  paintingdoc_rect(doc, POINT(15, 15), POINT(30, 30), 1, 1, black());
  CHECK(px(doc, 19, 19) == BLACK);

  dirty = paintingdoc_rect(doc, POINT(40, 40), POINT(50, 50), 1, 1, black());
  CHECK(box_is_empty(&dirty));

  printf("test: a thick outline too wide for the rect fills it\n");

  paintingdoc_rect(doc, POINT(0, 14), POINT(4, 18), 3, 0, red());
  CHECK(px(doc, 2, 16) == RED);

  paintingdoc_destroy(doc);
  doc = NULL;

  printf("test: ellipse fills or outlines the rect between its corners, in "
         "either order, and is undoable\n");

  CHECK(paintingdoc_create(SIZE2D(20, 20), &doc) == result_OK);

  dirty = paintingdoc_ellipse(doc, POINT(12, 12), POINT(2, 2), 1, 0, black());
  CHECK(dirty.x0 == 2 && dirty.y0 == 2 && dirty.x1 == 13 && dirty.y1 == 13);
  CHECK(px(doc, 2, 7) == BLACK);
  CHECK(px(doc, 12, 7) == BLACK);
  CHECK(px(doc, 7, 2) == BLACK);
  CHECK(px(doc, 7, 12) == BLACK);
  CHECK(px(doc, 3, 7) == WHITE); /* the outline is one pixel wide */
  CHECK(px(doc, 7, 7) == WHITE);
  CHECK(px(doc, 2, 2) == WHITE); /* the corners are cut off */

  paintingdoc_ellipse(doc, POINT(14, 14), POINT(18, 18), 1, 1, red());
  CHECK(px(doc, 16, 16) == RED);
  CHECK(px(doc, 14, 16) == RED);
  CHECK(px(doc, 16, 14) == RED);
  CHECK(px(doc, 14, 14) == WHITE);

  paintingdoc_undo(doc);
  CHECK(px(doc, 16, 16) == WHITE);
  CHECK(px(doc, 2, 7) == BLACK);

  paintingdoc_destroy(doc);
  doc = NULL;

  printf("test: path fills the polygon or outlines it closed; too few "
         "points do nothing\n");

  CHECK(paintingdoc_create(SIZE2D(20, 20), &doc) == result_OK);

  {
    static const point_t square[] =
    {
      { 2, 2 }, { 10, 2 }, { 10, 10 }, { 2, 10 }
    };
    static const point_t corner[] =
    {
      { 2, 12 }, { 10, 12 }, { 10, 18 }
    };

    dirty = paintingdoc_path(doc, square, 0, 1, 0, black());
    CHECK(box_is_empty(&dirty));
    dirty = paintingdoc_path(doc, square, 2, 1, 1, black());
    CHECK(box_is_empty(&dirty));
    CHECK(!paintingdoc_can_undo(doc));

    dirty = paintingdoc_path(doc, square, 4, 1, 1, red());
    CHECK(dirty.x0 == 2 && dirty.y0 == 2 && dirty.x1 == 11 && dirty.y1 == 11);
    CHECK(px(doc, 6, 6) == RED);
    CHECK(px(doc, 2, 6) == RED);
    CHECK(px(doc, 1, 6) == WHITE);
    CHECK(px(doc, 11, 6) == WHITE);

    paintingdoc_path(doc, corner, 3, 1, 0, black());
    CHECK(px(doc, 6, 12) == BLACK);
    CHECK(px(doc, 10, 15) == BLACK);
    CHECK(px(doc, 6, 15) == BLACK); /* the closing edge, back to the start */
    CHECK(px(doc, 8, 14) == WHITE); /* inside is left alone */
    CHECK(px(doc, 4, 16) == WHITE);
  }

  n = 0;
  while (paintingdoc_can_undo(doc))
  {
    paintingdoc_undo(doc);
    n++;
  }
  CHECK(n == 2);
  CHECK(px(doc, 6, 6) == WHITE);

  paintingdoc_destroy(doc);
  doc = NULL;

  printf("test: flood fill stops at an outline, fills exactly the region, and "
         "reports its box\n");

  CHECK(paintingdoc_create(SIZE2D(20, 20), &doc) == result_OK);
  paintingdoc_rect(doc, POINT(5, 5), POINT(14, 14), 1, 0, black());

  dirty = paintingdoc_fill(doc, POINT(8, 8), red());
  CHECK(px(doc, 8, 8) == RED);
  CHECK(px(doc, 6, 6) == RED);
  CHECK(px(doc, 13, 13) == RED);
  CHECK(px(doc, 5, 8) == BLACK);
  CHECK(px(doc, 2, 2) == WHITE);
  CHECK(px(doc, 19, 19) == WHITE);
  CHECK(dirty.x0 == 6 && dirty.y0 == 6 && dirty.x1 == 14 && dirty.y1 == 14);

  printf("test: flood fill is 4-connected: a one pixel diagonal line is a "
         "wall\n");

  paintingdoc_destroy(doc);
  doc = NULL;
  CHECK(paintingdoc_create(SIZE2D(10, 10), &doc) == result_OK);
  paintingdoc_stroke(doc, POINT(0, 0), POINT(9, 9), 1, black());

  paintingdoc_fill(doc, POINT(5, 0), red());
  CHECK(px(doc, 5, 0) == RED);
  CHECK(px(doc, 9, 8) == RED);
  CHECK(px(doc, 0, 5) == WHITE);
  CHECK(px(doc, 8, 9) == WHITE);
  CHECK(px(doc, 4, 4) == BLACK);

  printf("test: pick reads a canvas pixel back as a colour, and refuses "
         "off the canvas\n");

  {
    colour_t c;

    CHECK(paintingdoc_pick(doc, POINT(5, 0), &c));
    CHECK(c.primary == red().primary);
    CHECK(!paintingdoc_pick(doc, POINT(-1, 0), &c));
    CHECK(!paintingdoc_pick(doc, POINT(0, 99), &c));
  }

  printf("test: filling with the colour already there, or off the canvas, "
         "changes nothing and takes no undo step\n");

  dirty = paintingdoc_fill(doc, POINT(5, 0), red());
  CHECK(box_is_empty(&dirty));
  dirty = paintingdoc_fill(doc, POINT(-1, 3), red());
  CHECK(box_is_empty(&dirty));
  dirty = paintingdoc_fill(doc, POINT(3, 99), red());
  CHECK(box_is_empty(&dirty));

  /* only the one real fill above left a step */
  n = 0;
  while (paintingdoc_can_undo(doc))
  {
    paintingdoc_undo(doc);
    n++;
  }
  CHECK(n == 1);

  paintingdoc_destroy(doc);
  doc = NULL;

  printf("test: flood fill of a large blank canvas fills every pixel\n");

  CHECK(paintingdoc_create(SIZE2D(640, 480), &doc) == result_OK);
  dirty = paintingdoc_fill(doc, POINT(320, 240), red());
  CHECK(dirty.x0 == 0 && dirty.y0 == 0 && dirty.x1 == 640 && dirty.y1 == 480);
  n = 0;
  for (y = 0; y < 480; y++)
    for (x = 0; x < 640; x++)
      n += px(doc, x, y) == RED;
  CHECK(n == 640 * 480);

  printf("test: flood fill covers a winding region (a serpentine corridor)\n");

  paintingdoc_destroy(doc);
  doc = NULL;
  CHECK(paintingdoc_create(SIZE2D(41, 41), &doc) == result_OK);

  /* walls on every other row, each with a gap alternating right and left */
  for (y = 1; y < 41; y += 2)
  {
    paintingdoc_stroke(doc, POINT(0, y), POINT(40, y), 1, black());
    x = (y / 2) % 2 ? 0 : 40;
    paintingdoc_stroke(doc, POINT(x, y), POINT(x, y), 1,
                    colour_rgb(255, 255, 255));
  }

  paintingdoc_fill(doc, POINT(20, 0), red());
  CHECK(px(doc, 20, 40) == RED); /* reached the far end of the corridor */
  CHECK(px(doc, 20, 1) == BLACK);

  paintingdoc_destroy(doc);
  doc = NULL;

  printf("test: undo restores the canvas to the last checkpoint, newest "
         "first\n");

  CHECK(paintingdoc_create(SIZE2D(20, 20), &doc) == result_OK);
  CHECK(paintingdoc_undo(doc).x1 <= 0 && !paintingdoc_can_undo(doc));

  CHECK(paintingdoc_checkpoint(doc) == result_OK);
  paintingdoc_stroke(doc, POINT(1, 1), POINT(10, 1), 1, black());
  CHECK(paintingdoc_checkpoint(doc) == result_OK);
  paintingdoc_stroke(doc, POINT(1, 3), POINT(10, 3), 1, red());
  CHECK(paintingdoc_can_undo(doc));

  dirty = paintingdoc_undo(doc);
  CHECK(dirty.x0 == 0 && dirty.y0 == 0 && dirty.x1 == 20 && dirty.y1 == 20);
  CHECK(px(doc, 5, 1) == BLACK);
  CHECK(px(doc, 5, 3) == WHITE);

  paintingdoc_undo(doc);
  CHECK(px(doc, 5, 1) == WHITE);
  CHECK(!paintingdoc_can_undo(doc));

  printf("test: rect and fill each take their own undo step\n");

  paintingdoc_rect(doc, POINT(2, 2), POINT(8, 8), 1, 1, black());
  paintingdoc_fill(doc, POINT(15, 15), red());
  CHECK(px(doc, 15, 15) == RED);
  paintingdoc_undo(doc);
  CHECK(px(doc, 15, 15) == WHITE);
  CHECK(px(doc, 5, 5) == BLACK);
  paintingdoc_undo(doc);
  CHECK(px(doc, 5, 5) == WHITE);
  CHECK(!paintingdoc_can_undo(doc));

  printf("test: gradient runs along its ramp across the canvas, clamps "
         "beyond its ends, and a click does nothing\n");

  for (i = 0; i < 256; i++)
    ramp[i] = colour_mix_rgba(black(), red(), i, 255);

  dirty = paintingdoc_gradient(doc, POINT(5, 5), POINT(5, 5), ramp,
                               screen_GRADIENT_LINEAR);
  CHECK(box_is_empty(&dirty));
  CHECK(!paintingdoc_can_undo(doc));

  dirty = paintingdoc_gradient(doc, POINT(5, 0), POINT(15, 0), ramp,
                               screen_GRADIENT_LINEAR);
  CHECK(dirty.x0 == 0 && dirty.y0 == 0 && dirty.x1 == 20 && dirty.y1 == 20);
  CHECK(px(doc, 0, 7) == BLACK);
  CHECK(px(doc, 5, 19) == BLACK);
  CHECK(px(doc, 10, 3) == 0xFF800000u);
  CHECK(px(doc, 15, 0) == RED);
  CHECK(px(doc, 19, 12) == RED);
  paintingdoc_undo(doc);
  CHECK(px(doc, 10, 3) == WHITE);
  CHECK(!paintingdoc_can_undo(doc));

  printf("test: undo keeps at most PAINTINGDOC_UNDO_MAX steps, dropping the "
         "oldest\n");

  for (i = 0; i < PAINTINGDOC_UNDO_MAX + 5; i++)
  {
    CHECK(paintingdoc_checkpoint(doc) == result_OK);
    paintingdoc_stroke(doc, POINT(i % 20, 0), POINT(i % 20, 0), 1, black());
  }

  n = 0;
  while (paintingdoc_can_undo(doc))
  {
    paintingdoc_undo(doc);
    n++;
  }
  CHECK(n == PAINTINGDOC_UNDO_MAX);
  /* the five oldest steps were dropped: their strokes cannot be undone */
  CHECK(px(doc, 0, 0) == BLACK);
  CHECK(px(doc, 4, 0) == BLACK);
  CHECK(px(doc, 5, 0) == WHITE);

  printf("test: loading a paletted or an RGB PNG resizes the canvas, drops "
         "the undo history and keeps the picture\n");

  snprintf(path, sizeof(path), "%s/resources/test/wuss/painting/bob-lady.png",
           resources);
  CHECK(paintingdoc_checkpoint(doc) == result_OK);
  CHECK(paintingdoc_load(doc, path) == result_OK);
  CHECK(paintingdoc_bitmap(doc)->size.w == 64);
  CHECK(paintingdoc_bitmap(doc)->size.h == 64);
  CHECK(!paintingdoc_can_undo(doc));

  /* a sprite is not a blank white sheet */
  n = 0;
  for (y = 0; y < 64; y++)
    for (x = 0; x < 64; x++)
      n += px(doc, x, y) != WHITE;
  CHECK(n > 100);

  snprintf(path, sizeof(path), "%s/resources/test/wuss/painting/rgb512.png",
           resources);
  CHECK(paintingdoc_load(doc, path) == result_OK);
  CHECK(paintingdoc_bitmap(doc)->size.w == 512);
  CHECK(paintingdoc_bitmap(doc)->size.h == 512);

  printf("test: a PNG that will not load leaves the canvas alone\n");

  paintingdoc_stroke(doc, POINT(5, 5), POINT(5, 5), 1, red());
  snprintf(path, sizeof(path),
           "%s/resources/test/wuss/painting/no-such-file.png", resources);
  CHECK(paintingdoc_load(doc, path) != result_OK);
  CHECK(paintingdoc_bitmap(doc)->size.w == 512);
  CHECK(px(doc, 5, 5) == RED);

  printf("test: a saved canvas loads back the same\n");

  CHECK(test_tmppath(path, sizeof(path), "wuss-paintingdoc-test.png"));
  before = px(doc, 6, 5);
  after  = px(doc, 300, 400);
  CHECK(bitmap_save_png(NULL, paintingdoc_bitmap(doc), path) == result_OK);
  paintingdoc_destroy(doc);

  CHECK(paintingdoc_create(SIZE2D(8, 8), &doc) == result_OK);
  CHECK(paintingdoc_load(doc, path) == result_OK);
  remove(path);
  CHECK(paintingdoc_bitmap(doc)->size.w == 512);
  CHECK(px(doc, 5, 5) == RED);
  CHECK(px(doc, 6, 5) == before);
  CHECK(px(doc, 300, 400) == after);

#ifdef WUSS_ZXGAME
  printf("test: a ZX Spectrum screenshot loads, but only at its exact "
         "length\n");

  CHECK(test_tmppath(path, sizeof(path), "wuss-paintingdoc-test.scr"));
  CHECK(write_zxscreen(path, 6911));
  CHECK(paintingdoc_load(doc, path) != result_OK);
  CHECK(write_zxscreen(path, 6913));
  CHECK(paintingdoc_load(doc, path) != result_OK);
  CHECK(paintingdoc_bitmap(doc)->size.w == 512);
  CHECK(write_zxscreen(path, 6912));
  CHECK(paintingdoc_load(doc, path) == result_OK);
  CHECK(test_zxscreen_flash(path));
  remove(path);
  CHECK(paintingdoc_bitmap(doc)->size.w == 256);
  CHECK(paintingdoc_bitmap(doc)->size.h == 192);
  CHECK(px(doc, 0, 0) == RED);          /* bright red ink */
  CHECK(px(doc, 1, 0) == 0xFF0000FFu);  /* bright blue paper */
  CHECK(px(doc, 0, 1) == 0xFF0000FFu);
  CHECK(px(doc, 15, 65) == 0xFF00CD00u); /* dim green ink */
  CHECK(px(doc, 14, 65) == BLACK);
#endif

  paintingdoc_destroy(doc);

  printf("test: the wand selects the connected similar colour\n");

  CHECK(paintingdoc_create(SIZE2D(8, 8), &doc) == result_OK);
  paintingdoc_stroke(doc, POINT(0, 3), POINT(7, 3), 1, red());

  /* exact: the white above the red line, which walls it off */
  CHECK(paintingdoc_select_similar(doc, POINT(1, 1), 0,
                                   paintingdoc_SELOP_REPLACE) == result_OK);
  dirty = paintingdoc_selection_bounds(doc);
  CHECK(dirty.x0 == 0 && dirty.y0 == 0 && dirty.x1 == 8 && dirty.y1 == 3);

  /* wide enough to take red too: the whole canvas */
  CHECK(paintingdoc_select_similar(doc, POINT(1, 1), 255,
                                   paintingdoc_SELOP_REPLACE) == result_OK);
  dirty = paintingdoc_selection_bounds(doc);
  CHECK(dirty.x0 == 0 && dirty.y0 == 0 && dirty.x1 == 8 && dirty.y1 == 8);

  /* off the canvas: nothing */
  CHECK(paintingdoc_select_similar(doc, POINT(8, 0), 0,
                                   paintingdoc_SELOP_REPLACE) == result_OK);
  CHECK(!paintingdoc_has_selection(doc));

  paintingdoc_destroy(doc);

  printf("test: a new area can join or leave the selection\n");

  CHECK(paintingdoc_create(SIZE2D(8, 8), &doc) == result_OK);

  CHECK(paintingdoc_select_rect(doc, (box_t) { 0, 0, 2, 2 },
                                paintingdoc_SELOP_REPLACE) == result_OK);
  CHECK(paintingdoc_select_rect(doc, (box_t) { 6, 6, 8, 8 },
                                paintingdoc_SELOP_ADD) == result_OK);
  dirty = paintingdoc_selection_bounds(doc);
  CHECK(dirty.x0 == 0 && dirty.y0 == 0 && dirty.x1 == 8 && dirty.y1 == 8);

  /* only the selected corners take paint */
  paintingdoc_rect(doc, POINT(0, 0), POINT(7, 7), 1, 1, red());
  CHECK(px(doc, 1, 1) == RED);
  CHECK(px(doc, 7, 7) == RED);
  CHECK(px(doc, 4, 4) == WHITE);

  /* taking the first corner away leaves the second */
  CHECK(paintingdoc_select_rect(doc, (box_t) { 0, 0, 2, 2 },
                                paintingdoc_SELOP_SUBTRACT) == result_OK);
  dirty = paintingdoc_selection_bounds(doc);
  CHECK(dirty.x0 == 6 && dirty.y0 == 6 && dirty.x1 == 8 && dirty.y1 == 8);

  /* taking everything away leaves nothing */
  CHECK(paintingdoc_select_similar(doc, POINT(4, 4), 255,
                                   paintingdoc_SELOP_SUBTRACT) == result_OK);
  CHECK(!paintingdoc_has_selection(doc));

  paintingdoc_destroy(doc);

  printf("test: lifting and placing the selection moves its pixels and "
         "leaves the colour given behind\n");

  CHECK(paintingdoc_create(SIZE2D(8, 8), &doc) == result_OK);

  /* nothing to lift without a selection */
  CHECK(paintingdoc_lift(doc) == result_BAD_ARG);

  paintingdoc_rect(doc, POINT(0, 0), POINT(1, 1), 1, 1, red());
  CHECK(paintingdoc_select_rect(doc, (box_t) { 0, 0, 2, 2 },
                                paintingdoc_SELOP_REPLACE) == result_OK);
  CHECK(paintingdoc_lift(doc) == result_OK);

  /* placing twice starts from the lift each time, not the last place */
  leave = black();
  dirty = paintingdoc_place(doc, 1, 1, &leave);
  dirty = paintingdoc_place(doc, 3, 2, &leave);
  CHECK(dirty.x0 == 0 && dirty.y0 == 0 && dirty.x1 == 5 && dirty.y1 == 4);
  paintingdoc_drop(doc);

  CHECK(px(doc, 0, 0) == BLACK && px(doc, 1, 1) == BLACK);
  CHECK(px(doc, 3, 2) == RED && px(doc, 4, 3) == RED);
  CHECK(px(doc, 2, 2) == WHITE && px(doc, 5, 4) == WHITE);
  dirty = paintingdoc_selection_bounds(doc);
  CHECK(dirty.x0 == 3 && dirty.y0 == 2 && dirty.x1 == 5 && dirty.y1 == 4);

  /* dropped, so placing does nothing; one undo puts it all back */
  dirty = paintingdoc_place(doc, 0, 0, &leave);
  CHECK(box_is_empty(&dirty));
  paintingdoc_undo(doc);
  CHECK(px(doc, 0, 0) == RED && px(doc, 3, 2) == WHITE);

  /* copied partly off the canvas: the original stays and the selection is
   * clipped */
  CHECK(paintingdoc_select_rect(doc, (box_t) { 0, 0, 2, 2 },
                                paintingdoc_SELOP_REPLACE) == result_OK);
  CHECK(paintingdoc_lift(doc) == result_OK);
  paintingdoc_place(doc, 7, 7, NULL);
  paintingdoc_drop(doc);
  dirty = paintingdoc_selection_bounds(doc);
  CHECK(dirty.x0 == 7 && dirty.y0 == 7 && dirty.x1 == 8 && dirty.y1 == 8);
  CHECK(px(doc, 7, 7) == RED);
  CHECK(px(doc, 0, 0) == RED && px(doc, 1, 1) == RED);

  paintingdoc_destroy(doc);

  printf("test: nudges keep the pixels lifted: there and back restores what "
         "they passed over, as one undo step\n");

  CHECK(paintingdoc_create(SIZE2D(8, 1), &doc) == result_OK);
  paintingdoc_rect(doc, POINT(0, 0), POINT(0, 0), 1, 1, red());
  paintingdoc_rect(doc, POINT(2, 0), POINT(2, 0), 1, 1, black());
  CHECK(paintingdoc_select_rect(doc, (box_t) { 0, 0, 1, 1 },
                                paintingdoc_SELOP_REPLACE) == result_OK);
  leave = clear();
  for (i = 0; i < 3; i++)
    (void) paintingdoc_nudge(doc, 1, 0, &leave);
  CHECK(px(doc, 3, 0) == RED);
  for (i = 0; i < 3; i++)
    (void) paintingdoc_nudge(doc, -1, 0, &leave);
  CHECK(px(doc, 0, 0) == RED && px(doc, 2, 0) == BLACK);
  (void) paintingdoc_nudge(doc, 1, 0, &leave);
  paintingdoc_undo(doc);
  CHECK(px(doc, 0, 0) == RED && px(doc, 1, 0) == WHITE);
  CHECK(px(doc, 2, 0) == BLACK);
  paintingdoc_undo(doc); /* the black rect: the nudges were one step */
  CHECK(px(doc, 0, 0) == RED && px(doc, 2, 0) == WHITE);

  paintingdoc_destroy(doc);

  printf("test: pasted pixels float: moving them leaves the canvas beneath "
         "as it was\n");

  CHECK(paintingdoc_create(SIZE2D(8, 8), &doc) == result_OK);
  {
    paintingdoc_clip_t clip = { 0 };

    CHECK(paintingdoc_copy(doc, &clip) == result_BAD_ARG);

    paintingdoc_rect(doc, POINT(0, 0), POINT(1, 1), 1, 1, red());
    CHECK(paintingdoc_select_rect(doc, (box_t) { 0, 0, 2, 2 },
                                  paintingdoc_SELOP_REPLACE) == result_OK);
    CHECK(paintingdoc_copy(doc, &clip) == result_OK);
    CHECK(clip.at.x == 0 && clip.at.y == 0);
    CHECK(clip.bm.size.w == 2 && clip.bm.size.h == 2);

    dirty = paintingdoc_paste(doc, &clip, POINT(4, 4));
    CHECK(dirty.x0 == 4 && dirty.y0 == 4 && dirty.x1 == 6 && dirty.y1 == 6);
    CHECK(px(doc, 4, 4) == RED && px(doc, 5, 5) == RED);

    /* floating: no hole is left, whatever colour is given */
    leave = black();
    CHECK(paintingdoc_lift(doc) == result_OK);
    paintingdoc_place(doc, 2, 0, &leave);
    paintingdoc_drop(doc);
    CHECK(px(doc, 4, 4) == WHITE && px(doc, 6, 4) == RED);

    /* still floating after a drop, and kept while dragged off the canvas */
    CHECK(paintingdoc_lift(doc) == result_OK);
    paintingdoc_place(doc, 10, 0, &leave);
    paintingdoc_drop(doc);
    CHECK(!paintingdoc_has_selection(doc) && px(doc, 6, 4) == WHITE);
    CHECK(paintingdoc_lift(doc) == result_OK);
    paintingdoc_place(doc, -10, 2, &leave);
    paintingdoc_drop(doc);
    CHECK(px(doc, 6, 6) == RED && px(doc, 7, 7) == RED);
    CHECK(px(doc, 6, 4) == WHITE);

    /* the paste and its moves are one undo step */
    paintingdoc_undo(doc);
    CHECK(px(doc, 6, 6) == WHITE && px(doc, 0, 0) == RED);

    /* a paste mid-stroke, its checkpoint taken, still lands */
    paintingdoc_hold(doc, 1);
    paintingdoc_rect(doc, POINT(7, 0), POINT(7, 0), 1, 1, black());
    dirty = paintingdoc_paste(doc, &clip, POINT(4, 4));
    CHECK(!box_is_empty(&dirty) && px(doc, 4, 4) == RED);
    paintingdoc_hold(doc, 0);

    paintingdoc_clip_free(&clip);
  }
  paintingdoc_destroy(doc);

  printf("test: transforms flip and turn the canvas; undo restores its "
         "size\n");

  /* a 4x2 canvas, red at its top left */
  CHECK(paintingdoc_create(SIZE2D(4, 2), &doc) == result_OK);
  paintingdoc_stroke(doc, POINT(0, 0), POINT(0, 0), 1, red());

  paintingdoc_transform(doc, orient_FLIP_H);
  CHECK(px(doc, 3, 0) == RED && px(doc, 0, 0) == WHITE);
  paintingdoc_transform(doc, orient_FLIP_V);
  CHECK(px(doc, 3, 1) == RED && px(doc, 3, 0) == WHITE);
  paintingdoc_transform(doc, orient_ROTATE_180);
  CHECK(px(doc, 0, 0) == RED);

  CHECK(paintingdoc_select_all(doc) == result_OK);
  dirty = paintingdoc_transform(doc, orient_ROTATE_CW);
  CHECK(!paintingdoc_has_selection(doc));
  CHECK(paintingdoc_bitmap(doc)->size.w == 2);
  CHECK(paintingdoc_bitmap(doc)->size.h == 4);
  CHECK(dirty.x1 == 2 && dirty.y1 == 4);
  CHECK(px(doc, 1, 0) == RED && px(doc, 0, 0) == WHITE);

  paintingdoc_transform(doc, orient_ROTATE_CCW);
  paintingdoc_transform(doc, orient_ROTATE_CCW);
  CHECK(paintingdoc_bitmap(doc)->size.w == 2);
  CHECK(px(doc, 0, 3) == RED);

  /* back through the turns, then forward again */
  paintingdoc_undo(doc);
  paintingdoc_undo(doc);
  CHECK(paintingdoc_bitmap(doc)->size.w == 2);
  CHECK(px(doc, 1, 0) == RED);
  paintingdoc_undo(doc);
  CHECK(paintingdoc_bitmap(doc)->size.w == 4);
  CHECK(px(doc, 0, 0) == RED);
  paintingdoc_redo(doc);
  CHECK(paintingdoc_bitmap(doc)->size.h == 4);
  CHECK(px(doc, 1, 0) == RED);

  /* drawing still reaches the whole of the turned canvas */
  paintingdoc_stroke(doc, POINT(1, 3), POINT(1, 3), 1, black());
  CHECK(px(doc, 1, 3) == BLACK);
  paintingdoc_destroy(doc);

  printf("test: transforms turn the selection about its centre, leaving a "
         "colour behind\n");

  /* a 3x2 selection at 1,1, red at its top left */
  CHECK(paintingdoc_create(SIZE2D(8, 8), &doc) == result_OK);
  paintingdoc_stroke(doc, POINT(1, 1), POINT(1, 1), 1, red());
  CHECK(paintingdoc_select_rect(doc, (box_t) { 1, 1, 4, 3 },
                                paintingdoc_SELOP_REPLACE) == result_OK);

  dirty = paintingdoc_transform_selection(doc, orient_ROTATE_CW, black());
  CHECK(!box_is_empty(&dirty));
  CHECK(paintingdoc_bitmap(doc)->size.w == 8);
  dirty = paintingdoc_selection_bounds(doc);
  CHECK(dirty.x0 == 1 && dirty.y0 == 1 && dirty.x1 == 3 && dirty.y1 == 4);
  CHECK(px(doc, 2, 1) == RED && px(doc, 1, 1) == WHITE);
  CHECK(px(doc, 3, 1) == BLACK);

  /* floating already: a flip joins the turn's undo step */
  paintingdoc_transform_selection(doc, orient_FLIP_H, black());
  CHECK(px(doc, 1, 1) == RED && px(doc, 2, 1) == WHITE);
  paintingdoc_undo(doc);
  CHECK(px(doc, 1, 1) == RED && px(doc, 3, 1) == WHITE);
  paintingdoc_destroy(doc);

  printf("test: resize crops within the canvas and grows it beyond, "
         "filling\n");

  /* a 4x4 white canvas, red at 2,1 */
  CHECK(paintingdoc_create(SIZE2D(4, 4), &doc) == result_OK);
  paintingdoc_stroke(doc, POINT(2, 1), POINT(2, 1), 1, red());

  CHECK(paintingdoc_select_rect(doc, (box_t) { 2, 1, 4, 3 },
                                paintingdoc_SELOP_REPLACE) == result_OK);
  dirty = paintingdoc_resize(doc, paintingdoc_selection_bounds(doc),
                             black());
  CHECK(!paintingdoc_has_selection(doc));
  CHECK(dirty.x1 == 2 && dirty.y1 == 2);
  CHECK(paintingdoc_bitmap(doc)->size.w == 2);
  CHECK(px(doc, 0, 0) == RED && px(doc, 1, 1) == WHITE);

  /* a border of one pixel all round, filled */
  paintingdoc_resize(doc, (box_t) { -1, -1, 3, 3 }, clear());
  CHECK(paintingdoc_bitmap(doc)->size.w == 4);
  CHECK(px(doc, 0, 0) == CLEAR && px(doc, 3, 3) == CLEAR);
  CHECK(px(doc, 1, 1) == RED && px(doc, 2, 2) == WHITE);

  /* wholly off the old canvas: all fill */
  paintingdoc_resize(doc, (box_t) { 10, 10, 12, 11 }, red());
  CHECK(px(doc, 0, 0) == RED && px(doc, 1, 0) == RED);

  /* an empty box changes nothing */
  dirty = paintingdoc_resize(doc, (box_t) { 0, 0, 0, 5 }, red());
  CHECK(box_is_empty(&dirty) && paintingdoc_bitmap(doc)->size.w == 2);

  paintingdoc_undo(doc);
  paintingdoc_undo(doc);
  CHECK(paintingdoc_bitmap(doc)->size.w == 2);
  paintingdoc_undo(doc);
  CHECK(paintingdoc_bitmap(doc)->size.w == 4 && px(doc, 2, 1) == RED);
  paintingdoc_destroy(doc);

  printf("test: scale resizes every layer by nearest neighbour; undo puts "
         "the old size back\n");

  /* a 2x2 white canvas, red at 1,0 */
  CHECK(paintingdoc_create(SIZE2D(2, 2), &doc) == result_OK);
  paintingdoc_stroke(doc, POINT(1, 0), POINT(1, 0), 1, red());
  CHECK(paintingdoc_layer_add(doc) == result_OK);
  paintingdoc_stroke(doc, POINT(0, 1), POINT(0, 1), 1, black());

  dirty = paintingdoc_scale(doc, SIZE2D(4, 4));
  CHECK(dirty.x1 == 4 && dirty.y1 == 4);
  CHECK(paintingdoc_bitmap(doc)->size.w == 4);
  CHECK(px(doc, 2, 0) == RED && px(doc, 3, 1) == RED);
  CHECK(px(doc, 1, 1) == WHITE && px(doc, 1, 3) == BLACK);
  CHECK(paintingdoc_layer_get(doc, 1)->bm.size.w == 4);

  dirty = paintingdoc_scale(doc, SIZE2D(0, 4));
  CHECK(box_is_empty(&dirty));

  paintingdoc_undo(doc);
  CHECK(paintingdoc_bitmap(doc)->size.w == 2 && px(doc, 1, 0) == RED);
  paintingdoc_destroy(doc);

  printf("test: trim bounds cover the bottom layer's pixels unlike its "
         "corner and the opaque pixels above\n");

  CHECK(paintingdoc_create(SIZE2D(8, 8), &doc) == result_OK);
  dirty = paintingdoc_trim_bounds(doc);
  CHECK(box_is_empty(&dirty));

  paintingdoc_stroke(doc, POINT(2, 3), POINT(2, 3), 1, red());
  dirty = paintingdoc_trim_bounds(doc);
  CHECK(dirty.x0 == 2 && dirty.y0 == 3 && dirty.x1 == 3 && dirty.y1 == 4);

  CHECK(paintingdoc_layer_add(doc) == result_OK);
  paintingdoc_stroke(doc, POINT(5, 1), POINT(5, 1), 1, red());
  dirty = paintingdoc_trim_bounds(doc);
  CHECK(dirty.x0 == 2 && dirty.y0 == 1 && dirty.x1 == 6 && dirty.y1 == 4);

  paintingdoc_resize(doc, dirty, red());
  CHECK(paintingdoc_bitmap(doc)->size.w == 4);
  CHECK(paintingdoc_bitmap(doc)->size.h == 3);
  CHECK(px(doc, 0, 2) == RED && px(doc, 3, 0) == RED);
  CHECK(px(doc, 0, 0) == WHITE);
  paintingdoc_destroy(doc);

  printf("test: a brush runs dry: solid while over half full, then thinning, "
         "then nothing\n");

  CHECK(paintingdoc_create(SIZE2D(100, 9), &doc) == result_OK);
  {
    paint_pot_t pot;
    int         painted;

    pot.seed = 1;
    pot.load = 40;
    pot.left = pot.load;

    /* two segments, so the shared stamp at x = 10 is paid for once */
    paintingdoc_brush(doc, POINT(0, 4), POINT(10, 4),
                      paint_NOZZLE_SQUARE, 5, black(), &pot);
    paintingdoc_brush(doc, POINT(10, 4), POINT(99, 4),
                      paint_NOZZLE_SQUARE, 5, black(), &pot);
    CHECK(pot.left == 0);

    for (x = 0; x <= 19; x++) /* stamps 0..19, the solid half */
      CHECK(px(doc, x, 2) == BLACK && px(doc, x, 6) == BLACK);

    painted = 0;
    for (x = 25; x <= 35; x++)
      for (y = 2; y <= 6; y++)
        painted += px(doc, x, y) == BLACK;
    CHECK(painted > 0 && painted < 11 * 5); /* speckled */

    for (x = 43; x < 100; x++) /* past the last stamp's reach */
      CHECK(px(doc, x, 4) == WHITE);

    /* no pot paints the whole way */
    paintingdoc_brush(doc, POINT(0, 4), POINT(99, 4),
                      paint_NOZZLE_SQUARE, 5, black(), NULL);
    CHECK(px(doc, 99, 4) == BLACK);
  }
  paintingdoc_destroy(doc);

  printf("test: layers draw on the current one, composite at their "
         "opacity, move, hide and undo\n");

  /* white below, red at 1,0 on a layer above */
  CHECK(paintingdoc_create(SIZE2D(3, 1), &doc) == result_OK);
  CHECK(paintingdoc_layer_add(doc) == result_OK);
  CHECK(paintingdoc_layers(doc) == 2 && paintingdoc_layer(doc) == 1);
  CHECK(px(doc, 1, 0) == WHITE);
  CHECK(paintingdoc_checkpoint(doc) == result_OK);
  paintingdoc_stroke(doc, POINT(1, 0), POINT(1, 0), 1, red());
  CHECK(px(doc, 0, 0) == WHITE && px(doc, 1, 0) == RED);

  /* half opacity mixes; hidden shows the white below */
  paintingdoc_layer_show(doc, 1, 1, 128);
  CHECK(px(doc, 1, 0) == 0xFFFF7F7Fu);
  paintingdoc_layer_show(doc, 1, 0, 255);
  CHECK(px(doc, 1, 0) == WHITE);
  paintingdoc_layer_show(doc, 1, 1, 255);

  /* moved below, the white layer covers it */
  CHECK(paintingdoc_layer_move(doc, 1) == result_BAD_ARG);
  CHECK(paintingdoc_layer_move(doc, -1) == result_OK);
  CHECK(paintingdoc_layer(doc) == 0 && px(doc, 1, 0) == WHITE);

  /* flips take every layer with them */
  paintingdoc_transform(doc, orient_FLIP_H);
  paintingdoc_layer_move(doc, 1);
  CHECK(px(doc, 1, 0) == RED);

  /* undo the move, the flip and the move back, then the stroke */
  paintingdoc_undo(doc);
  paintingdoc_undo(doc);
  paintingdoc_undo(doc);
  CHECK(paintingdoc_layer(doc) == 1 && px(doc, 1, 0) == RED);
  paintingdoc_undo(doc);
  CHECK(px(doc, 1, 0) == WHITE);
  paintingdoc_redo(doc);
  CHECK(px(doc, 1, 0) == RED);

  /* deleting the last layer fails; deleting the red one leaves white */
  CHECK(paintingdoc_layer_delete(doc) == result_OK);
  CHECK(paintingdoc_layers(doc) == 1 && px(doc, 1, 0) == WHITE);
  CHECK(paintingdoc_layer_delete(doc) == result_BAD_ARG);
  paintingdoc_undo(doc);
  CHECK(paintingdoc_layers(doc) == 2 && px(doc, 1, 0) == RED);
  paintingdoc_destroy(doc);

  printf("test: undo of a layer step leaves the surviving layers' look\n");

  CHECK(paintingdoc_create(SIZE2D(3, 1), &doc) == result_OK);
  CHECK(paintingdoc_layer_add(doc) == result_OK);
  paintingdoc_layer_show(doc, 0, 0, 77);
  paintingdoc_layer_lock(doc, 0, 1);
  paintingdoc_undo(doc);
  CHECK(paintingdoc_layers(doc) == 1);
  CHECK(paintingdoc_layer_get(doc, 0)->visible == 0);
  CHECK(paintingdoc_layer_get(doc, 0)->opacity == 77);
  CHECK(paintingdoc_layer_get(doc, 0)->locked == 1);
  paintingdoc_destroy(doc);

  printf("test: drawing clipped to the selection keeps the current layer's "
         "pixels outside it after a layer switch\n");

  CHECK(paintingdoc_create(SIZE2D(3, 1), &doc) == result_OK);
  CHECK(paintingdoc_layer_add(doc) == result_OK);
  CHECK(paintingdoc_select_rect(doc, (box_t) { 0, 0, 1, 1 },
                                paintingdoc_SELOP_REPLACE) == result_OK);
  CHECK(paintingdoc_checkpoint(doc) == result_OK);
  paintingdoc_layer_select(doc, 0);
  paintingdoc_stroke(doc, POINT(0, 0), POINT(2, 0), 1, red());
  CHECK(px(doc, 0, 0) == RED && px(doc, 2, 0) == WHITE);
  paintingdoc_destroy(doc);

  printf("test: drawing changes only the editable channels, with or without "
         "a selection, and undo puts them back\n");

  CHECK(paintingdoc_create(SIZE2D(3, 1), &doc) == result_OK);
  paintingdoc_set_channels(doc, 0x0000FF00u); /* green alone */
  CHECK(paintingdoc_checkpoint(doc) == result_OK);
  paintingdoc_stroke(doc, POINT(0, 0), POINT(2, 0), 1, black());
  CHECK(px(doc, 0, 0) == 0xFFFF00FFu && px(doc, 2, 0) == 0xFFFF00FFu);

  paintingdoc_set_channels(doc, 0xFF000000u); /* alpha alone */
  CHECK(paintingdoc_select_rect(doc, (box_t) { 0, 0, 1, 1 },
                                paintingdoc_SELOP_REPLACE) == result_OK);
  CHECK(paintingdoc_checkpoint(doc) == result_OK);
  paintingdoc_stroke(doc, POINT(0, 0), POINT(2, 0), 1, clear());
  CHECK(px(doc, 0, 0) == 0x00FF00FFu && px(doc, 1, 0) == 0xFFFF00FFu);

  paintingdoc_undo(doc);
  CHECK(px(doc, 0, 0) == 0xFFFF00FFu);
  paintingdoc_undo(doc);
  CHECK(px(doc, 0, 0) == WHITE);
  paintingdoc_destroy(doc);

  printf("test: a limited depth snaps the canvas and every later edit\n");

  CHECK(paintingdoc_create(SIZE2D(3, 1), &doc) == result_OK);
  paintingdoc_set_depth(doc, 1);
  CHECK(px(doc, 0, 0) == WHITE);
  CHECK(paintingdoc_checkpoint(doc) == result_OK);
  paintingdoc_stroke(doc, POINT(0, 0), POINT(0, 0), 1,
                     colour_rgb(0x30, 0x30, 0x30));
  CHECK(px(doc, 0, 0) == 0xFF000000u && px(doc, 1, 0) == WHITE);
  paintingdoc_destroy(doc);

  printf("test: a mask edit paints grey into the mask, whose levels drawing "
         "then blends through, each its own undo step\n");

  CHECK(paintingdoc_create(SIZE2D(8, 1), &doc) == result_OK);
  CHECK(paintingdoc_mask(doc) == NULL);
  CHECK(paintingdoc_select_rect(doc, (box_t) { 0, 0, 4, 1 },
                                paintingdoc_SELOP_REPLACE) == result_OK);
  CHECK(paintingdoc_mask_edit(doc, 1) == result_OK);
  CHECK(paintingdoc_mask_editing(doc));
  CHECK(mb(doc, 3) == 255 && mb(doc, 4) == 0);
  CHECK(paintingdoc_checkpoint(doc) == result_OK);
  paintingdoc_stroke(doc, POINT(4, 0), POINT(5, 0), 1,
                     colour_rgb(128, 128, 128));
  CHECK(mb(doc, 4) == 128 && mb(doc, 5) == 128 && mb(doc, 6) == 0);
  CHECK(px(doc, 4, 0) == WHITE); /* the layer is left be */
  CHECK(paintingdoc_mask_edit(doc, 0) == result_OK);
  CHECK(!paintingdoc_mask_editing(doc));
  CHECK(paintingdoc_selection_bounds(doc).x1 == 6);

  CHECK(paintingdoc_checkpoint(doc) == result_OK);
  paintingdoc_stroke(doc, POINT(0, 0), POINT(7, 0), 1, black());
  CHECK(px(doc, 0, 0) == BLACK);
  CHECK(px(doc, 4, 0) == 0xFF7F7F7Fu);
  CHECK(px(doc, 6, 0) == WHITE);

  paintingdoc_undo(doc);
  CHECK(px(doc, 0, 0) == WHITE && px(doc, 4, 0) == WHITE);
  paintingdoc_undo(doc);
  CHECK(mb(doc, 4) == 0 && mb(doc, 3) == 255);
  CHECK(paintingdoc_selection_bounds(doc).x1 == 4);
  paintingdoc_redo(doc);
  CHECK(mb(doc, 4) == 128);

  printf("test: soft selection ops set, add to, take from and invert the "
         "mask\n");

  CHECK(paintingdoc_select_invert(doc) == result_OK);
  CHECK(mb(doc, 0) == 0 && mb(doc, 4) == 127 && mb(doc, 7) == 255);
  CHECK(paintingdoc_select_rect(doc, (box_t) { 0, 0, 1, 1 },
                                paintingdoc_SELOP_ADD) == result_OK);
  CHECK(mb(doc, 0) == 255 && mb(doc, 4) == 127);
  CHECK(paintingdoc_select_rect(doc, (box_t) { 7, 0, 8, 1 },
                                paintingdoc_SELOP_SUBTRACT) == result_OK);
  CHECK(mb(doc, 7) == 0 && mb(doc, 6) == 255);
  CHECK(paintingdoc_select_rect(doc, (box_t) { 2, 0, 3, 1 },
                                paintingdoc_SELOP_REPLACE) == result_OK);
  CHECK(mb(doc, 0) == 0 && mb(doc, 2) == 255 && mb(doc, 4) == 0);

  printf("test: lifting makes the selection hard\n");

  CHECK(paintingdoc_lift(doc) == result_OK);
  CHECK(paintingdoc_mask(doc) == NULL);
  CHECK(paintingdoc_selection_bounds(doc).x0 == 2);
  paintingdoc_commit(doc);

  printf("test: feather blurs the selection's edge, and undoes to it\n");

  CHECK(paintingdoc_select_rect(doc, (box_t) { 0, 0, 4, 1 },
                                paintingdoc_SELOP_REPLACE) == result_OK);
  CHECK(paintingdoc_feather(doc, 2) == result_OK);
  CHECK(mb(doc, 0) > mb(doc, 3) && mb(doc, 3) > mb(doc, 4));
  CHECK(mb(doc, 4) > mb(doc, 7));
  paintingdoc_undo(doc);
  CHECK(mb(doc, 3) == 255 && mb(doc, 4) == 0);
  paintingdoc_select_none(doc);
  CHECK(paintingdoc_feather(doc, 2) == result_BAD_ARG);

  printf("test: a mask edit with no selection starts empty, and an empty "
         "mask ends as no selection\n");

  CHECK(paintingdoc_mask_edit(doc, 1) == result_OK);
  CHECK(mb(doc, 0) == 0 && mb(doc, 7) == 0);
  CHECK(paintingdoc_mask_edit(doc, 0) == result_OK);
  CHECK(!paintingdoc_has_selection(doc));
  CHECK(paintingdoc_mask(doc) == NULL);
  paintingdoc_destroy(doc);

  printf("paintingdoc: all tests passed\n");

  return result_TEST_PASSED;
}
