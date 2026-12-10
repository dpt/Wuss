/* furniture/test/toolsprites-test.c -- wuss_toolsprites tests */

#include <stdio.h>
#include <string.h>

#ifdef FORTIFY
#include "fortify/fortify.h"
#endif

#include "base/result.h"
#include "base/utils.h"
#include "framebuf/bitmap.h"
#include "framebuf/pixelfmt.h"
#include "io/path.h"

#include "wuss/test/all-tests.h"

#ifdef WUSS_FURNITURE

#include "geom/box.h"
#include "wuss/task.h"
#include "wuss/toolsprites.h"
#include "wuss/window.h"

#include "../../core/impl.h"
#include "../../test/harness.h"

/* ----------------------------------------------------------------------- */

/* Non-zero if the content of "window" is at least its furniture's minimum. */
static int ts_test_fits(wuss_window_t *window)
{
  box_t    content;
  size2d_t need;

  wuss__content_box(window, &content);
  wuss__furniture_min_content(window, &need);

  return content.x1 - content.x0 >= need.w &&
         content.y1 - content.y0 >= need.h;
}

/* Non-zero if the content of "window" is w by h. */
static int ts_test_content(wuss_window_t *window, int w, int h)
{
  box_t content;

  wuss_window_get_content_bounds(window, &content);

  return content.x1 - content.x0 == w && content.y1 - content.y0 == h;
}

/* Non-zero if "sprite" is w by h. */
static int ts_test_size(const wuss_toolsprites_t *ts,
                        wuss_toolsprite_t         sprite,
                        int                       w,
                        int                       h)
{
  const bitmap_t *bm;

  bm = wuss_toolsprites_get(ts, sprite);

  return bm->size.w == w && bm->size.h == h;
}

/* The pixel at (x, y) of "sprite". */
static pixelfmt_rgba8888_t ts_test_pixel(const wuss_toolsprites_t *ts,
                                         wuss_toolsprite_t         sprite,
                                         int                       x,
                                         int                       y)
{
  const bitmap_t *bm;

  bm = wuss_toolsprites_get(ts, sprite);

  return ((const pixelfmt_rgba8888_t *)
          ((const char *) bm->base + (size_t) y * bm->rowbytes))[x];
}

/* ----------------------------------------------------------------------- */

