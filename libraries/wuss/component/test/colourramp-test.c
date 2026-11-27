/* component/test/colourramp-test.c -- wuss_colourramp tests */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef FORTIFY
#include "fortify/fortify.h"
#endif

#include "base/result.h"
#include "base/utils.h"
#include "geom/box.h"
#include "framebuf/bitmap.h"
#include "framebuf/bmfont.h"
#include "framebuf/colour.h"
#include "framebuf/pixelfmt.h"
#include "framebuf/screen.h"
#include "io/path.h"
#include "wuss/icon.h"
#include "wuss/task.h"
#include "wuss/wuss.h"
#include "wuss/window.h"
#include "wuss/component/colourramp.h"

#include "wuss/test/all-tests.h"

#if defined(WUSS_FURNITURE) && defined(WUSS_COMPONENTS)

#include "../../core/impl.h"
#include "../../icon.h"
#include "../../test/harness.h"

/* ----------------------------------------------------------------------- */

#define CR_TEST_W 400
#define CR_TEST_H 300

/* where colourramp.c lays out the strip and the marker track */
#define CR_TEST_STRIP_X (wuss_STD_INSET + 4)
#define CR_TEST_STRIP_Y (wuss_STD_INSET + 1 + 12)
#define CR_TEST_TRACK_Y (wuss_STD_INSET + 1 + 24 + 2 + 5)

typedef struct cr_test_state
{
  int           calls;
  colour_stop_t last[WUSS_COLOURRAMP_MAX_STOPS];
  int           nlast;
}
cr_test_state_t;

static result_t cr_test_changed(const colour_stop_t *stops,
                                int                  nstops,
                                colourspace_blend_t  blend,
                                void                *opaque)
{
  cr_test_state_t *state;

  NOT_USED(blend);

  state = opaque;

  state->calls++;
  memcpy(state->last, stops, (size_t) nstops * sizeof(*stops));
  state->nlast = nstops;

  return result_OK;
}

/* the screen point at ramp position pos, y in content space */
static point_t cr_test_at(wuss_window_t *win, int pos, int y)
{
  box_t content;

  wuss_window_get_content_bounds(win, &content);

  return POINT(content.x0 + CR_TEST_STRIP_X + pos, content.y0 + y);
}

static result_t cr_test_press(wuss_t       *wuss,
                              point_t       p,
                              wuss_button_t button,
                              point_t       to)
{
  result_t rc;

  rc = wuss_mouse_click(wuss, p, button, wuss_MOUSE_DOWN, NULL);
  if (rc != result_OK)
    return rc;
  rc = wuss_mouse_move(wuss, to, NULL);
  if (rc != result_OK)
    return rc;

  return wuss_mouse_click(wuss, to, button, wuss_MOUSE_UP, NULL);
}

static result_t cr_test_click_icon(wuss_t        *wuss,
                                   wuss_window_t *win,
                                   wuss_icon_t   *icon,
                                   wuss_button_t  button)
{
  box_t   content;
  point_t p;

  wuss_window_get_content_bounds(win, &content);
  p = POINT(content.x0 + (icon->spec.bbox.x0 + icon->spec.bbox.x1) / 2,
            content.y0 + (icon->spec.bbox.y0 + icon->spec.bbox.y1) / 2);

  return cr_test_press(wuss, p, button, p);
}

/* the icon on the window with this text, or NULL */
static wuss_icon_t *cr_test_icon(const wuss_window_t *win, const char *text)
{
  int i;

  for (i = 0; i < win->nicons; i++)
    if (strcmp(wuss_icon_get_text(win->icons[i]), text) == 0)
      return win->icons[i];

  return NULL;
}

/* ----------------------------------------------------------------------- */

