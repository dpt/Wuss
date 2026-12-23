/* placing-arrange-test.c -- Placing's arrangement arithmetic tests */

#include <stdio.h>

#ifdef FORTIFY
#include "fortify/fortify.h"
#endif

#include "base/result.h"
#include "base/utils.h"

#include "wuss/test/all-tests.h"

#ifdef WUSS_APP

#include "placing-arrange.h"

/* ----------------------------------------------------------------------- */

#define PAGE 100

result_t placingarrange_test(const char *resources)
{
  /* three spans of sizes 10, 20 and 30, out of order along the axis */
  static const struct
  {
    placing_axis_t axis;
    int            page;
    int            n;
    int            to[3];
  }
  cases[] =
  {
    { { placing_ARRANGE_NONE,   0                    }, PAGE, 3, { 50, 5, 20 } },
    { { placing_ARRANGE_START,  0                    }, PAGE, 3, { 0, 0, 0 } },
    { { placing_ARRANGE_END,    0                    }, PAGE, 3, { 90, 80, 70 } },
    { { placing_ARRANGE_CENTRE, 0                    }, PAGE, 3, { 45, 40, 35 } },
    { { placing_ARRANGE_SPREAD, 0                    }, PAGE, 3, { 55, 5, 25 } },
    { { placing_ARRANGE_SPREAD, 4                    }, PAGE, 3, { 63, 5, 29 } },
    { { placing_ARRANGE_SPREAD, placing_SPACING_EVEN }, PAGE, 3, { 90, 0, 40 } },
    { { placing_ARRANGE_SPREAD, placing_SPACING_EVEN }, 40,   3, { 30, 0, 10 } },
    { { placing_ARRANGE_SPREAD, placing_SPACING_EVEN }, PAGE, 1, { 45 } },
    { { placing_ARRANGE_SPREAD, 4                    }, PAGE, 1, { 50 } },
    { { placing_ARRANGE_SPREAD, 4                    }, PAGE, 0, { 0 } }
  };

  size_t c;
  int    i;

  NOT_USED(resources);

  for (c = 0; c < NELEMS(cases); c++)
  {
    placing_span_t spans[3] = { { 50, 10, 0 }, { 5, 20, 0 }, { 20, 30, 0 } };

    placing_arrange_spans(&cases[c].axis, cases[c].page, spans, cases[c].n);
    for (i = 0; i < cases[c].n; i++)
      if (spans[i].to != cases[c].to[i])
      {
        printf("placingarrange: case %d: span %d went to %d, not %d\n",
               (int) c, i, spans[i].to, cases[c].to[i]);
        return result_TEST_FAILED;
      }
  }

  /* spans at the same place keep their order */
  {
    placing_axis_t axis     = { placing_ARRANGE_SPREAD, 0 };
    placing_span_t spans[2] = { { 7, 10, 0 }, { 7, 20, 0 } };

    placing_arrange_spans(&axis, PAGE, spans, 2);
    if (spans[0].to != 7 || spans[1].to != 17)
    {
      printf("placingarrange: spans at one place went to %d and %d\n",
             spans[0].to, spans[1].to);
      return result_TEST_FAILED;
    }
  }

  return result_TEST_PASSED;
}

#else

result_t placingarrange_test(const char *resources)
{
  NOT_USED(resources);

  return result_TEST_PASSED;
}

#endif /* WUSS_APP */
