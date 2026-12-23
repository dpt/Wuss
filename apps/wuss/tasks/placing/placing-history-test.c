/* placing-history-test.c -- Placing's undo history tests */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef FORTIFY
#include "fortify/fortify.h"
#endif

#include "base/result.h"
#include "base/utils.h"

#include "wuss/test/all-tests.h"

#include "placing-history.h"

/* ----------------------------------------------------------------------- */

#define CHECK(expr) \
  do \
  { \
    if (!(expr)) \
    { \
      printf("placinghistory: line %d: %s\n", __LINE__, #expr); \
      goto Failure; \
    } \
  } \
  while (0)

/* ASan finds pixels that are freed too soon, twice or never */
result_t placinghistory_test(const char *resources)
{
  placing_history_t h;
  placing_doc_t     doc;
  int               i;

  NOT_USED(resources);

  memset(&h, 0, sizeof(h));
  memset(&doc, 0, sizeof(doc));
  doc.items = calloc(2, sizeof(*doc.items));
  if (doc.items == NULL)
    return result_OOM;
  doc.allocated = 2;

  CHECK(!placing_history_step(&h, &doc, 0));
  CHECK(!placing_history_step(&h, &doc, 1));

  /* add two images */
  for (i = 0; i < 2; i++)
  {
    CHECK(placing_history_begin(&h, &doc) == result_OK);
    doc.items[i].bitmap.base = calloc(1, 4);
    CHECK(doc.items[i].bitmap.base != NULL);
    doc.nitems++;
    placing_history_end(&h, &doc);
  }
  CHECK(h.nundo == 2);

  /* selecting is not a step */
  CHECK(placing_history_begin(&h, &doc) == result_OK);
  doc.items[0].selected = 1;
  placing_history_end(&h, &doc);
  CHECK(h.nundo == 2);

  /* delete the second, then get it back */
  CHECK(placing_history_begin(&h, &doc) == result_OK);
  doc.nitems = 1;
  placing_history_end(&h, &doc);
  CHECK(placing_history_step(&h, &doc, 0));
  CHECK(doc.nitems == 2);
  *(char *) doc.items[1].bitmap.base = 1; /* still there */

  /* all the way back, and forward again */
  CHECK(placing_history_step(&h, &doc, 0));
  CHECK(placing_history_step(&h, &doc, 0));
  CHECK(!placing_history_step(&h, &doc, 0));
  CHECK(doc.nitems == 0);
  CHECK(placing_history_step(&h, &doc, 1) && doc.nitems == 1);
  CHECK(placing_history_step(&h, &doc, 1) && doc.nitems == 2);
  CHECK(placing_history_step(&h, &doc, 1) && doc.nitems == 1);
  CHECK(!placing_history_step(&h, &doc, 1));

  /* a change after an undo forgets the redo steps, and the image that only
   * they hold */
  CHECK(placing_history_step(&h, &doc, 0));
  CHECK(placing_history_step(&h, &doc, 0));
  CHECK(doc.nitems == 1);
  CHECK(placing_history_begin(&h, &doc) == result_OK);
  doc.items[0].pos.x = 1;
  placing_history_end(&h, &doc);
  CHECK(h.nundo == 2 && h.nsteps == 2);

  /* the oldest steps go when it is full */
  for (i = 2; i < PLACING_UNDO_MAX + 5; i++)
  {
    CHECK(placing_history_begin(&h, &doc) == result_OK);
    doc.items[0].pos.x = i;
    placing_history_end(&h, &doc);
  }
  CHECK(h.nundo == PLACING_UNDO_MAX);
  while (placing_history_step(&h, &doc, 0))
    ;
  CHECK(doc.items[0].pos.x == 4);

  placing_history_free(&h, &doc);
  return result_TEST_PASSED;

Failure:
  placing_history_free(&h, &doc);
  return result_TEST_FAILED;
}
