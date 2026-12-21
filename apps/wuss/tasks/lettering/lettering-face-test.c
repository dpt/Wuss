/* lettering-face-test.c -- Lettering's whole-face check tests */

#include <stdio.h>

#ifdef FORTIFY
#include "fortify/fortify.h"
#endif

#include "base/result.h"
#include "base/utils.h"
#include "framebuf/bmfont.h"

#include "wuss/test/all-tests.h"

#include "lettering-face.h"

/* ----------------------------------------------------------------------- */

#define CHECK(cond) \
  do \
  { \
    if (!(cond)) \
    { \
      printf("letteringface: line %d: %s\n", __LINE__, #cond); \
      goto Failure; \
    } \
  } \
  while (0)

/* ink a box of glyph gid, inclusive */
static void ink_box(bmfont_t *font, int gid, int x0, int y0, int x1, int y1)
{
  int x, y;

  for (y = y0; y <= y1; y++)
    for (x = x0; x <= x1; x++)
      bmfont_set_ink(font, gid, x, y, 1);
}

result_t letteringface_test(const char *resources)
{
  /* cell edits on a 16 x 16 cell with its baseline at 12 */
  static const struct
  {
    int left, top, right, bottom;
  }
  edits[] =
  {
    {   0,   0,   0,  0 },
    {   1,   0,   0,  0 },
    { -13,   0,   0,  0 }, /* 3 wide */
    { -14,   0,   0,  0 }, /* too narrow */
    {   0,   0,  16,  0 }, /* 32 wide */
    {   0,   0,  17,  0 }, /* too wide */
    { -11,   0,   0,  0 }, /* too tall for its width */
    {   0, -11,   0,  0 }, /* baseline on the top row */
    {   0, -12,   0,  0 }, /* baseline off the top */
    {   0,   0,   0, -2 },
    {   0,   0,   0, -3 }  /* cell bottom up to the baseline */
  };

  result_t      rc;
  bmfont_t     *font;
  int           edges[4];
  int           map[64];
  unsigned long ideographic_space;
  int           i;
  int           fits;
  int           gid;

  NOT_USED(resources);

  font = NULL;

  printf("test: cell edits fit exactly when bmfont_resize accepts them\n");

  for (i = 0; i < (int) NELEMS(edits); i++)
  {
    rc = bmfont_create_blank(NULL, 16, 16, 12, 1, &font);
    CHECK(rc == result_OK);
    CHECK(letteringface_cell_bottom(font) == 15);

    fits = letteringface_cell_edit_fits(font, edits[i].left, edits[i].top,
                                        edits[i].right, edits[i].bottom);
    rc   = bmfont_resize(font, edits[i].left, edits[i].top, edits[i].right,
                         edits[i].bottom);
    if (fits != (rc == result_OK))
      printf("letteringface: edit %d: fits %d, bmfont_resize 0x%X\n", i,
             fits, rc);
    CHECK(fits == (rc == result_OK));

    bmfont_destroy(font);
    font = NULL;
  }

  printf("test: flips mirror within the advance, or the whole cell\n");

  rc = bmfont_create_blank(NULL, 8, 8, 6, 1, &font);
  CHECK(rc == result_OK);

  /* advance 5: (0,1) goes to (4,1); (6,1) is past the advance and stays */
  bmfont_set_advance(font, 1, 5);
  bmfont_set_ink(font, 1, 0, 1, 1);
  bmfont_set_ink(font, 1, 6, 1, 1);
  letteringface_flip(font, 1, 0);
  CHECK(!bmfont_get_ink(font, 1, 0, 1) && bmfont_get_ink(font, 1, 4, 1));
  CHECK(bmfont_get_ink(font, 1, 6, 1));

  /* no advance: the whole cell, so (1,2) goes to (6,2) */
  bmfont_set_advance(font, 2, 0);
  bmfont_set_ink(font, 2, 1, 2, 1);
  letteringface_flip(font, 2, 0);
  CHECK(!bmfont_get_ink(font, 2, 1, 2) && bmfont_get_ink(font, 2, 6, 2));

  /* vertical: the whole cell, so (6,2) goes to (6,5); twice undoes it */
  letteringface_flip(font, 2, 1);
  CHECK(!bmfont_get_ink(font, 2, 6, 2) && bmfont_get_ink(font, 2, 6, 5));
  letteringface_flip(font, 2, 1);
  CHECK(bmfont_get_ink(font, 2, 6, 2) && !bmfont_get_ink(font, 2, 6, 5));

  bmfont_destroy(font);
  font = NULL;

  printf("test: slant shears about the baseline, or refuses to clip\n");

  /* 8x8, baseline 6: a column at x=3 from the top to the bottom */
  rc = bmfont_create_blank(NULL, 8, 8, 6, 1, &font);
  CHECK(rc == result_OK);
  ink_box(font, 1, 3, 0, 3, 7);
  CHECK(letteringface_slant(font, 1) == 0);
  CHECK(bmfont_get_ink(font, 1, 4, 0)); /* top row: one right */
  CHECK(bmfont_get_ink(font, 1, 4, 3));
  CHECK(bmfont_get_ink(font, 1, 3, 4)); /* rows by the baseline stay */
  CHECK(bmfont_get_ink(font, 1, 3, 7));
  CHECK(!bmfont_get_ink(font, 1, 3, 0));

  /* ink at the right edge of the top row would leave the cell */
  bmfont_set_ink(font, 2, 7, 0, 1);
  CHECK(letteringface_slant(font, 2) == LETTERINGFACE_EDGE_RIGHT);
  CHECK(bmfont_get_ink(font, 2, 7, 0));

  printf("test: spread names the edges it would cross\n");

  /* (7,0) is on the top and right edges */
  CHECK(letteringface_spread_edges(font, 2, bmfont_SPREAD(2, 1)) ==
        LETTERINGFACE_EDGE_RIGHT);
  CHECK(letteringface_spread_edges(font, 2, bmfont_SPREAD(2, 0)) ==
        (LETTERINGFACE_EDGE_TOP | LETTERINGFACE_EDGE_RIGHT));
  CHECK(letteringface_spread_edges(font, 1, bmfont_SPREAD(0, 1)) == 0);
  CHECK(letteringface_spread_edges(font, 1, bmfont_SPREAD(1, 2)) ==
        LETTERINGFACE_EDGE_BOTTOM); /* the slanted column reaches row 7 */

  bmfont_destroy(font);
  font = NULL;

  printf("test: Trim finds the margins, keeps the advances and gives columns "
         "back to keep the cell a valid size\n");

  rc = bmfont_create_blank(NULL, 16, 16, 12, 1, &font);
  CHECK(rc == result_OK);

  /* blank: keeps the left, the baseline row, the advances and a row below */
  CHECK(letteringface_trim_edges(font, edges));
  CHECK(edges[0] == 0 && edges[1] == 11 && edges[2] == 1 && edges[3] == 2);

  /* ink in columns 3..5, rows 4..13, advances 6: the cell would be 3 wide
   * and 10 tall, too tall, so one column comes back at the right */
  for (gid = 0; gid < bmfont_get_count(font); gid++)
    bmfont_set_advance(font, gid, 6);
  ink_box(font, 0, 3, 4, 5, 13);
  CHECK(letteringface_trim_edges(font, edges));
  CHECK(edges[0] == 3 && edges[1] == 4 && edges[2] == 9 && edges[3] == 2);

  /* bmfont takes it, and there is then nothing left to trim */
  rc = bmfont_resize(font, -edges[0], -edges[1], -edges[2], -edges[3]);
  CHECK(rc == result_OK);
  CHECK(!letteringface_trim_edges(font, edges));

  bmfont_destroy(font);
  font = NULL;

  printf("test: Compact keeps inked glyphs and spaces, sorted by codepoint, "
         "and drops the empty row\n");

  rc = bmfont_create_blank(NULL, 8, 8, 6, 2, &font);
  CHECK(rc == result_OK);

  /* glyph 0 is U+0020 in the implicit cmap */
  ideographic_space = 0x3000;
  rc = bmfont_set_codepoints(font, 3, &ideographic_space, 1);
  CHECK(rc == result_OK);
  ink_box(font, 5, 1, 1, 2, 2);
  ink_box(font, 40, 0, 0, 0, 0);
  CHECK(letteringface_inked(font, 5) && letteringface_inked(font, 40));
  CHECK(!letteringface_inked(font, 3));

  /* U+3000 sorts after U+0025 and U+0048 */
  CHECK(letteringface_compacts(font, map));
  for (gid = 0; gid < 64; gid++)
  {
    switch (gid)
    {
    case 0:  CHECK(map[gid] == 0); break;
    case 3:  CHECK(map[gid] == 3); break;
    case 5:  CHECK(map[gid] == 1); break;
    case 40: CHECK(map[gid] == 2); break;
    default: CHECK(map[gid] == -1); break;
    }
  }

  bmfont_destroy(font);
  font = NULL;

  printf("test: Compact changes nothing in a full single row\n");

  rc = bmfont_create_blank(NULL, 8, 8, 6, 1, &font);
  CHECK(rc == result_OK);
  for (gid = 0; gid < bmfont_get_count(font); gid++)
    ink_box(font, gid, 0, 0, 0, 0);
  CHECK(!letteringface_compacts(font, map));
  for (gid = 0; gid < bmfont_get_count(font); gid++)
    CHECK(map[gid] == gid);

  bmfont_destroy(font);
  font = NULL;

  printf("test: Populate boxes empty glyphs, adds missing ones and keeps the "
         "rest\n");

  /* one row, U+0020..U+003F, with ink in U+003E */
  rc = bmfont_create_blank(NULL, 8, 8, 6, 1, &font);
  CHECK(rc == result_OK);
  bmfont_set_ink(font, 30, 3, 3, 1);

  /* U+0020 is a space and U+003E has ink: both stay */
  CHECK(letteringface_populate_plan(font, 0x20, 34, map) == 34);
  for (i = 0; i < 34; i++)
    CHECK(map[i] == ((i == 0 || i == 30) ? -1 : i));

  /* surrogates get no glyph */
  CHECK(letteringface_populate_plan(font, 0xD7FF, 2, map) == 33);
  CHECK(map[0] == 32 && map[1] == -1);

  /* the box spans columns 0..6 and rows 0..5 */
  CHECK(letteringface_populate(font, 31, 0x3F) == result_OK);
  CHECK(bmfont_get_ink(font, 31, 0, 0) && bmfont_get_ink(font, 31, 6, 5));
  CHECK(!bmfont_get_ink(font, 31, 3, 3));
  CHECK(!bmfont_get_ink(font, 31, 7, 0) && !bmfont_get_ink(font, 31, 0, 6));
  CHECK(bmfont_get_advance(font, 31) == 7);

  /* a new codepoint is mapped; a new space is mapped but stays blank */
  rc = bmfont_set_codepoints(font, 0, NULL, 0); /* the cmap is now explicit */
  CHECK(rc == result_OK);
  rc = bmfont_add_rows(font, 1);
  CHECK(rc == result_OK);
  CHECK(letteringface_populate_plan(font, 0x9F, 2, map) == 64);
  CHECK(map[0] == 32 && map[1] == 33);
  CHECK(letteringface_populate(font, 32, 0x9F) == result_OK);
  CHECK(letteringface_populate(font, 33, 0xA0) == result_OK);
  CHECK(bmfont_lookup(font, 0x9F) == 32 && letteringface_inked(font, 32));
  CHECK(bmfont_lookup(font, 0xA0) == 33 && !letteringface_inked(font, 33));

  /* a second go has nothing to do */
  CHECK(letteringface_populate_plan(font, 0x9F, 2, map) == 64);
  CHECK(map[0] == -1 && map[1] == -1);

  bmfont_destroy(font);

  return result_TEST_PASSED;

Failure:
  bmfont_destroy(font);

  return result_TEST_FAILED;
}
