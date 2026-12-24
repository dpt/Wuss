/* component/test/scaleview-test.c -- wuss_scaleview tests */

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
#include "framebuf/pixelfmt.h"
#include "framebuf/screen.h"
#include "io/path.h"
#include "wuss/task.h"
#include "wuss/wuss.h"
#include "wuss/window.h"
#include "wuss/menu.h"
#include "wuss/component/scaleview.h"

#include "wuss/test/all-tests.h"

#if defined(WUSS_FURNITURE) && defined(WUSS_COMPONENTS)

#include "../../core/impl.h"
#include "../../icon.h"
#include "../../test/harness.h"

/* ----------------------------------------------------------------------- */

#define SV_TEST_W 320
#define SV_TEST_H 240

typedef struct sv_test_state
{
  int calls;
  int percent;
}
sv_test_state_t;

static result_t sv_test_choice(int percent, void *opaque)
{
  sv_test_state_t *state;

  state = opaque;

  state->calls++;
  state->percent = percent;

  return result_OK;
}

/* SELECT-click the button labelled text on the window under the pointer */
static result_t sv_test_click(wuss_t *wuss, const char *text)
{
  result_t       rc;
  wuss_window_t *win;
  wuss_icon_t   *icon;
  int            i;
  box_t          content;
  point_t        p;

  win = NULL;
  rc  = wuss_mouse_move(wuss, POINT(160, 120), &win);
  if (rc != result_OK || win == NULL)
    return result_BAD_ARG;

  icon = NULL;
  for (i = 0; i < win->nicons; i++)
    if (strcmp(wuss_icon_get_text(win->icons[i]), text) == 0)
      icon = win->icons[i];
  if (icon == NULL)
    return result_BAD_ARG;

  wuss_window_get_content_bounds(win, &content);
  p = POINT(content.x0 + (icon->spec.bbox.x0 + icon->spec.bbox.x1) / 2,
            content.y0 + (icon->spec.bbox.y0 + icon->spec.bbox.y1) / 2);

  rc = wuss_mouse_click(wuss, p, wuss_BUTTON_SELECT, wuss_MOUSE_DOWN, NULL);
  if (rc != result_OK)
    return rc;

  return wuss_mouse_click(wuss, p, wuss_BUTTON_SELECT, wuss_MOUSE_UP, NULL);
}

/* A task that owns a scaleview and destroys it on QUIT, as the last instance
 * of an app does */
static result_t sv_test_owner_handle(wuss_window_t      *window,
                                     const wuss_event_t *event,
                                     void               *task_data)
{
  wuss_scaleview_t **sv;

  NOT_USED(window);

  sv = task_data;

  if (event->kind == wuss_EVENT_QUIT)
  {
    wuss_scaleview_destroy(*sv);
    *sv = NULL;
  }

  return result_OK;
}

/* ----------------------------------------------------------------------- */

