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

#include "framebuf/bmfont.h"
#include "framebuf/colour.h"
#include "io/path.h"
#include "text/mdtext.h"
#include "wuss/icon.h"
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

/* the Spacing dialogue's buttons, by place in confdlg_t::icons */
enum
{
  SPACING_DEFAULT = 6, /* after two rows of label, slider and value */
  SPACING_APPLY   = 8
};

static int applied; /* calls of spacing_applied */

static result_t spacing_applied(void *instance, int old)
{
  NOT_USED(instance);
  NOT_USED(old);

  applied++;

  return result_OK;
}

static result_t ignore_events(wuss_window_t      *window,
                              const wuss_event_t *event,
                              void               *task_data)
{
  NOT_USED(window);
  NOT_USED(event);
  NOT_USED(task_data);

  return result_OK;
}

/* click a button of the Spacing dialogue with ADJUST, which leaves it open */
static result_t press(textstyle_t *ts, int icon)
{
  wuss_event_t event;

  memset(&event, 0, sizeof(event));
  event.kind             = wuss_EVENT_ICON;
  event.data.icon.icon   = ts->spacing_dlg.icons[icon];
  event.data.icon.button = wuss_BUTTON_ADJUST;
  event.data.icon.action = wuss_MOUSE_UP;

  return confdlg_event(&ts->spacing_dlg,
                       wuss_dialogue_window(ts->spacing_dlg.dialogue),
                       &event);
}

/* drag a row's slider to value */
static void slide(textstyle_t *ts, int row, int value)
{
  wuss_icon_set_value(wuss_dialogue_window(ts->spacing_dlg.dialogue),
                      ts->spacing_dlg.rows[row].slider, value);
}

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
  result_t           rc;
  wuss_fixture_t     fixture;
  bmfont_t          *font;
  wuss_font_desc_t   desc;
  taskapp_instance_t instance;
  textstyle_t        ts;
  colour_t           fg, bg;
  const colour_t    *palette;
  int                npalette;
  colour_t           reversed[wuss_SYSTEM_PALETTE_LENGTH];
  int                i;
  mdtext_t           md;
  wuss_menu_t        other;
  wuss_event_t       quit;

  font = NULL;

  rc = wuss_fixture_open(&fixture, 400, 300);
  if (rc)
    return result_TEST_FAILED;

  /* the dialogue's layout measures text, so the wuss needs a real font */
  rc = bmfont_create(NULL,
                     pathf("%s/resources/bmfonts/Tiny/Regular.png", resources),
                     &font);
  CHECK(rc == result_OK);
  memset(&desc, 0, sizeof(desc));
  desc.font = font;
  CHECK(wuss_set_font_n(fixture.wuss, 0, &desc) == result_OK);

  memset(&instance, 0, sizeof(instance));
  instance.wuss     = fixture.wuss;
  instance.delegate = mk_task(fixture.wuss, ignore_events, NULL);
  CHECK(instance.delegate != NULL);

  printf("test: a new style is unspaced, Left (ticked) and black on white\n");

  applied = 0;
  memset(&ts, 0, sizeof(ts));
  rc = textstyle_init(&ts, &instance, 0, spacing_applied);
  CHECK(rc == result_OK);
  CHECK(ts.spacing.letter_spacing == 0 && ts.spacing.word_spacing == 0);
  CHECK(ts.align == mdtext_ALIGN_LEFT && ticked(&ts.align_menu) == 0);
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

  printf("test: a pick sets the alignment, moves the tick and reaches the "
         "text\n");

  CHECK(pick(&ts, &ts.align_menu, 2));
  CHECK(ticked(&ts.align_menu) == 2);

  memset(&md, 0, sizeof(md));
  textstyle_apply(&ts, &md);
  CHECK(md.align == mdtext_ALIGN_RIGHT);

  printf("test: the Spacing dialogue sets the spacing on Apply and zeroes it "
         "on Default\n");

  slide(&ts, 0, -1);
  slide(&ts, 1, 7);
  CHECK(ts.spacing.letter_spacing == 0 && ts.spacing.word_spacing == 0);
  CHECK(press(&ts, SPACING_APPLY) == result_OK && applied == 1);
  textstyle_apply(&ts, &md);
  CHECK(md.spacing.letter_spacing == -1 && md.spacing.word_spacing == 7);

  CHECK(press(&ts, SPACING_DEFAULT) == result_OK && applied == 2);
  textstyle_apply(&ts, &md);
  CHECK(md.spacing.letter_spacing == 0 && md.spacing.word_spacing == 0);

  slide(&ts, 1, 2);
  CHECK(press(&ts, SPACING_APPLY) == result_OK && applied == 3);

  printf("test: a pick from another menu is not the style's\n");

  memset(&other, 0, sizeof(other));
  CHECK(!pick(&ts, &other, 0));
  CHECK(ts.spacing.word_spacing == 2 && ts.align == mdtext_ALIGN_RIGHT);

  printf("test: Reset restores the style but leaves the ticks for the "
         "caller\n");

  textstyle_reset(&ts);
  CHECK(ts.spacing.letter_spacing == 0 && ts.spacing.word_spacing == 0);
  CHECK(ts.align == mdtext_ALIGN_LEFT && ticked(&ts.align_menu) == 2);
  textstyle_ticks(&ts, NULL);
  CHECK(ticked(&ts.align_menu) == 0);

  memset(&quit, 0, sizeof(quit));
  quit.kind = wuss_EVENT_QUIT;
  CHECK(confdlg_event(&ts.spacing_dlg, NULL, &quit) == result_OK);

  printf("test: with None, the background starts white and None is "
         "transparent\n");

  memset(&ts, 0, sizeof(ts));
  rc = textstyle_init(&ts, &instance, 1, spacing_applied);
  CHECK(rc == result_OK);
  CHECK(ts.bg == wuss_COLOUR_WHITE);
  ts.bg = wuss_NO_BACKGROUND;
  textstyle_colours(&ts, &fg, &bg);
  CHECK(colour_get_alpha(&bg) == 0);
  CHECK(confdlg_event(&ts.spacing_dlg, NULL, &quit) == result_OK);

  wuss_fixture_close(&fixture);
  bmfont_destroy(font);

  return result_TEST_PASSED;

Failure:
  wuss_fixture_close(&fixture);
  bmfont_destroy(font);

  return result_TEST_FAILED;
}

#else

result_t textstyle_test(const char *resources)
{
  NOT_USED(resources);
  return result_TEST_PASSED;
}

#endif
