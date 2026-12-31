/* component/test/info-test.c -- wuss_info and wuss_proginfo tests */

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
#include "wuss/component/info.h"
#include "wuss/component/proginfo.h"

#include "wuss/test/all-tests.h"

#if defined(WUSS_FURNITURE) && defined(WUSS_COMPONENTS)

#include "../../core/impl.h"
#include "../../font/font.h"
#include "../../icon.h"
#include "../../test/harness.h"

/* ----------------------------------------------------------------------- */

#define INFO_TEST_W       320
#define INFO_TEST_H       240
#define INFO_TEST_TOOMANY 17   /* one more row than a dialogue can hold */
#define INFO_TEST_ALLOCS  1000 /* more allocations than any call here makes */

static const wuss_info_row_t info_test_short[] =
{
  { "A", "1" },
  { "B", "2" }
};

static const wuss_info_row_t info_test_long[] =
{
  { "Name",          "Something"                    },
  { "Longest label", "The longest value of the lot" },
  { "Size",          "12"                           }
};

/* a home task's handler: forwards the PRE_SHOW as proginfo.h asks */
static result_t info_test_handle(wuss_window_t      *window,
                                 const wuss_event_t *event,
                                 void               *task_data)
{
  NOT_USED(task_data);

  if (event->kind == wuss_EVENT_PRE_SHOW)
    return wuss_proginfo_handle_pre_show(wuss_window_get_task(window));

  return result_OK;
}

static size2d_t info_test_size(const wuss_window_t *win)
{
  box_t content;

  wuss_window_get_content_bounds(win, &content);

  return SIZE2D(content.x1 - content.x0, content.y1 - content.y0);
}

/* Does win hold exactly these rows, as label and value pairs in order, then
 * nimages images, all inside the content and none cut short? */
static int info_test_holds(const wuss_window_t   *win,
                           bmfont_t              *font,
                           const wuss_info_row_t *rows,
                           int                    nrows,
                           int                    nimages)
{
  size2d_t           size;
  int                i;
  const wuss_icon_t *icon;
  const char        *text;

  if (win->nicons != nrows * 2 + nimages)
    return 0;

  size = info_test_size(win);
  for (i = 0; i < win->nicons; i++)
  {
    icon = win->icons[i];
    if (icon->spec.bbox.x0 < 0 || icon->spec.bbox.x1 > size.w ||
        icon->spec.bbox.y0 < 0 || icon->spec.bbox.y1 > size.h)
      return 0;

    if (i >= nrows * 2)
    {
      if (icon->spec.type != wuss_ICON_TYPE_BITMAP)
        return 0;
      continue;
    }

    text = (i % 2 == 0) ? rows[i / 2].label : rows[i / 2].value;
    if (strcmp(wuss_icon_get_text(icon), text) != 0 ||
        icon->spec.bbox.x1 - icon->spec.bbox.x0 <
        (int) wuss__text_width(font, text))
      return 0;
  }

  return 1;
}

/* ----------------------------------------------------------------------- */

/* an allocator that runs dry after info_test_left calls */
static alloc_t info_test_alloc; /* the real one */
static int     info_test_left;

static void *info_test_malloc(size_t size)
{
  if (info_test_left == 0)
    return NULL;
  info_test_left--;

  return info_test_alloc.malloc(size);
}

static void *info_test_realloc(void *ptr, size_t size)
{
  if (info_test_left == 0)
    return NULL;
  info_test_left--;

  return info_test_alloc.realloc(ptr, size);
}

/* Give wuss memory for only n more allocations. */
static void info_test_limit(wuss_t *wuss, int n)
{
  info_test_alloc     = wuss->alloc;
  info_test_left      = n;
  wuss->alloc.malloc  = info_test_malloc;
  wuss->alloc.realloc = info_test_realloc;
}

static void info_test_unlimit(wuss_t *wuss)
{
  wuss->alloc = info_test_alloc;
}

/* ----------------------------------------------------------------------- */