result_t scaleview_test(const char *resources)
{
  result_t          rc;
  bmfont_t         *font;
  void             *pixels;
  bitmap_t          bm;
  screen_t          scr;
  wuss_font_desc_t  fdesc;
  wuss_t           *wuss;
  wuss_scaleview_t *sv;
  sv_test_state_t   state;
  int               claimed;
  test_task_t       tc; /* outlives the menu block: wuss_destroy QUITs it */

  memset(&state, 0, sizeof(state));
  memset(&tc, 0, sizeof(tc));
  sv     = NULL;
  font   = NULL;
  pixels = NULL;
  wuss   = NULL;

  /* the layout measures text, so the wuss needs a real font */
  forget_test_tasks();
  rc = bmfont_create(NULL,
                     pathf("%s/resources/bmfonts/Tiny/Regular.png",
                           resources), &font);
  if (rc != result_OK)
    goto Failure;

  pixels = malloc((size_t) SV_TEST_W * 4 * SV_TEST_H);
  if (pixels == NULL)
  {
    rc = result_OOM;
    goto Failure;
  }
  rc = bitmap_init(NULL, &bm, SIZE2D(SV_TEST_W, SV_TEST_H), pixelfmt_bgrx8888,
                   SV_TEST_W * 4, NULL, pixels);
  if (rc != result_OK)
    goto Failure;
  screen_for_bitmap(&scr, &bm);

  fdesc.font       = font;
  fdesc.font_class = wuss_FONT_CLASS_NONE;
  fdesc.name       = NULL;
  rc = wuss_create(&scr, &fdesc, 1, NULL, 0, NULL, NULL, resources, &wuss);
  if (rc != result_OK)
    goto Failure;

  printf("test: wuss_scaleview_create rejects NULL arguments\n");
  if (wuss_scaleview_create(wuss, sv_test_choice, &state, NULL) !=
      result_NULL_ARG ||
      wuss_scaleview_create(wuss, NULL, &state, &sv) != result_NULL_ARG ||
      sv != NULL)
    goto Failure;
  wuss_scaleview_destroy(NULL); /* safe */

  rc = wuss_scaleview_create(wuss, sv_test_choice, &state, &sv);
  if (rc != result_OK)
    goto Failure;
  rc = wuss_mouse_move(wuss, POINT(160, 120), NULL);
  if (rc != result_OK)
    goto Failure;

  printf("test: RETURN reports the opening scale\n");
  rc = wuss_scaleview_open(sv, 150);
  if (rc != result_OK)
    goto Failure;
  rc = wuss_key(wuss, wuss_KEY_RETURN, wuss_KEY_MOD_NONE, &claimed);
  if (rc != result_OK || !claimed)
    goto Failure;
  if (state.calls != 1 || state.percent != 150)
    goto Failure;

  printf("test: a preset fills the field and Scale reports it\n");
  rc = wuss_scaleview_open(sv, 100);
  if (rc == result_OK)
    rc = sv_test_click(wuss, "200%");
  if (rc != result_OK || state.calls != 1)
    goto Failure; /* a preset does not dismiss */
  rc = sv_test_click(wuss, "Scale");
  if (rc != result_OK)
    goto Failure;
  if (state.calls != 2 || state.percent != 200)
    goto Failure;

  printf("test: Cancel reports nothing; the scale is clamped\n");
  rc = wuss_scaleview_open(sv, 50000);
  if (rc == result_OK)
    rc = sv_test_click(wuss, "9999");
  if (rc != result_OK)
    goto Failure; /* the field shows the clamped value */
  rc = sv_test_click(wuss, "Cancel");
  if (rc != result_OK || state.calls != 2)
    goto Failure;

  printf("test: as a PRE_OPEN menu leaf it opens itself and a choice closes "
         "the chain\n");
  {
    static wuss_menu_item_t leaf_items[1];
    static const wuss_menu_t leaf_menu =
    {
      "View", leaf_items, NELEMS(leaf_items)
    };

    wuss_task_t       *owner;
    struct wuss__menu *root;

    owner = mk_task(wuss, test_handle, &tc);
    if (owner == NULL)
      goto Failure;

    leaf_items[0].text    = "Scale view";
    leaf_items[0].flags   = wuss_MENU_ITEM_PRE_OPEN;
    leaf_items[0].submenu = NULL;
    leaf_items[0].window  = wuss_scaleview_window(sv);

    rc = wuss_scaleview_set_percent(sv, 0); /* clamps up to the minimum */
    if (rc == result_OK)
      rc = wuss_menu_open(owner, &leaf_menu, POINT(20, 20), NULL);
    if (rc != result_OK)
      goto Failure;

    root = wuss__menu_chain(wuss);
    if (root == NULL)
      goto Failure;
    menu_move_over_row(wuss, root, 0, 1);
    if (wuss_scaleview_window(sv)->flags & wuss_WINDOW_HIDDEN)
      goto Failure; /* the dialogue answered PRE_SHOW itself */

    /* the field took the caret, so RETURN reaches the dialogue */
    rc = wuss_key(wuss, wuss_KEY_RETURN, wuss_KEY_MOD_NONE, &claimed);
    if (rc != result_OK || !claimed)
      goto Failure;
    if (state.calls != 3 || state.percent != wuss_SCALEVIEW_MIN)
      goto Failure;
    if (wuss__menu_chain(wuss) != NULL)
      goto Failure; /* the whole chain closed, not just the leaf */
  }

  wuss_scaleview_destroy(sv);
  sv = NULL;

  printf("test: an app's QUIT may take the task before or after the owner\n");
  {
    wuss_task_desc_t desc;
    wuss_task_t     *app;
    wuss_task_t     *owner;

    desc.handle    = NULL;
    desc.task_data = NULL;
    desc.name      = "App";
    rc = wuss_task_create(wuss, &desc, &app);
    if (rc != result_OK)
      goto Failure;

    /* children go in creation order: the scaleview's task, then its owner */
    desc.handle    = sv_test_owner_handle;
    desc.task_data = &sv;
    desc.name      = "Owner";
    wuss_set_task_parent(wuss, app);
    rc = wuss_scaleview_create(wuss, sv_test_choice, &state, &sv);
    if (rc == result_OK)
      rc = wuss_task_create(wuss, &desc, &owner);
    wuss_set_task_parent(wuss, NULL);
    if (rc != result_OK)
      goto Failure;
    wuss_task_destroy(app);
    if (sv != NULL)
      goto Failure;

    /* the owner first, left for wuss_destroy to QUIT */
    rc = wuss_task_create(wuss, &desc, &owner);
    if (rc == result_OK)
      rc = wuss_scaleview_create(wuss, sv_test_choice, &state, &sv);
    if (rc != result_OK)
      goto Failure;
    wuss_destroy(wuss);
    wuss = NULL;
    if (sv != NULL)
      goto Failure;
  }

  goto Cleanup;

Failure:
  printf("scaleview_test: failed (rc=0x%X)\n", rc);
  rc = result_TEST_FAILED;

Cleanup:
  wuss_scaleview_destroy(sv);
  wuss_destroy(wuss);
  free(pixels);
  bmfont_destroy(font);

  return rc == result_TEST_FAILED ? result_TEST_FAILED : result_TEST_PASSED;
}

#else

result_t scaleview_test(const char *resources)
{
  NOT_USED(resources);

  return result_TEST_PASSED;
}

#endif
