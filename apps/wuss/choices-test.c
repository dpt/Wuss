/* choices-test.c -- choices file parse and format tests */

#include <stdio.h>
#include <string.h>

#include "base/result.h"
#include "base/utils.h"

#include "wuss/test/all-tests.h"

#ifdef WUSS_APP

/* the parser and formatter are static: test them in place, with no file */
#include "choices.c"

/* tasks.c is not linked here; choices.c reads only g_tasks.wuss, when a save
 * fails */
struct wuss_app_tasks g_tasks;

/* ----------------------------------------------------------------------- */

static const choices_key_t *choices_test_key(const char *key)
{
  int i;

  for (i = 0; i < (int) NELEMS(choices_keys); i++)
    if (strcmp(choices_keys[i].key, key) == 0)
      return &choices_keys[i];

  return NULL;
}

static int choices_test_differ_count(void)
{
  int n;
  int i;

  n = 0;
  for (i = 0; i < (int) NELEMS(choices_keys); i++)
    if (choices_differs(&choices_keys[i]))
      n++;

  return n;
}

result_t choices_test(const char *resources)
{
  static const struct
  {
    const char *key;
    const char *value;
  }
  bad[] =
  {
    { "display.width",       "127"   }, /* below the range */
    { "display.width",       "8193"  }, /* above it */
    { "display.width",       "640x"  }, /* trailing junk */
    { "display.width",       ""      },
    { "display.depth",       "3"     }, /* not a depth */
    { "display.fullscreen",  "true"  }, /* only yes or no */
    { "desktop.backdrop_fg", "-2"    },
    { "desktop.theme",       "0123456789012345678901234567890123" }, /* too
                                                         * long for theme */
    { "no.such.key",         "1"     }
  };

  char                 buf[128];
  choices_t            parsed;
  int                  i;
  const choices_key_t *k;

  NOT_USED(resources);

  printf("test: good values parse into their members\n");

  g_choices = choices_defaults;
  if (choices_pair("display.width", "1024", 1, NULL) != result_OK ||
      choices_pair("display.depth", "grey", 2, NULL) != result_OK ||
      choices_pair("display.fullscreen", "yes", 3, NULL) != result_OK ||
      choices_pair("desktop.backdrop_fg", "-1", 4, NULL) != result_OK ||
      choices_pair("desktop.theme", "RISC-OS", 5, NULL) != result_OK)
    goto Failure;
  if (g_choices.res_width != 1024 ||
      g_choices.depth != app_DEPTH_GREY256 ||
      (g_choices.flags & choices_FLAG_FULLSCREEN) == 0 ||
      g_choices.backdrop_fg != -1 ||
      strcmp(g_choices.theme, "RISC-OS") != 0)
    goto Failure;

  printf("test: bad values and unknown keys are skipped and change "
         "nothing\n");

  g_choices = choices_defaults;
  for (i = 0; i < (int) NELEMS(bad); i++)
    if (choices_pair(bad[i].key, bad[i].value, i + 1, NULL) != result_OK)
      goto Failure;
  if (choices_test_differ_count() != 0)
    goto Failure;

  printf("test: only changed members differ from the defaults\n");

  g_choices = choices_defaults;
  g_choices.flags &= ~choices_FLAG_SNAP_EDGES;
  if (choices_test_differ_count() != 1 ||
      !choices_differs(choices_test_key("windows.snap_edges")))
    goto Failure;

  printf("test: each key's formatted value parses back to itself\n");

  g_choices = choices_defaults;
  g_choices.depth = app_DEPTH_GREY256;
  g_choices.flags |= choices_FLAG_CRT;
  strcpy(g_choices.font, "Homerton Medium");
  parsed = choices_defaults;
  for (i = 0; i < (int) NELEMS(choices_keys); i++)
  {
    k = &choices_keys[i];
    choices_format(k, (const char *) &g_choices + k->offset, buf,
                   sizeof(buf));
    if (!choices_parse(k, buf, (char *) &parsed + k->offset))
      goto Failure;
  }
  g_choices = parsed;
  if (choices_test_differ_count() != 3)
    goto Failure;

  g_choices = choices_defaults;

  return result_TEST_PASSED;

Failure:
  printf("choices_test: failed\n");
  g_choices = choices_defaults;

  return result_TEST_FAILED;
}

#else

result_t choices_test(const char *resources)
{
  NOT_USED(resources);
  return result_TEST_PASSED;
}

#endif