result_t colourramp_test(const char *resources)
{
  static const colour_stop_t bw[2] =
  {
    { 0,   { 0xFF000000u } },
    { 255, { 0xFFFFFFFFu } }
  };

  result_t             rc;
  bmfont_t            *font;
  void                *pixels;
  bitmap_t             bm;
  screen_t             scr;
  wuss_font_desc_t     fdesc;
  wuss_t              *wuss;
  wuss_colourramp_t   *ramp;
  cr_test_state_t      state;
  wuss_window_t       *win;
  point_t              p;
  const colour_stop_t *stops;

  state.calls = 0;
  state.nlast = 0;
  ramp        = NULL;
  font        = NULL;
  pixels      = NULL;
  wuss        = NULL;

  forget_test_tasks();
  rc = bmfont_create(NULL,
                     pathf("%s/resources/bmfonts/Tiny/Regular.png",
                           resources), &font);
  if (rc != result_OK)
    goto Failure;

  pixels = malloc((size_t) CR_TEST_W * 4 * CR_TEST_H);
  if (pixels == NULL)
  {
    rc = result_OOM;
    goto Failure;
  }
  rc = bitmap_init(NULL, &bm, SIZE2D(CR_TEST_W, CR_TEST_H), pixelfmt_bgrx8888,
                   CR_TEST_W * 4, NULL, pixels);
  if (rc != result_OK)
    goto Failure;
  screen_for_bitmap(&scr, &bm);

  fdesc.font       = font;
  fdesc.font_class = wuss_FONT_CLASS_NONE;
  fdesc.name       = NULL;
  rc = wuss_create(&scr, &fdesc, 1, NULL, 0, NULL, NULL, resources, &wuss);
  if (rc != result_OK)
    goto Failure;

  printf("test: wuss_colourramp_create rejects NULL arguments\n");
  if (wuss_colourramp_create(wuss, NULL, cr_test_changed, &state,
                             NULL) != result_NULL_ARG ||
      wuss_colourramp_create(wuss, NULL, NULL, &state,
                             &ramp) != result_NULL_ARG ||
      ramp != NULL)
    goto Failure;
  wuss_colourramp_destroy(NULL); /* safe */

  printf("test: wuss_colourramp opens on the stops given\n");
  rc = wuss_colourramp_create(wuss, NULL, cr_test_changed, &state, &ramp);
  if (rc != result_OK)
    goto Failure;
  if (wuss_colourramp_open(ramp, bw, 1, colourspace_BLEND_RGB) !=
      result_BAD_ARG ||
      wuss_colourramp_open(ramp, bw, 2, colourspace_BLEND__COUNT) !=
      result_BAD_ARG)
    goto Failure;
  rc = wuss_mouse_move(wuss, POINT(CR_TEST_W / 2, CR_TEST_H / 2), NULL);
  if (rc != result_OK)
    goto Failure;
  rc = wuss_colourramp_open(ramp, bw, 2, colourspace_BLEND_RGB);
  if (rc != result_OK)
    goto Failure;
  win = NULL;
  (void) wuss_mouse_move(wuss, POINT(CR_TEST_W / 2, CR_TEST_H / 2), &win);
  if (win == NULL || (win->flags & wuss_WINDOW_HIDDEN) != 0)
    goto Failure;
  if (state.calls != 0 || wuss_colourramp_get_stops(ramp, &stops) != 2)
    goto Failure; /* opening reports nothing */

  printf("test: wuss_colourramp adds a stop in the ramp's colour\n");
  p = cr_test_at(win, 128, CR_TEST_STRIP_Y);
  rc = cr_test_press(wuss, p, wuss_BUTTON_SELECT, p);
  if (rc != result_OK)
    goto Failure;
  if (state.calls != 1 || state.nlast != 3 || state.last[1].pos != 128 ||
      state.last[1].colour.primary != colour_rgb(128, 128, 128).primary)
    goto Failure;

  printf("test: wuss_colourramp drags a stop past another\n");
  rc = cr_test_press(wuss, cr_test_at(win, 0, CR_TEST_TRACK_Y),
                     wuss_BUTTON_SELECT, cr_test_at(win, 200, CR_TEST_TRACK_Y));
  if (rc != result_OK)
    goto Failure;
  if (state.nlast != 3 || state.last[0].pos != 128 ||
      state.last[1].pos != 200 ||
      state.last[1].colour.primary != 0xFF000000u)
    goto Failure; /* black now sits between grey and white */

  printf("test: wuss_colourramp ADJUST deletes down to two stops\n");
  p = cr_test_at(win, 128, CR_TEST_TRACK_Y);
  rc = cr_test_press(wuss, p, wuss_BUTTON_ADJUST, p);
  if (rc != result_OK)
    goto Failure;
  if (state.nlast != 2 || state.last[0].pos != 200)
    goto Failure;
  rc = cr_test_press(wuss, p, wuss_BUTTON_ADJUST, p);
  if (rc != result_OK)
    goto Failure;
  if (state.nlast != 2)
    goto Failure; /* a miss deletes nothing */
  p = cr_test_at(win, 255, CR_TEST_TRACK_Y);
  rc = cr_test_press(wuss, p, wuss_BUTTON_ADJUST, p);
  if (rc != result_OK)
    goto Failure;
  if (wuss_colourramp_get_stops(ramp, &stops) != 2)
    goto Failure;

  printf("test: wuss_colourramp Cancel restores and closes\n");
  rc = cr_test_click_icon(wuss, win, cr_test_icon(win, "Cancel"),
                          wuss_BUTTON_SELECT);
  if (rc != result_OK)
    goto Failure;
  if (state.nlast != 2 || state.last[0].pos != 0 ||
      state.last[1].colour.primary != 0xFFFFFFFFu ||
      (win->flags & wuss_WINDOW_HIDDEN) == 0)
    goto Failure;

  wuss_colourramp_destroy(ramp);
  ramp = NULL;
  goto Cleanup;

Failure:
  printf("colourramp_test: failed (rc=0x%X)\n", rc);
  rc = result_TEST_FAILED;

Cleanup:
  wuss_colourramp_destroy(ramp);
  wuss_destroy(wuss);
  free(pixels);
  bmfont_destroy(font);

  return rc == result_TEST_FAILED ? result_TEST_FAILED : result_TEST_PASSED;
}

#else

result_t colourramp_test(const char *resources)
{
  NOT_USED(resources);

  return result_TEST_PASSED;
}

#endif
