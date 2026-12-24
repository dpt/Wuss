/* textstyle-test.c -- shared text style menu tests */

#include <stdio.h>
#include <string.h>

#ifdef FORTIFY
#include "fortify/fortify.h"
#endif

#include "base/result.h"
#include "base/utils.h"

#include "wuss/test/all-tests.h"

#ifdef WUSS_APP

#include "framebuf/colour.h"
#include "text/mdtext.h"
#include "wuss/menu.h"
#include "wuss/task.h"
#include "wuss/wuss.h"

#include "../../../../libraries/wuss/test/harness.h"
#include "textstyle.h"

/* ----------------------------------------------------------------------- */

#define CHECK(cond) \
  do \
  { \
    if (!(cond)) \
    { \
      printf("textstyle: line %d: %s\n", __LINE__, #cond); \
      goto Failure; \
    } \
  } \
  while (0)

/* pick row index of menu, as a SELECT click */
static int pick(textstyle_t *ts, const wuss_menu_t *menu, int index)
{
  wuss_event_t event;

  memset(&event, 0, sizeof(event));
  event.kind                   = wuss_EVENT_MENU_SELECT;
  event.data.menu_select.menu  = menu;
  event.data.menu_select.index = index;

  return textstyle_select(ts, NULL, &event);
}

/* the row of menu that is ticked, or -1 if none or more than one is */
static int ticked(const wuss_menu_t *menu)
{
  int row;
  int i;

  row = -1;
  for (i = 0; i < menu->nitems; i++)
    if (menu->items[i].flags & wuss_MENU_ITEM_TICKED)
    {
      if (row >= 0)
        return -1;
      row = i;
    }

  return row;
}

result_t textstyle_test(const char *resources)
{
  result_t        rc;
  wuss_fixture_t  fixture;
  textstyle_t     ts;
  colour_t        fg, bg;
  const colour_t *palette;
  int             npalette;
  colour_t        reversed[wuss_SYSTEM_PALETTE_LENGTH];
  int             i;
  mdtext_t        md;
  wuss_menu_t     other;

  NOT_USED(resources);

  rc = wuss_fixture_open(&fixture, 400, 300);
  if (rc)
    return result_TEST_FAILED;

  printf("test: a new style is Normal, Left, black on white and ticks "
         "them\n");

  rc = textstyle_init(&ts, fixture.wuss, 0);
  CHECK(rc == result_OK);
  CHECK(ts.spacing == 0 && ts.align == mdtext_ALIGN_LEFT);
  CHECK(ticked(&ts.spacing_menu) == 0 && ticked(&ts.align_menu) == 0);
  textstyle_colours(&ts, &fg, &bg);
  CHECK(fg.primary == colour_rgb(0x00, 0x00, 0x00).primary);
  CHECK(bg.primary == colour_rgb(0xFF, 0xFF, 0xFF).primary);

  printf("test: the default colours follow a palette change\n");

  palette = wuss_get_palette(fixture.wuss, &npalette);
  CHECK(npalette <= (int) NELEMS(reversed));
  for (i = 0; i < npalette; i++)
    reversed[i] = palette[npalette - 1 - i];
  rc = wuss_set_palette(fixture.wuss, reversed, npalette);
  CHECK(rc == result_OK);
  textstyle_colours(&ts, &fg, &bg);
  CHECK(fg.primary == colour_rgb(0x00, 0x00, 0x00).primary);
  CHECK(bg.primary == colour_rgb(0xFF, 0xFF, 0xFF).primary);

  printf("test: picks set the spacing and alignment, move the ticks and "
         "reach the text\n");

  CHECK(pick(&ts, &ts.spacing_menu, 3));
  CHECK(pick(&ts, &ts.align_menu, 2));
  CHECK(ticked(&ts.spacing_menu) == 3 && ticked(&ts.align_menu) == 2);

  memset(&md, 0, sizeof(md));
  textstyle_apply(&ts, &md);
  CHECK(md.spacing.letter_spacing == 1 && md.spacing.word_spacing == 1);
  CHECK(md.align == mdtext_ALIGN_RIGHT);

  CHECK(pick(&ts, &ts.spacing_menu, 2));
  textstyle_apply(&ts, &md);
  CHECK(md.spacing.letter_spacing == 0 && md.spacing.word_spacing == 1);

  printf("test: a pick from another menu is not the style's\n");

  memset(&other, 0, sizeof(other));
  CHECK(!pick(&ts, &other, 0));
  CHECK(ts.spacing == 2 && ts.align == mdtext_ALIGN_RIGHT);

  printf("test: Reset restores the style but leaves the ticks for the "
         "caller\n");

  textstyle_reset(&ts);
  CHECK(ts.spacing == 0 && ts.align == mdtext_ALIGN_LEFT);
  textstyle_ticks(&ts, NULL);
  CHECK(ticked(&ts.spacing_menu) == 0 && ticked(&ts.align_menu) == 0);

  printf("test: with None, the background starts white and None is "
         "transparent\n");

  rc = textstyle_init(&ts, fixture.wuss, 1);
  CHECK(rc == result_OK);
  CHECK(ts.bg == wuss_COLOUR_WHITE);
  ts.bg = wuss_NO_BACKGROUND;
  textstyle_colours(&ts, &fg, &bg);
  CHECK(colour_get_alpha(&bg) == 0);

  wuss_fixture_close(&fixture);

  return result_TEST_PASSED;

Failure:
  wuss_fixture_close(&fixture);

  return result_TEST_FAILED;
}

#else

result_t textstyle_test(const char *resources)
{
  NOT_USED(resources);
  return result_TEST_PASSED;
}

#endif