static result_t info_test_info(wuss_t         *wuss,
                               bmfont_t       *font,
                               const bitmap_t *image,
                               wuss_task_t    *task)
{
  result_t        rc;
  wuss_info_t    *info;
  wuss_info_row_t many[INFO_TEST_TOOMANY];
  int             i;
  char            label[8];
  char            value[8];
  wuss_info_row_t row;
  wuss_window_t  *win;
  size2d_t        before, after;

  info = NULL;
  for (i = 0; i < INFO_TEST_TOOMANY; i++)
    many[i] = info_test_short[0];

  printf("test: wuss_info rejects bad arguments\n");
  if (wuss_info_create(task, "T", info_test_short, 2,
                       NULL) != result_NULL_ARG ||
      wuss_info_create(NULL, "T", info_test_short, 2,
                       &info) != result_NULL_ARG ||
      wuss_info_create(task, NULL, info_test_short, 2,
                       &info) != result_NULL_ARG ||
      wuss_info_create(task, "T", NULL, 2, &info) != result_NULL_ARG ||
      wuss_info_create(task, "T", info_test_short, 0,
                       &info) != result_BAD_ARG ||
      wuss_info_create(task, "T", many, INFO_TEST_TOOMANY,
                       &info) != result_BAD_ARG ||
      info != NULL ||
      wuss_info_window(NULL) != NULL ||
      wuss_info_set_rows(NULL, info_test_short, 2) != result_NULL_ARG)
    goto Failure;
  wuss_info_set_image(NULL, NULL); /* safe */
  wuss_info_set_bold_row(NULL, 0);
  wuss_info_destroy(NULL);

  printf("test: wuss_info_create copies its rows into a hidden window\n");
  strcpy(label, "Label");
  strcpy(value, "Value");
  row.label = label;
  row.value = value;
  rc = wuss_info_create(task, "T", &row, 1, &info);
  if (rc != result_OK)
    goto Failure;
  strcpy(label, "x");
  strcpy(value, "y");
  row.label = "Label";
  row.value = "Value";
  win = wuss_info_window(info);
  if (win == NULL || (win->flags & wuss_WINDOW_HIDDEN) == 0 ||
      !info_test_holds(win, font, &row, 1, 0))
    goto Failure;

  printf("test: wuss_info_set_rows resizes the window to fit\n");
  rc = wuss_info_set_rows(info, info_test_short, 2);
  if (rc != result_OK || !info_test_holds(win, font, info_test_short, 2, 0))
    goto Failure;
  before = info_test_size(win);
  rc = wuss_info_set_rows(info, info_test_long, 3);
  if (rc != result_OK || !info_test_holds(win, font, info_test_long, 3, 0))
    goto Failure;
  after = info_test_size(win);
  if (after.w <= before.w || after.h <= before.h)
    goto Failure;
  rc = wuss_info_set_rows(info, info_test_short, 2);
  after = info_test_size(win);
  if (rc != result_OK || !info_test_holds(win, font, info_test_short, 2, 0) ||
      after.w != before.w || after.h != before.h)
    goto Failure;

  printf("test: refused rows leave the dialogue as it was\n");
  if (wuss_info_set_rows(info, NULL, 2) != result_NULL_ARG ||
      wuss_info_set_rows(info, info_test_long, 0) != result_BAD_ARG ||
      wuss_info_set_rows(info, many, INFO_TEST_TOOMANY) != result_BAD_ARG ||
      !info_test_holds(win, font, info_test_short, 2, 0))
    goto Failure;

  printf("test: rows that run out of memory leave the old ones\n");
  for (i = 0; i < INFO_TEST_ALLOCS; i++)
  {
    info_test_limit(wuss, i);
    rc = wuss_info_set_rows(info, info_test_long, 3);
    info_test_unlimit(wuss);
    if (rc == result_OK)
      break;
    if (!info_test_holds(win, font, info_test_short, 2, 0))
      goto Failure;
  }
  if (i == 0 || i == INFO_TEST_ALLOCS ||
      !info_test_holds(win, font, info_test_long, 3, 0))
    goto Failure;

  printf("test: an image sits beside the first two rows\n");
  before = info_test_size(win);
  wuss_info_set_image(info, image);
  rc = wuss_info_set_rows(info, info_test_long, 3);
  after = info_test_size(win);
  if (rc != result_OK || !info_test_holds(win, font, info_test_long, 3, 1) ||
      after.w <= before.w ||
      win->icons[6]->spec.u.bitmap.image != image ||
      win->icons[6]->spec.bbox.x0 < win->icons[3]->spec.bbox.x1 ||
      win->icons[6]->spec.bbox.y1 > win->icons[5]->spec.bbox.y0 ||
      win->icons[5]->spec.bbox.x1 != win->icons[6]->spec.bbox.x1)
    goto Failure;
  wuss_info_set_image(info, NULL);
  rc = wuss_info_set_rows(info, info_test_long, 3);
  after = info_test_size(win);
  if (rc != result_OK || !info_test_holds(win, font, info_test_long, 3, 0) ||
      after.w != before.w)
    goto Failure;

  printf("test: only the bold row's value is bold\n");
  wuss_info_set_bold_row(info, 1);
  rc = wuss_info_set_rows(info, info_test_long, 3);
  if (rc != result_OK)
    goto Failure;
  for (i = 0; i < win->nicons; i++)
    if (((win->icons[i]->spec.flags & wuss_ICON_FONT(wuss_FONT_SLOT_BOLD)) ==
         wuss_ICON_FONT(wuss_FONT_SLOT_BOLD)) != (i == 3))
      goto Failure;

  wuss_info_destroy(info);

  return result_TEST_PASSED;


Failure:
  wuss_info_destroy(info);

  return result_TEST_FAILED;
}