result_t wuss_toolsprites_test(const char *resources)
{
  result_t            rc;
  wuss_toolsprites_t *ts;
  wuss_fixture_t      fixture;
  test_task_t         tc;
  wuss_task_t        *task;
  box_t               box;
  wuss_window_t      *full;
  wuss_window_t      *bare;
  wuss_window_t      *tiny;
  size2d_t            min;

  ts             = NULL;
  fixture.wuss   = NULL;
  fixture.pixels = NULL;

  printf("test: wuss_toolsprites_load rejects NULL arguments\n");
  if (wuss_toolsprites_load(NULL, NULL, &ts) != result_NULL_ARG ||
      ts != NULL)
    goto Failure;
  wuss_toolsprites_destroy(NULL); /* safe */

  printf("test: wuss_toolsprites_load cuts the sheet into its sprites\n");
  rc = wuss_toolsprites_load(NULL,
                             pathf("%s/resources/wuss/toolsprites.png",
                                   resources), &ts);
  if (rc != result_OK)
    goto Failure;
  if (!ts_test_size(ts, wuss_TOOLSPRITE_BACK, 20, 20) ||
      !ts_test_size(ts, wuss_TOOLSPRITE_BLANK, 20, 20) ||
      !ts_test_size(ts, wuss_TOOLSPRITE_TOGGLE_SMALL_PRESSED, 20, 20) ||
      !ts_test_size(ts, wuss_TOOLSPRITE_VBLANK_MIDDLE, 20, 218) ||
      !ts_test_size(ts, wuss_TOOLSPRITE_VBLANK_TOP, 20, 3) ||
      !ts_test_size(ts, wuss_TOOLSPRITE_TITLE_LEFT, 3, 20) ||
      !ts_test_size(ts, wuss_TOOLSPRITE_TITLE_MIDDLE, 128, 20) ||
      !ts_test_size(ts, wuss_TOOLSPRITE_HWELL_MIDDLE, 218, 20) ||
      !ts_test_size(ts, wuss_TOOLSPRITE_HACTIVE_MIDDLE, 64, 20) ||
      !ts_test_size(ts, wuss_TOOLSPRITE_VWELL_MIDDLE, 20, 218) ||
      !ts_test_size(ts, wuss_TOOLSPRITE_VSAUSAGE_BOTTOM, 20, 4) ||
      !ts_test_size(ts, wuss_TOOLSPRITE_VSAUSAGE_TOP, 20, 3))
    goto Failure;

  printf("test: wuss_toolsprites_load keeps holes in a sprite\n");
  if ((ts_test_pixel(ts, wuss_TOOLSPRITE_TITLE_MIDDLE, 1, 4) >> 24) != 0)
    goto Failure;

  printf("test: wuss_toolsprites_load turns the vertical bar upright\n");
  if (ts_test_pixel(ts, wuss_TOOLSPRITE_VSAUSAGE_TOP, 6, 0) != 0xFF000000u ||
      ts_test_pixel(ts, wuss_TOOLSPRITE_VSAUSAGE_TOP, 6, 2) != 0xFFDDDDDDu)
    goto Failure; /* outline on top, lit face below it */

  wuss_toolsprites_destroy(ts);
  ts = NULL;

  rc = wuss_fixture_open(&fixture, 300, 300);
  if (rc != result_OK)
    goto Failure;
  memset(&tc, 0, sizeof(tc));
  task = mk_task(fixture.wuss, test_handle, &tc);
  if (task == NULL)
    goto Failure;
  box.x0 = 20;
  box.y0 = 20;
  box.x1 = 120;
  box.y1 = 100;
  rc = wuss_window_create(task, &box, "Full", wuss_WINDOW_DEFAULT,
                          wuss_NO_BACKDROP, SIZE2D(400, 400), SIZE2D(0, 0),
                          &full);
  if (rc != result_OK)
    goto Failure;
  box.x0 = 150;
  box.x1 = 250;
  rc = wuss_window_create(task, &box, "Bare",
                          wuss_WINDOW_DEFAULT & ~wuss_WINDOW_RESIZE,
                          wuss_NO_BACKDROP, SIZE2D(400, 400), SIZE2D(0, 0),
                          &bare);
  if (rc != result_OK)
    goto Failure;
  if (wuss_redraw_dirty(fixture.wuss) != result_OK)
    goto Failure;

  printf("test: wuss_set_toolsprites keeps a missing sheet's furniture\n");
  if (wuss_set_toolsprites(fixture.wuss, "no-such-sheet.png") == result_OK ||
      !ts_test_content(full, 100, 80) || !ts_test_content(bare, 100, 80))
    goto Failure;

  printf("test: wuss_set_toolsprites keeps the content size and draws\n");
  rc = wuss_set_toolsprites(fixture.wuss,
                            pathf("%s/resources/wuss/toolsprites.png",
                                  resources));
  if (rc != result_OK || !ts_test_content(full, 100, 80) ||
      !ts_test_content(bare, 100, 80) ||
      wuss_redraw_dirty(fixture.wuss) != result_OK)
    goto Failure;

  printf("test: wuss_set_toolsprites grows a small window to fit\n");
  box.x0 = 150;
  box.y0 = 150;
  box.x1 = 160;
  box.y1 = 160;
  rc = wuss_window_create(task, &box, "Tiny", wuss_WINDOW_DEFAULT,
                          wuss_NO_BACKDROP, SIZE2D(400, 400), SIZE2D(0, 0),
                          &tiny);
  if (rc != result_OK)
    goto Failure;
  wuss__min_content(tiny, &min);
  if (wuss_window_resize(tiny, min) != result_OK || !ts_test_fits(tiny))
    goto Failure;
  if (wuss_set_toolsprites(fixture.wuss, NULL) != result_OK ||
      wuss_set_toolsprites(fixture.wuss,
                           pathf("%s/resources/wuss/toolsprites.png",
                                 resources)) != result_OK ||
      !ts_test_fits(tiny) || !ts_test_fits(full) || !ts_test_fits(bare))
    goto Failure;

  printf("test: wuss_window_resize keeps the furniture's minimum\n");
  if (wuss_window_resize(tiny, SIZE2D(1, 1)) != result_OK ||
      !ts_test_fits(tiny))
    goto Failure;

  printf("test: wuss_set_toolsprites(NULL) goes back to flat colours\n");
  if (wuss_set_toolsprites(fixture.wuss, NULL) != result_OK ||
      !ts_test_content(full, 100, 80) || !ts_test_content(bare, 100, 80) ||
      wuss_redraw_dirty(fixture.wuss) != result_OK)
    goto Failure;

  wuss_fixture_close(&fixture);

  return result_TEST_PASSED;


Failure:
  printf("wuss_toolsprites_test: failed\n");
  wuss_toolsprites_destroy(ts);
  wuss_fixture_close(&fixture);

  return result_TEST_FAILED;
}

#else

result_t wuss_toolsprites_test(const char *resources)
{
  NOT_USED(resources);

  return result_TEST_PASSED;
}

#endif
