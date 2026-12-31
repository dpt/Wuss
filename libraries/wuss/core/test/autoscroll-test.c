/* wuss/core/test/autoscroll-test.c -- wuss autoscroll tests */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef FORTIFY
#include "fortify/fortify.h"
#endif

#include "base/result.h"
#include "base/utils.h"
#include "geom/box.h"
#include "geom/inset.h"
#include "wuss/wuss.h"
#include "wuss/task.h"
#include "wuss/window.h"

#include "wuss/test/all-tests.h"

#ifdef WUSS_FURNITURE

#include "../../test/harness.h"

/* ----------------------------------------------------------------------- */

#define FAIL(what) \
  do { printf("  failed: %s\n", what); goto Failure; } while (0)

/* Move to "p" and run one frame at "ms". */
static void frame_at(wuss_t *wuss, point_t p, unsigned int ms)
{
  wuss_mouse_move(wuss, p, NULL);
  wuss_set_time(wuss, ms);
  (void) wuss_idle(wuss);
}

static point_t scroll_of(const wuss_window_t *window)
{
  point_t scroll;

  wuss_window_get_scroll(window, &scroll);
  return scroll;
}

/* ----------------------------------------------------------------------- */

result_t wuss_autoscroll_test(const char *resources)
{
  result_t       rc;
  wuss_fixture_t fixture;
  wuss_t        *wuss;
  test_task_t    tt;
  wuss_task_t   *task;
  box_t          winbox;
  wuss_window_t *window;
  box_t          content;
  inset_t        zones;
  point_t        mid;
  point_t        bottom;
  int            moves;
  point_t        scroll;
  int            i;
  size_t         nbytes;
  void          *shot;

  NOT_USED(resources);

  shot = NULL;

  rc = wuss_fixture_open(&fixture, 240, 240);
  if (rc != result_OK)
    goto Failure;
  wuss = fixture.wuss;

  memset(&tt, 0, sizeof(tt));
  task = mk_task(wuss, test_handle, &tt);
  if (task == NULL)
    goto Failure;

  winbox.x0 = 40; winbox.y0 = 40; winbox.x1 = 140; winbox.y1 = 120;
  rc = wuss_window_create(task, &winbox, "A", wuss_WINDOW_DEFAULT,
                          wuss_NO_BACKDROP, SIZE2D(400, 400), SIZE2D(0, 0),
                          &window);
  if (rc != result_OK)
    goto Failure;

  wuss_window_get_content_bounds(window, &content);
  zones  = (inset_t) INSET(10, 10, 10, 10);
  mid    = POINT((content.x0 + content.x1) / 2,
                 (content.y0 + content.y1) / 2);
  bottom = POINT(mid.x, content.y1 - 3);

  printf("test: autoscroll needs a press held\n");

  if (wuss_autoscroll_start(window, wuss_AUTOSCROLL_VERTICAL, &zones, 0) !=
      result_BAD_ARG)
    FAIL("started with nothing held");

  printf("test: a pause zone scrolls only once the pause is up\n");

  wuss_set_time(wuss, 0);
  wuss_mouse_click(wuss, mid, wuss_BUTTON_SELECT, wuss_MOUSE_DOWN, NULL);
  if (!wuss_is_capturing(wuss))
    FAIL("press did not capture");
  rc = wuss_autoscroll_start(window,
                             wuss_AUTOSCROLL_HORIZONTAL |
                             wuss_AUTOSCROLL_VERTICAL,
                             &zones, 100);
  if (rc != result_OK)
    FAIL("start");

  frame_at(wuss, mid, 0);
  if (scroll_of(window).y != 0)
    FAIL("scrolled between the zones");

  frame_at(wuss, bottom, 0);
  frame_at(wuss, bottom, 99);
  if (scroll_of(window).y != 0)
    FAIL("scrolled before the pause was up");

  /* the pointer is still: any MOVE now comes from the scroll */
  moves = tt.mouse_count;
  wuss_set_time(wuss, 100);
  (void) wuss_idle(wuss);
  if (scroll_of(window).y <= 0 || scroll_of(window).x != 0)
    FAIL("did not scroll down after the pause");
  if (tt.mouse_count != moves + 1 || tt.last_action != wuss_MOUSE_MOVE ||
      tt.last_y != bottom.y - content.y0 + scroll_of(window).y)
    FAIL("capture not told the content moved");

  printf("test: going back between the zones restarts the pause\n");

  frame_at(wuss, mid, 110);
  scroll = scroll_of(window);
  frame_at(wuss, bottom, 120);
  if (scroll_of(window).y != scroll.y)
    FAIL("pause not restarted");

  printf("test: past the edge scrolls at once, faster further out\n");

  wuss_window_set_scroll(window, POINT(100, scroll.y));
  frame_at(wuss, mid, 130);
  frame_at(wuss, POINT(content.x0 - 1, mid.y), 130);
  scroll = scroll_of(window);
  if (scroll.x >= 100)
    FAIL("did not scroll left at once");
  frame_at(wuss, POINT(content.x0 - 30, mid.y), 130);
  if (scroll.x - scroll_of(window).x <= 100 - scroll.x)
    FAIL("further out was no faster");

  printf("test: the release ends autoscrolling\n");

  wuss_mouse_click(wuss, POINT(content.x0 - 30, mid.y), wuss_BUTTON_SELECT,
                   wuss_MOUSE_UP, NULL);
  scroll = scroll_of(window);
  frame_at(wuss, POINT(content.x0 - 30, mid.y), 1000);
  if (scroll_of(window).x != scroll.x)
    FAIL("scrolled after the release");

  printf("test: a core drag scrolls only the axes asked for\n");

  rc = wuss_drag_start(window, SIZE2D(8, 8), POINT(0, 0));
  if (rc != result_OK)
    goto Failure;
  rc = wuss_autoscroll_start(window, wuss_AUTOSCROLL_VERTICAL, &zones, 0);
  if (rc != result_OK)
    FAIL("start in a drag");
  scroll = scroll_of(window);
  frame_at(wuss, POINT(content.x1 - 3, mid.y), 1000);
  if (scroll_of(window).x != scroll.x || scroll_of(window).y != scroll.y)
    FAIL("scrolled an axis not asked for");
  frame_at(wuss, bottom, 1000);
  if (scroll_of(window).y <= scroll.y)
    FAIL("no pause did not scroll at once");

  printf("test: wuss_autoscroll_stop stops it\n");

  wuss_autoscroll_stop(wuss);
  scroll = scroll_of(window);
  frame_at(wuss, bottom, 1000);
  if (scroll_of(window).y != scroll.y)
    FAIL("scrolled after stop");
  (void) wuss_key(wuss, wuss_KEY_ESCAPE, wuss_KEY_MOD_NONE, NULL);

  printf("test: wuss_get_pointer_window finds the window under the pointer\n");

  wuss_mouse_move(wuss, mid, NULL);
  if (wuss_get_pointer_window(wuss) != window)
    FAIL("window under the pointer not found");
  wuss_mouse_move(wuss, POINT(239, 239), NULL);
  if (wuss_get_pointer_window(wuss) != NULL)
    FAIL("found a window over the bare backdrop");

  wuss_window_destroy(window);

  printf("test: scrolling under a drag leaves none of its box behind\n");

  task = mk_task(wuss, paint_handle, &tt);
  if (task == NULL)
    goto Failure;
  rc = wuss_window_create(task, &winbox, "B", wuss_WINDOW_DEFAULT,
                          wuss_NO_BACKDROP, SIZE2D(400, 400), SIZE2D(0, 0),
                          &window);
  if (rc != result_OK)
    goto Failure;

  wuss_mouse_move(wuss, bottom, NULL);
  (void) wuss_redraw(wuss);
  rc = wuss_drag_start(window, SIZE2D(24, 24), POINT(12, 20));
  if (rc != result_OK)
    goto Failure;
  rc = wuss_autoscroll_start(window, wuss_AUTOSCROLL_VERTICAL, &zones, 0);
  if (rc != result_OK)
    FAIL("start over painted content");
  for (i = 0; i < 6; i++)
  {
    frame_at(wuss, bottom, 1000);
    (void) wuss_redraw_dirty(wuss);
  }
  if (scroll_of(window).y <= 0)
    FAIL("did not scroll under the drag");
  (void) wuss_key(wuss, wuss_KEY_ESCAPE, wuss_KEY_MOD_NONE, NULL);
  (void) wuss_redraw_dirty(wuss);

  /* what the dirty redraws left must match a redraw from scratch */
  nbytes = (size_t) fixture.bm.rowbytes * fixture.bm.size.h;
  shot   = malloc(nbytes);
  if (shot == NULL)
    goto Failure;
  memcpy(shot, fixture.pixels, nbytes);
  (void) wuss_redraw(wuss);
  if (memcmp(shot, fixture.pixels, nbytes) != 0)
    FAIL("parts of the drag box were left behind");

  free(shot);
  wuss_window_destroy(window);
  wuss_fixture_close(&fixture);

  return result_TEST_PASSED;


Failure:
  printf("wuss_autoscroll_test: failed (rc=0x%X)\n", rc);
  free(shot);
  wuss_fixture_close(&fixture);

  return result_TEST_FAILED;
}

#else

result_t wuss_autoscroll_test(const char *resources)
{
  NOT_USED(resources);
  return result_TEST_PASSED;
}

#endif