/* ----------------------------------------------------------------------- */

static result_t info_test_proginfo(wuss_t         *wuss,
                                   bmfont_t       *font,
                                   const bitmap_t *image,
                                   wuss_task_t    *a,
                                   wuss_task_t    *b)
{
  static const wuss_info_row_t brief_rows[] =
  {
    { "Name",    "Prog" },
    { "Version", "1.0"  }
  };
  static const wuss_info_row_t full_rows[] =
  {
    { "Name",    "Program"                   },
    { "Purpose", "Testing the info dialogue" },
    { "Author",  "A. N. Author"              },
    { "Version", "1.23 (14 Feb 2026)"        }
  };

  result_t             rc;
  wuss_proginfo_desc_t brief;
  wuss_proginfo_desc_t full;
  wuss_window_t       *win;
  box_t                box;
  int                  i;

  memset(&brief, 0, sizeof(brief));
  brief.name    = "Prog";
  brief.version = "1.0";

  full.name    = "Program";
  full.purpose = "Testing the info dialogue";
  full.author  = "A. N. Author";
  full.version = "1.23 (14 Feb 2026)";
  full.icon    = image;

  printf("test: wuss_proginfo rejects NULL arguments\n");
  if (wuss_proginfo_window(NULL, &brief) != NULL ||
      wuss_proginfo_window(a, NULL) != NULL)
    return result_TEST_FAILED;
  wuss_proginfo_destroy(NULL); /* safe, as is a task with no dialogue */
  wuss_proginfo_destroy(a);

  printf("test: wuss_proginfo leaves out NULL fields\n");
  win = wuss_proginfo_window(a, &brief);
  if (win == NULL || wuss_window_get_task(win) != a ||
      (win->flags & wuss_WINDOW_HIDDEN) == 0)
    return result_TEST_FAILED;
  rc = wuss_window_set_hidden(win, 0);
  if (rc != result_OK || !info_test_holds(win, font, brief_rows, 2, 0))
    return result_TEST_FAILED;
  rc = wuss_window_set_hidden(win, 1);
  if (rc != result_OK)
    return result_TEST_FAILED;

  printf("test: a new desc applies at the next show, and stays on screen\n");
  if (wuss_proginfo_window(a, &full) != win ||
      !info_test_holds(win, font, brief_rows, 2, 0))
    return result_TEST_FAILED;
  wuss_window_get_visible_bounds(win, &box);
  wuss_window_move(win, POINT(INFO_TEST_W - (box.x1 - box.x0),
                              INFO_TEST_H - (box.y1 - box.y0)));
  rc = wuss_window_set_hidden(win, 0);
  if (rc != result_OK || !info_test_holds(win, font, full_rows, 4, 1))
    return result_TEST_FAILED;
  wuss_window_get_visible_bounds(win, &box);
  if (box.x0 < 0 || box.y0 < 0 || box.x1 > INFO_TEST_W ||
      box.y1 > INFO_TEST_H)
    return result_TEST_FAILED;

  printf("test: another task takes the dialogue over\n");
  win = wuss_proginfo_window(b, &brief);
  if (win == NULL || wuss_window_get_task(win) != b)
    return result_TEST_FAILED;
  wuss_proginfo_destroy(a); /* no longer its home */
  if (wuss_proginfo_window(b, &brief) != win)
    return result_TEST_FAILED;
  rc = wuss_window_set_hidden(win, 0);
  if (rc != result_OK || !info_test_holds(win, font, brief_rows, 2, 0))
    return result_TEST_FAILED;

  printf("test: the dialogue is built again after its home task goes\n");
  wuss_proginfo_destroy(b);
  if (wuss->proginfo.task != NULL || wuss->proginfo.info != NULL ||
      wuss->proginfo.dialogue != NULL)
    return result_TEST_FAILED;

  /* and a build that runs out of memory can be tried again */
  win = NULL;
  for (i = 0; i < INFO_TEST_ALLOCS && win == NULL; i++)
  {
    info_test_limit(wuss, i);
    win = wuss_proginfo_window(a, &full);
    info_test_unlimit(wuss);
    if (win == NULL && (wuss->proginfo.task != NULL ||
                        wuss->proginfo.info != NULL ||
                        wuss->proginfo.dialogue != NULL))
      return result_TEST_FAILED;
  }
  if (win == NULL || i == 1)
    return result_TEST_FAILED;
  rc = wuss_window_set_hidden(win, 0);
  if (rc != result_OK || !info_test_holds(win, font, full_rows, 4, 1))
    return result_TEST_FAILED;

  wuss_proginfo_destroy(a);

  return result_TEST_PASSED;
}

