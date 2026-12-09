/* component/test/error-test.c -- wuss_error tests */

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
#include "wuss/menu.h"
#include "wuss/task.h"
#include "wuss/wuss.h"
#include "wuss/window.h"
#include "wuss/component/error.h"

#include "wuss/test/all-tests.h"

#if defined(WUSS_FURNITURE) && defined(WUSS_COMPONENTS)

#include "../../core/impl.h"
#include "../../icon.h"
#include "../../menu.h"
#include "../../test/harness.h"

/* ----------------------------------------------------------------------- */

#define ERROR_TEST_NONE (-1)
#define ERROR_TEST_W    320
#define ERROR_TEST_H    240

typedef struct error_test_state
{
  wuss_t *wuss;
  int     calls;
  int     last;   /* wuss_error_choice_t, or ERROR_TEST_NONE */
  int     again;  /* report once more from the callback */
}
error_test_state_t;

static result_t error_test_choice(wuss_error_choice_t choice, void *opaque)
{
  error_test_state_t *state;

  state = opaque;

  state->calls++;
  state->last = (int) choice;

  if (state->again)
  {
    state->again = 0;
    return wuss_error_report(state->wuss, NULL, "Again",
                             "Reported from a callback",
                             wuss_ERROR_KIND_ERROR, wuss_ERROR_BUTTONS_OK,
                             NULL, NULL);
  }

  return result_OK;
}

/* the icon on the window with this label, or NULL */
static wuss_icon_t *error_test_icon(const wuss_window_t *win,
                                    const char          *text)
{
  int i;

  for (i = 0; i < win->nicons; i++)
    if (strcmp(wuss_icon_get_text(win->icons[i]), text) == 0)
      return win->icons[i];

  return NULL;
}

/* the error window: it is centred on the screen, so under its middle */
static wuss_window_t *error_test_window(wuss_t *wuss)
{
  wuss_window_t *hit;

  hit = NULL;
  (void) wuss_mouse_move(wuss, POINT(ERROR_TEST_W / 2, ERROR_TEST_H / 2),
                         &hit);

  return hit;
}

