/* framing-history-test.c -- Framing's undo history tests */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef FORTIFY
#include "fortify/fortify.h"
#endif

#include "base/result.h"
#include "base/utils.h"
#include "utils/array.h"

#include "wuss/test/all-tests.h"

#include "framing-history.h"

/* ----------------------------------------------------------------------- */

#define CHECK(expr) \
  do \
  { \
    if (!(expr)) \
    { \
      printf("framinghistory: line %d: %s\n", __LINE__, #expr); \
      goto Failure; \
    } \
  } \
  while (0)

/* ASan finds pixels that are freed too soon, twice or never */
result_t framinghistory_test(const char *resources)
{
  framing_history_t h;
  framing_doc_t     doc;
  int               i;

  NOT_USED(resources);

  memset(&h, 0, sizeof(h));
  memset(&doc, 0, sizeof(doc));
  doc.items = calloc(2, sizeof(*doc.items));
  if (doc.items == NULL)
    return result_OOM;
  doc.allocated = 2;

  CHECK(!framing_history_step(&h, &doc, 0));
  CHECK(!framing_history_step(&h, &doc, 1));

  /* add two images */
  for (i = 0; i < 2; i++)
  {
    CHECK(framing_history_begin(&h, &doc) == result_OK);
    doc.items[i].bitmap.base = calloc(1, 4);
    CHECK(doc.items[i].bitmap.base != NULL);
    doc.nitems++;
    framing_history_end(&h, &doc);
  }
  CHECK(h.nundo == 2);

  /* selecting is not a step */
  CHECK(framing_history_begin(&h, &doc) == result_OK);
  doc.items[0].selected = 1;
  framing_history_end(&h, &doc);
  CHECK(h.nundo == 2);

  /* delete the second, then get it back */
  CHECK(framing_history_begin(&h, &doc) == result_OK);
  doc.nitems = 1;
  framing_history_end(&h, &doc);
  CHECK(framing_history_step(&h, &doc, 0));
  CHECK(doc.nitems == 2);
  *(char *) doc.items[1].bitmap.base = 1; /* still there */

  /* all the way back, and forward again */
  CHECK(framing_history_step(&h, &doc, 0));
  CHECK(framing_history_step(&h, &doc, 0));
  CHECK(!framing_history_step(&h, &doc, 0));
  CHECK(doc.nitems == 0);
  CHECK(framing_history_step(&h, &doc, 1) && doc.nitems == 1);
  CHECK(framing_history_step(&h, &doc, 1) && doc.nitems == 2);
  CHECK(framing_history_step(&h, &doc, 1) && doc.nitems == 1);
  CHECK(!framing_history_step(&h, &doc, 1));

  /* a change after an undo forgets the redo steps, and the image that only
   * they hold */
  CHECK(framing_history_step(&h, &doc, 0));
  CHECK(framing_history_step(&h, &doc, 0));
  CHECK(doc.nitems == 1);
  CHECK(framing_history_begin(&h, &doc) == result_OK);
  doc.items[0].pos.x = 1;
  framing_history_end(&h, &doc);
  CHECK(h.nundo == 2 && h.nsteps == 2);

  /* a frame alone is a step */
  CHECK(framing_history_begin(&h, &doc) == result_OK);
  doc.items[0].frame.width = 1;
  framing_history_end(&h, &doc);
  CHECK(h.nundo == 3);
  CHECK(framing_history_step(&h, &doc, 0));
  CHECK(doc.items[0].frame.width == 0);

  /* an abandoned change is not a step, and keeps the redo steps */
  CHECK(framing_history_begin(&h, &doc) == result_OK);
  doc.items[0].pos.x = 99;
  framing_history_cancel(&h, &doc);
  CHECK(doc.nitems == 1 && doc.items[0].pos.x == 1);
  CHECK(h.nundo == 2 && h.nsteps == 3);
  *(char *) doc.items[0].bitmap.base = 1; /* still there */

  /* the oldest steps go when it is full */
  for (i = 2; i < FRAMING_UNDO_MAX + 5; i++)
  {
    CHECK(framing_history_begin(&h, &doc) == result_OK);
    doc.items[0].pos.x = i;
    framing_history_end(&h, &doc);
  }
  CHECK(h.nundo == FRAMING_UNDO_MAX);
  while (framing_history_step(&h, &doc, 0))
    ;
  CHECK(doc.items[0].pos.x == 4);

  /* a duplicate shares its original's pixels, and outlives it */
  CHECK(framing_history_begin(&h, &doc) == result_OK);
  CHECK(array_grow((void **) &doc.items, sizeof(*doc.items), doc.nitems,
                   &doc.allocated, 2, 2) == 0);
  doc.items[1] = doc.items[0];
  doc.items[2] = doc.items[0];
  doc.nitems   = 3;
  framing_history_end(&h, &doc);
  CHECK(framing_history_begin(&h, &doc) == result_OK);
  doc.items[0] = doc.items[2];
  doc.nitems   = 2;
  framing_history_end(&h, &doc);
  CHECK(h.nundo == 2);
  *(char *) doc.items[1].bitmap.base = 1; /* still there */

  framing_history_free(&h, &doc);
  return result_TEST_PASSED;

Failure:
  framing_history_free(&h, &doc);
  return result_TEST_FAILED;
}