/* ----------------------------------------------------------------------- */

result_t info_test(const char *resources)
{
  static unsigned int image_pixels[4 * 4];

  result_t            rc;
  bmfont_t           *font;
  void               *pixels;
  wuss_t             *wuss;
  bitmap_t            bm;
  bitmap_t            image;
  screen_t            scr;
  wuss_font_desc_t    fdesc;
  wuss_task_t        *a, *b;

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

  pixels = malloc((size_t) INFO_TEST_W * 4 * INFO_TEST_H);
  if (pixels == NULL)
    goto Failure;
  rc = bitmap_init(NULL, &bm, SIZE2D(INFO_TEST_W, INFO_TEST_H),
                   pixelfmt_bgrx8888, INFO_TEST_W * 4, NULL, pixels);
  if (rc != result_OK)
    goto Failure;
  rc = bitmap_init(NULL, &image, SIZE2D(4, 4), pixelfmt_bgrx8888, 4 * 4,
                   NULL, image_pixels);
  if (rc != result_OK)
    goto Failure;
  screen_for_bitmap(&scr, &bm);

  fdesc.font       = font;
  fdesc.font_class = wuss_FONT_CLASS_NONE;
  fdesc.name       = NULL;
  rc = wuss_create(&scr, &fdesc, 1, NULL, 0, NULL, NULL, resources, &wuss);
  if (rc != result_OK)
    goto Failure;

  a = mk_task(wuss, info_test_handle, NULL);
  b = mk_task(wuss, info_test_handle, NULL);
  if (a == NULL || b == NULL)
    goto Failure;

  if (info_test_info(wuss, font, &image, a) != result_TEST_PASSED ||
      info_test_proginfo(wuss, font, &image, a, b) != result_TEST_PASSED)
    goto Failure;

  rc = result_TEST_PASSED;
  goto Cleanup;


Failure:
  printf("info_test: failed\n");
  rc = result_TEST_FAILED;

Cleanup:
  wuss_destroy(wuss);
  free(pixels);
  bmfont_destroy(font);

  return rc;
}

#else

result_t info_test(const char *resources)
{
  NOT_USED(resources);

  return result_TEST_PASSED;
}

#endif
