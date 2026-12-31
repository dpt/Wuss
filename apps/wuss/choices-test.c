/* choices-test.c -- choices file parse, format, save and load tests */

#include <stdio.h>
#include <string.h>

#include "base/result.h"
#include "base/utils.h"

#include "wuss/test/all-tests.h"

#ifdef WUSS_APP

#include "io/fileops.h"
#include "io/path.h"

#define CHOICES_TEST_ROOT "wuss-choices-test-root"

/* Stands in for path_user_config in choices.c, so that no test can touch the
 * user's own choices file. NULL for no config directory. */
static const char *choices_test_dir = CHOICES_TEST_ROOT;

static int choices_test_user_config(const char *app, char *out, size_t cap)
{
  int n;

  NOT_USED(app);

  if (choices_test_dir == NULL)
    return 0;

  n = snprintf(out, cap, "%s", choices_test_dir);
  return n >= 0 && (size_t) n < cap;
}

#define path_user_config choices_test_user_config

/* the parser and formatter are static: test them in place */
#include "choices.c"

#undef path_user_config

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

/* Set every member of g_choices to a value other than its default. Strings
 * are as long as their members allow. */
static void choices_test_change_all(void)
{
  int                  i;
  const choices_key_t *k;
  char                *p;

  g_choices = choices_defaults;
  for (i = 0; i < (int) NELEMS(choices_keys); i++)
  {
    k = &choices_keys[i];
    p = (char *) &g_choices + k->offset;
    switch (k->kind)
    {
    case CHOICES_BOOL:
      *(unsigned int *) p ^= k->bit;
      break;

    case CHOICES_INT:
      *(int *) p = (*(int *) p != k->max) ? k->max : k->min;
      break;

    case CHOICES_DEPTH:
      *(int *) p = app_DEPTH_GREY256;
      break;

    case CHOICES_STRING:
      memset(p, 'x', k->size - 1);
      p[1]           = ' '; /* a space, '=' and '#' must all survive */
      p[2]           = '=';
      p[3]           = '#';
      p[k->size - 1] = '\0';
      break;
    }
  }
}

/* Save, load and reset through a real file in CHOICES_TEST_ROOT, which the
 * caller makes and deletes. */
static result_t choices_test_file(void)
{
  static const int nkeys = (int) NELEMS(choices_keys);

  choices_t            saved;
  char                 path[DPTLIB_MAXPATH];
  char                 want[128];
  char                 got[128];
  int                  i;
  const choices_key_t *k;

  printf("test: a missing file loads the defaults\n");

  choices_test_change_all();
  choices_load(true);
  if (choices_test_differ_count() != 0 || choices_path() == NULL)
    return result_TEST_FAILED;
  strcpy(path, choices_path());

  printf("test: every key survives a save and a load\n");

  choices_test_change_all();
  if (choices_test_differ_count() != nkeys)
    return result_TEST_FAILED;
  saved = g_choices;
  if (choices_save() != result_OK)
    return result_TEST_FAILED;
  choices_load(true);
  for (i = 0; i < nkeys; i++)
  {
    k = &choices_keys[i];
    choices_format(k, (const char *) &saved + k->offset, want, sizeof(want));
    choices_format(k, (const char *) &g_choices + k->offset, got,
                   sizeof(got));
    if (strcmp(want, got) != 0)
    {
      printf("%s: saved \"%s\", loaded \"%s\"\n", k->key, want, got);
      return result_TEST_FAILED;
    }
  }

  printf("test: a member put back to its default leaves the file\n");

  g_choices           = choices_defaults;
  g_choices.res_width = 1024;
  if (choices_save() != result_OK)
    return result_TEST_FAILED;
  choices_load(true);
  if (choices_test_differ_count() != 1 || g_choices.res_width != 1024)
    return result_TEST_FAILED;

  printf("test: without use_file, save and reset leave the file alone\n");

  choices_load(false);
  if (choices_test_differ_count() != 0 || choices_file_path("Pins") != NULL)
    return result_TEST_FAILED;
  g_choices.res_width = 800;
  if (choices_save() != result_OK)
    return result_TEST_FAILED;
  choices_reset();
  choices_load(true);
  if (choices_test_differ_count() != 1 || g_choices.res_width != 1024)
    return result_TEST_FAILED;

  printf("test: reset deletes the file and restores the defaults\n");

  choices_reset();
  if (choices_test_differ_count() != 0 || path_exists(path))
    return result_TEST_FAILED;

  printf("test: a save with no config directory reports an error\n");

  choices_test_dir = NULL;
  if (choices_save() == result_OK)
    return result_TEST_FAILED;

  return result_TEST_PASSED;
}

result_t choices_test(const char *resources)
{
  result_t rc;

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

  (void) fileops_delete(CHOICES_TEST_ROOT); /* left by a run that died */
  if (fileops_mkdir(CHOICES_TEST_ROOT) != result_OK)
    goto Failure;
  rc = choices_test_file();
  choices_test_dir = CHOICES_TEST_ROOT;
  choices_load(false);
  (void) fileops_delete(CHOICES_TEST_ROOT);
  if (rc != result_TEST_PASSED)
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