/* SELECT-click the button labelled text */
static result_t error_test_click(wuss_t        *wuss,
                                 wuss_window_t *win,
                                 const char    *text)
{
  result_t     rc;
  wuss_icon_t *icon;
  box_t        content;
  point_t      p;

  icon = error_test_icon(win, text);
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

/* the owner of the test's menu: takes nothing */
static result_t error_test_owner(wuss_window_t      *window,
                                 const wuss_event_t *event,
                                 void               *task_data)
{
  NOT_USED(window);
  NOT_USED(event);
  NOT_USED(task_data);

  return result_OK;
}

/* an allocator with no memory, and the calls made to it */
static int error_test_nomem_calls;

static void *error_test_nomem_malloc(size_t size)
{
  NOT_USED(size);

  error_test_nomem_calls++;

  return NULL;
}

static void *error_test_nomem_realloc(void *ptr, size_t size)
{
  NOT_USED(ptr);
  NOT_USED(size);

  error_test_nomem_calls++;

  return NULL;
}

/* ----------------------------------------------------------------------- */

result_t error_test(const char *resources)
{
  result_t           rc;
  bmfont_t          *font;
  void              *pixels;
  bitmap_t           bm;
  screen_t           scr;
  wuss_font_desc_t   fdesc;
  wuss_t            *wuss;
  wuss_window_t     *win;
  error_test_state_t state;
  box_t              content;
  int                claimed, width;
  alloc_t            saved;
  int                calls;
  wuss_task_t       *owner;
  wuss_window_t     *menuwin;

  static const wuss_menu_item_t menu_items[] =
  {
    { "A long enough menu row to lie under the report", wuss_MENU_ITEM_NONE,
      NULL }
  };
  static const wuss_menu_t menu = { "Menu", menu_items, NELEMS(menu_items) };

  state.wuss  = NULL;
  state.calls = 0;
  state.last  = ERROR_TEST_NONE;
  state.again = 0;
  font        = NULL;
  pixels      = NULL;
  wuss        = NULL;

  /* the layout measures text, so the wuss needs a real font */
  forget_test_tasks();
  rc = bmfont_create(NULL,
                     pathf("%s/resources/bmfonts/Tiny/Regular.png",
                           resources), &font);
  if (rc != result_OK)
    goto Failure;

  pixels = malloc((size_t) ERROR_TEST_W * 4 * ERROR_TEST_H);
  if (pixels == NULL)
  {
    rc = result_OOM;
    goto Failure;
  }
  rc = bitmap_init(NULL, &bm, SIZE2D(ERROR_TEST_W, ERROR_TEST_H),
                   pixelfmt_bgrx8888, ERROR_TEST_W * 4, NULL, pixels);
  if (rc != result_OK)
    goto Failure;
  screen_for_bitmap(&scr, &bm);

  fdesc.font       = font;
  fdesc.font_class = wuss_FONT_CLASS_NONE;
  fdesc.name       = NULL;
  rc = wuss_create(&scr, &fdesc, 1, NULL, 0, NULL, NULL, resources, &wuss);
  if (rc != result_OK)
    goto Failure;
  state.wuss = wuss;

  printf("test: wuss_error_report rejects NULL arguments\n");
  if (wuss_error_report(NULL, NULL, "T", "m", wuss_ERROR_KIND_ERROR,
                        wuss_ERROR_BUTTONS_OK, NULL,
                        NULL) != result_NULL_ARG ||
      wuss_error_report(wuss, NULL, "T", NULL, wuss_ERROR_KIND_ERROR,
                        wuss_ERROR_BUTTONS_OK, NULL,
                        NULL) != result_NULL_ARG ||
      wuss_error_report(wuss, NULL, "T", "m", wuss_ERROR_KIND__LIMIT,
                        wuss_ERROR_BUTTONS_OK, NULL,
                        NULL) != result_BAD_ARG ||
      wuss_error_pending(wuss) != 0 ||
      wuss_error_pending(NULL) != 0)
    goto Failure;

  printf("test: wuss_error OK-only report shows and reports OK\n");
  rc = wuss_error_report(wuss, NULL, "Disc", "Disc is write protected",
                         wuss_ERROR_KIND_ERROR, wuss_ERROR_BUTTONS_OK,
                         error_test_choice, &state);
  if (rc != result_OK)
    goto Failure;
  win = error_test_window(wuss);
  /* the message may wrap, to keep the window near 8:3: an icon per line */
  if (win == NULL || win->nicons < 3 || wuss_error_pending(wuss) != 1 ||
      error_test_icon(win, "Dismiss") == NULL ||
      strcmp(wuss_window_get_title(win), "Disc") != 0)
    goto Failure;
  rc = error_test_click(wuss, win, "Dismiss");
  if (rc != result_OK)
    goto Failure;
  if (state.calls != 1 || state.last != wuss_ERROR_OK ||
      wuss_error_pending(wuss) != 0 || (win->flags & wuss_WINDOW_HIDDEN) == 0)
    goto Failure;

  printf("test: wuss_error OK and Cancel report either\n");
  rc = wuss_error_report(wuss, NULL, NULL, "Continue?",
                         wuss_ERROR_KIND_ERROR, wuss_ERROR_BUTTONS_OK_CANCEL,
                         error_test_choice, &state);
  if (rc != result_OK)
    goto Failure;
  win = error_test_window(wuss);
  if (win == NULL || win->nicons != 4 ||
      strcmp(wuss_window_get_title(win), "Error") != 0)
    goto Failure;
  rc = error_test_click(wuss, win, "Cancel");
  if (rc != result_OK)
    goto Failure;
  if (state.calls != 2 || state.last != wuss_ERROR_CANCEL)
    goto Failure;

  printf("test: wuss_error_confirm labels OK with its verb\n");
  if (wuss_error_confirm(wuss, NULL, NULL, "Reset?", NULL, NULL, NULL) !=
      result_NULL_ARG)
    goto Failure;
  rc = wuss_error_confirm(wuss, NULL, NULL, "Reset?", "Reset",
                          error_test_choice, &state);
  if (rc != result_OK)
    goto Failure;
  win = error_test_window(wuss);
  if (win == NULL || win->nicons != 4 ||
      error_test_icon(win, "Dismiss") != NULL ||
      error_test_icon(win, "Cancel") == NULL ||
      strcmp(wuss_window_get_title(win), "Question") != 0 ||
      win->icons[0]->spec.u.bitmap.image !=
      wuss_iconpool_bitmap(wuss, wuss_iconpool_lookup(wuss, "question")))
    goto Failure;
  rc = error_test_click(wuss, win, "Reset");
  if (rc != result_OK)
    goto Failure;
  if (state.calls != 3 || state.last != wuss_ERROR_OK)
    goto Failure;

  printf("test: wuss_error shows in front of an open menu, which a click on "
         "it leaves open\n");
  owner = mk_task(wuss, error_test_owner, NULL);
  if (owner == NULL)
  {
    rc = result_OOM;
    goto Failure;
  }
  rc = wuss_menu_open(owner, &menu,
                      POINT(8, ERROR_TEST_H / 2 - 8), NULL);
  if (rc != result_OK)
    goto Failure;
  menuwin = error_test_window(wuss); /* the menu lies under the centre */
  if (menuwin == NULL || !wuss__menu_contains(wuss, menuwin))
    goto Failure;
  rc = wuss_error_report(wuss, NULL, NULL, "In front", wuss_ERROR_KIND_ERROR,
                         wuss_ERROR_BUTTONS_OK, NULL, NULL);
  if (rc != result_OK)
    goto Failure;
  win = error_test_window(wuss);
  if (win == NULL || win == menuwin)
    goto Failure;
  rc = error_test_click(wuss, win, "Dismiss");
  if (rc != result_OK)
    goto Failure;
  /* one click answers the report */
  if (wuss_error_pending(wuss) != 0 ||
      (win->flags & wuss_WINDOW_HIDDEN) == 0 ||
      wuss__menu_chain(wuss) == NULL)
    goto Failure;
  wuss_menu_close(wuss__menu_chain(wuss));

  printf("test: wuss_error RETURN and ESCAPE\n");
  rc = wuss_error_report(wuss, NULL, NULL, "Continue?",
                         wuss_ERROR_KIND_ERROR, wuss_ERROR_BUTTONS_OK_CANCEL,
                         error_test_choice, &state);
  if (rc != result_OK)
    goto Failure;
  win = error_test_window(wuss);
  if (win == NULL)
    goto Failure;
  rc = wuss_set_focus(wuss, win);
  if (rc != result_OK)
    goto Failure;
  rc = wuss_key(wuss, wuss_KEY_ESCAPE, wuss_KEY_MOD_NONE, &claimed);
  if (rc != result_OK || !claimed)
    goto Failure;
  if (state.calls != 4 || state.last != wuss_ERROR_CANCEL)
    goto Failure;

  rc = wuss_error_report(wuss, NULL, NULL, "No way out",
                         wuss_ERROR_KIND_ERROR, wuss_ERROR_BUTTONS_OK,
                         error_test_choice, &state);
  if (rc != result_OK)
    goto Failure;
  win = error_test_window(wuss);
  if (win == NULL)
    goto Failure;
  rc = wuss_set_focus(wuss, win);
  if (rc != result_OK)
    goto Failure;
  rc = wuss_key(wuss, wuss_KEY_ESCAPE, wuss_KEY_MOD_NONE, &claimed);
  if (rc != result_OK || !claimed)
    goto Failure;
  if (state.calls != 5 || state.last != wuss_ERROR_OK) /* only OK to give */
    goto Failure;

  printf("test: wuss_error queues a report made while one is showing\n");
  rc = wuss_error_report(wuss, NULL, "First", "The first",
                         wuss_ERROR_KIND_ERROR, wuss_ERROR_BUTTONS_OK,
                         error_test_choice, &state);
  if (rc != result_OK)
    goto Failure;
  rc = wuss_error_report(wuss, NULL, "Second", "The second",
                         wuss_ERROR_KIND_ERROR, wuss_ERROR_BUTTONS_OK_CANCEL,
                         error_test_choice, &state);
  if (rc != result_OK)
    goto Failure;
  win = error_test_window(wuss);
  if (win == NULL || wuss_error_pending(wuss) != 2 ||
      strcmp(wuss_window_get_title(win), "First") != 0 ||
      win->nicons != 3)
    goto Failure;
  rc = error_test_click(wuss, win, "Dismiss");
  if (rc != result_OK)
    goto Failure;
  if (state.calls != 6 || wuss_error_pending(wuss) != 1 ||
      (win->flags & wuss_WINDOW_HIDDEN) != 0 ||
      strcmp(wuss_window_get_title(win), "Second") != 0 ||
      win->nicons != 4)
    goto Failure;
  rc = error_test_click(wuss, win, "Cancel");
  if (rc != result_OK)
    goto Failure;
  if (state.calls != 7 || state.last != wuss_ERROR_CANCEL ||
      wuss_error_pending(wuss) != 0 || (win->flags & wuss_WINDOW_HIDDEN) == 0)
    goto Failure;

  printf("test: wuss_error callback may report again\n");
  state.again = 1;
  rc = wuss_error_report(wuss, NULL, "One", "One", wuss_ERROR_KIND_ERROR,
                         wuss_ERROR_BUTTONS_OK, error_test_choice, &state);
  if (rc != result_OK)
    goto Failure;
  win = error_test_window(wuss);
  if (win == NULL)
    goto Failure;
  rc = error_test_click(wuss, win, "Dismiss");
  if (rc != result_OK)
    goto Failure;
  if (state.calls != 8 || wuss_error_pending(wuss) != 1 ||
      (win->flags & wuss_WINDOW_HIDDEN) != 0 ||
      strcmp(wuss_window_get_title(win), "Again") != 0)
    goto Failure;

  win = error_test_window(wuss);
  if (win == NULL)
    goto Failure;
  /* the report left by the callback */
  rc = error_test_click(wuss, win, "Dismiss");
  if (rc != result_OK)
    goto Failure;

  printf("test: wuss_error refuses a close and cancels instead\n");
  rc = wuss_error_report(wuss, NULL, NULL, "Continue?",
                         wuss_ERROR_KIND_ERROR, wuss_ERROR_BUTTONS_OK_CANCEL,
                         error_test_choice, &state);
  if (rc != result_OK)
    goto Failure;
  win = error_test_window(wuss);
  if (win == NULL)
    goto Failure;
  if (wuss_task_close_windows(wuss_window_get_task(win)) == result_OK)
    goto Failure; /* vetoed */
  if (state.calls != 9 || state.last != wuss_ERROR_CANCEL ||
      wuss_error_pending(wuss) != 0 || (win->flags & wuss_WINDOW_HIDDEN) == 0)
    goto Failure; /* the reports below reuse the live window */

  printf("test: wuss_error info kind has its own image and title\n");
  rc = wuss_error_report(wuss, NULL, NULL, "Saved", wuss_ERROR_KIND_INFO,
                         wuss_ERROR_BUTTONS_OK, NULL, NULL);
  if (rc != result_OK)
    goto Failure;
  win = error_test_window(wuss);
  if (win == NULL ||
      strcmp(wuss_window_get_title(win), "Information") != 0 ||
      win->icons[0]->spec.u.bitmap.image == NULL ||
      win->icons[0]->spec.u.bitmap.image !=
      wuss_iconpool_bitmap(wuss, wuss_iconpool_lookup(wuss, "info")))
    goto Failure;
  rc = error_test_click(wuss, win, "Dismiss");
  if (rc != result_OK)
    goto Failure;

  printf("test: wuss_error app icon adds an icon\n");
  rc = wuss_error_report(wuss, NULL, NULL, "Plain", wuss_ERROR_KIND_ERROR,
                         wuss_ERROR_BUTTONS_OK, NULL, NULL);
  if (rc != result_OK)
    goto Failure;
  win = error_test_window(wuss);
  if (win == NULL)
    goto Failure;
  wuss_window_get_content_bounds(win, &content);
  width = content.x1 - content.x0;
  rc = error_test_click(wuss, win, "Dismiss");
  if (rc != result_OK)
    goto Failure;
  rc = wuss_error_report(wuss, "error", NULL, "Plain", wuss_ERROR_KIND_ERROR,
                         wuss_ERROR_BUTTONS_OK, NULL, NULL);
  if (rc != result_OK)
    goto Failure;
  win = error_test_window(wuss);
  if (win == NULL || win->nicons != 4)
    goto Failure;
  /* not narrower; a short message is padded out to 8:3 either way */
  wuss_window_get_content_bounds(win, &content);
  if (content.x1 - content.x0 < width)
    goto Failure;
  rc = error_test_click(wuss, win, "Dismiss");
  if (rc != result_OK)
    goto Failure;
  rc = wuss_error_report(wuss, "no_such_entry", NULL, "Plain",
                         wuss_ERROR_KIND_ERROR, wuss_ERROR_BUTTONS_OK, NULL,
                         NULL);
  if (rc != result_OK)
    goto Failure;
  win = error_test_window(wuss);
  if (win == NULL || win->nicons != 3)
    goto Failure;
  wuss_window_get_content_bounds(win, &content);
  if (content.x1 - content.x0 != width)
    goto Failure;
  rc = error_test_click(wuss, win, "Dismiss");
  if (rc != result_OK)
    goto Failure;
  if (wuss_error_pending(wuss) != 0)
    goto Failure;

  printf("test: wuss_error_reserve shows without allocating\n");
  rc = wuss_error_reserve(wuss);
  if (rc != result_OK)
    goto Failure;
  saved = wuss->alloc;
  wuss->alloc.malloc     = error_test_nomem_malloc;
  wuss->alloc.realloc    = error_test_nomem_realloc;
  error_test_nomem_calls = 0;
  if (wuss_error_report(wuss, NULL, NULL, "No memory for this",
                        wuss_ERROR_KIND_ERROR, wuss_ERROR_BUTTONS_OK, NULL,
                        NULL) != result_OOM)
  {
    wuss->alloc = saved;
    goto Failure;
  }
  wuss_oom(wuss); /* again, while up */
  calls       = error_test_nomem_calls;
  wuss->alloc = saved;
  win         = error_test_window(wuss);
  /* the failed report's strdups are the only calls */
  if (calls == 0 || calls > 3 || win == NULL ||
      strcmp(wuss_window_get_title(win), "Out of memory") != 0)
    goto Failure;
  rc = error_test_click(wuss, win, "Dismiss");
  if (rc != result_OK)
    goto Failure;
  if ((win->flags & wuss_WINDOW_HIDDEN) == 0 ||
      wuss_error_reserve(wuss) != result_OK)
    goto Failure;

  printf("test: a report that cannot be made shows in the reserve\n");
  wuss->alloc.malloc  = error_test_nomem_malloc;
  wuss->alloc.realloc = error_test_nomem_realloc;
  rc = wuss_error_report(wuss, NULL, "Lost", "Not made",
                         wuss_ERROR_KIND_ERROR, wuss_ERROR_BUTTONS_OK,
                         error_test_choice, &state);
  wuss->alloc = saved;
  win         = error_test_window(wuss);
  if (rc != result_OOM || win == NULL ||
      strcmp(wuss_window_get_title(win), "Lost") != 0 ||
      error_test_icon(win, "Not made") == NULL)
    goto Failure;
  rc = error_test_click(wuss, win, "Dismiss");
  if (rc != result_OK)
    goto Failure;
  if ((win->flags & wuss_WINDOW_HIDDEN) == 0)
    goto Failure;

  printf("test: wuss_destroy with a report waiting answers nothing\n");
  rc = wuss_error_report(wuss, NULL, NULL, "Waiting", wuss_ERROR_KIND_ERROR,
                         wuss_ERROR_BUTTONS_OK, error_test_choice, &state);
  if (rc != result_OK)
    goto Failure;
  wuss_destroy(wuss);
  wuss = NULL;
  if (state.calls != 9)
    goto Failure;

  goto Cleanup;

Failure:
  printf("error_test: failed (rc=0x%X)\n", rc);
  rc = result_TEST_FAILED;

Cleanup:
  wuss_destroy(wuss);
  free(pixels);
  bmfont_destroy(font);

  return rc == result_TEST_FAILED ? result_TEST_FAILED : result_TEST_PASSED;
}

#else

result_t error_test(const char *resources)
{
  NOT_USED(resources);

  return result_TEST_PASSED;
}

#endif
