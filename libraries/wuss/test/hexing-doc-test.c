/* wuss/test/hexing-doc-test.c -- Hexing byte editing and undo tests */

#include <stdio.h>

#ifdef FORTIFY
#include "fortify/fortify.h"
#endif

#include "base/result.h"
#include "base/utils.h"

#include "../../../apps/wuss/tasks/hexing/hexing-doc.h"

#include "wuss/test/all-tests.h"
#include "test/tmpdir.h"

/* ----------------------------------------------------------------------- */

#define CHECK(cond) \
  do \
  { \
    if (!(cond)) \
    { \
      printf("hexingdoc: line %d: %s\n", __LINE__, #cond); \
      hexingdoc_destroy(doc); \
      return result_TEST_FAILED; \
    } \
  } \
  while (0)

/* write n bytes of data to path; 0 on success */
static int write_file(const char *path, const char *data, size_t n)
{
  FILE *f;
  int   bad;

  f = fopen(path, "wb");
  if (f == NULL)
    return 1;

  bad = fwrite(data, 1, n, f) != n;
  if (fclose(f) != 0)
    bad = 1;

  return bad;
}

result_t hexingdoc_test(const char *resources)
{
  hexingdoc_t *doc;
  char         path[512];
  size_t       offset;

  NOT_USED(resources);

  doc = NULL;

  CHECK(test_tmppath(path, sizeof(path), "hexing.bin"));
  CHECK(write_file(path, "ABCD", 4) == 0);

  CHECK(hexingdoc_load(path, &doc) == result_OK);
  CHECK(hexingdoc_length(doc) == 4);
  CHECK(hexingdoc_byte(doc, 1) == 'B');
  CHECK(!hexingdoc_modified(doc));
  CHECK(!hexingdoc_can_undo(doc));

  /* two nibbles typed into one byte make one step */
  CHECK(hexingdoc_set(doc, 1, 0x72, 0) == result_OK);
  CHECK(hexingdoc_set(doc, 1, 0x7A, 1) == result_OK);
  CHECK(hexingdoc_byte(doc, 1) == 0x7A);
  CHECK(hexingdoc_changed(doc, 1));
  CHECK(!hexingdoc_changed(doc, 0));
  CHECK(hexingdoc_modified(doc));

  CHECK(hexingdoc_undo(doc, &offset) == 1);
  CHECK(offset == 1);
  CHECK(hexingdoc_byte(doc, 1) == 'B');
  CHECK(!hexingdoc_modified(doc));
  CHECK(!hexingdoc_can_undo(doc));
  CHECK(hexingdoc_can_redo(doc));

  CHECK(hexingdoc_redo(doc, &offset) == 1);
  CHECK(hexingdoc_byte(doc, 1) == 0x7A);
  CHECK(!hexingdoc_can_redo(doc));

  /* a merge after an undo makes a new step */
  CHECK(hexingdoc_set(doc, 2, 'x', 0) == result_OK);
  CHECK(hexingdoc_undo(doc, &offset) == 1);
  CHECK(hexingdoc_set(doc, 1, 'y', 1) == result_OK);
  CHECK(!hexingdoc_can_redo(doc));
  CHECK(hexingdoc_undo(doc, &offset) == 1);
  CHECK(hexingdoc_byte(doc, 1) == 0x7A);

  /* setting a byte back by hand clears its change */
  CHECK(hexingdoc_set(doc, 1, 'B', 0) == result_OK);
  CHECK(!hexingdoc_modified(doc));
  CHECK(hexingdoc_set(doc, 3, 'Z', 0) == result_OK);

  /* save alone, as for a scrap file, leaves the changes; set_saved clears
   * them but keeps the history */
  CHECK(hexingdoc_save(doc, path) == result_OK);
  CHECK(hexingdoc_modified(doc));
  hexingdoc_set_saved(doc);
  CHECK(!hexingdoc_modified(doc));
  CHECK(hexingdoc_can_undo(doc));
  CHECK(hexingdoc_undo(doc, &offset) == 1);
  CHECK(offset == 3);
  CHECK(hexingdoc_modified(doc));

  hexingdoc_revert(doc);
  CHECK(hexingdoc_byte(doc, 3) == 'Z');
  CHECK(!hexingdoc_modified(doc));
  CHECK(!hexingdoc_can_undo(doc));
  CHECK(!hexingdoc_can_redo(doc));

  hexingdoc_destroy(doc);

  /* the save reached the file */
  CHECK(hexingdoc_load(path, &doc) == result_OK);
  CHECK(hexingdoc_byte(doc, 3) == 'Z');
  hexingdoc_destroy(doc);

  /* an empty file opens */
  CHECK(write_file(path, "", 0) == 0);
  CHECK(hexingdoc_load(path, &doc) == result_OK);
  CHECK(hexingdoc_length(doc) == 0);
  CHECK(hexingdoc_set(doc, 0, 1, 0) == result_OK);
  CHECK(!hexingdoc_modified(doc));
  hexingdoc_destroy(doc);
  doc = NULL;

  remove(path);

  return result_TEST_PASSED;
}
