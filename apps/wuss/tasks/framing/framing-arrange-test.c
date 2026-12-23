/* framing-arrange-test.c -- Framing's arrangement arithmetic tests */

#include <stdio.h>

#ifdef FORTIFY
#include "fortify/fortify.h"
#endif

#include "base/result.h"
#include "base/utils.h"

#include "wuss/test/all-tests.h"

#ifdef WUSS_APP

#include "framing-arrange.h"

/* ----------------------------------------------------------------------- */

#define PAGE 100

result_t framingarrange_test(const char *resources)
{
  /* three spans of sizes 10, 20 and 30, out of order along the axis */
  static const struct
  {
    framing_axis_t axis;
    int            page;
    int            n;
    int            to[3];
  }
  cases[] =
  {
    { { framing_ARRANGE_NONE,   0                    }, PAGE, 3, { 50, 5, 20 } },
    { { framing_ARRANGE_START,  0                    }, PAGE, 3, { 0, 0, 0 } },
    { { framing_ARRANGE_END,    0                    }, PAGE, 3, { 90, 80, 70 } },
    { { framing_ARRANGE_CENTRE, 0                    }, PAGE, 3, { 45, 40, 35 } },
    { { framing_ARRANGE_SPREAD, 0                    }, PAGE, 3, { 55, 5, 25 } },
    { { framing_ARRANGE_SPREAD, 4                    }, PAGE, 3, { 63, 5, 29 } },
    { { framing_ARRANGE_SPREAD, framing_SPACING_EVEN }, PAGE, 3, { 90, 0, 40 } },
    { { framing_ARRANGE_SPREAD, framing_SPACING_EVEN }, 40,   3, { 30, 0, 10 } },
    { { framing_ARRANGE_SPREAD, framing_SPACING_EVEN }, PAGE, 1, { 45 } },
    { { framing_ARRANGE_SPREAD, 4                    }, PAGE, 1, { 50 } },
    { { framing_ARRANGE_SPREAD, 4                    }, PAGE, 0, { 0 } }
  };

  /* positions to snap */
  static const struct
  {
    int pos, grid, lo, hi;
    int to;
  }
  snaps[] =
  {
    { 7,   16, -100, 100, 0   },
    { 8,   16, -100, 100, 16  },
    { 32,  16, -100, 100, 32  },
    { -7,  16, -100, 100, 0   },
    { -9,  16, -100, 100, -16 },
    { 99,  16, -100, 100, 96  }, /* 96 is nearest */
    { 95,  16, -100, 94,  80  }, /* 96 is out of range */
    { -95, 16, -94,  100, -80 },
    { 5,   16, 2,    10,  5   }, /* none in range */
    { 12,  16, 2,    10,  10  }
  };

  size_t c;
  int    i;

  NOT_USED(resources);

  for (c = 0; c < NELEMS(snaps); c++)
  {
    i = framing_snap(snaps[c].pos, snaps[c].grid, snaps[c].lo, snaps[c].hi);
    if (i != snaps[c].to)
    {
      printf("framingarrange: %d snapped to %d, not %d\n", snaps[c].pos, i,
             snaps[c].to);
      return result_TEST_FAILED;
    }
  }

  for (c = 0; c < NELEMS(cases); c++)
  {
    framing_span_t spans[3] = { { 50, 10, 0 }, { 5, 20, 0 }, { 20, 30, 0 } };

    framing_arrange_spans(&cases[c].axis, cases[c].page, spans, cases[c].n);
    for (i = 0; i < cases[c].n; i++)
      if (spans[i].to != cases[c].to[i])
      {
        printf("framingarrange: case %d: span %d went to %d, not %d\n",
               (int) c, i, spans[i].to, cases[c].to[i]);
        return result_TEST_FAILED;
      }
  }

  /* spans at the same place keep their order */
  {
    framing_axis_t axis     = { framing_ARRANGE_SPREAD, 0 };
    framing_span_t spans[2] = { { 7, 10, 0 }, { 7, 20, 0 } };

    framing_arrange_spans(&axis, PAGE, spans, 2);
    if (spans[0].to != 7 || spans[1].to != 17)
    {
      printf("framingarrange: spans at one place went to %d and %d\n",
             spans[0].to, spans[1].to);
      return result_TEST_FAILED;
    }
  }

  return result_TEST_PASSED;
}

#else

result_t framingarrange_test(const char *resources)
{
  NOT_USED(resources);

  return result_TEST_PASSED;
}

#endif /* WUSS_APP */
