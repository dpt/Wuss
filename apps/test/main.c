/* main.c -- WussTest: runs the Wuss test suite */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#ifdef _MSC_VER
#include <crtdbg.h>
#endif

#ifdef FORTIFY
#include "fortify/fortify.h"
#endif

#include "base/result.h"
#include "base/utils.h"

#include "wuss/test/all-tests.h"

/* ----------------------------------------------------------------------- */

typedef struct test
{
  const char *name;
  testfn_t   *test;
}
test_t;

/* ----------------------------------------------------------------------- */

static const test_t tests[] =
{
  { "choices",       choices_test       },
  { "filing",        filing_test        },
  { "flowingsim",    flowingsim_test    },
  { "framingarrange", framingarrange_test },
  { "framingframe",  framingframe_test  },
  { "framinghistory", framinghistory_test },
  { "gridview-bench", gridview_bench_test },
  { "hexingdoc",     hexingdoc_test     },
  { "letteringface", letteringface_test },
  { "paintingdoc",   paintingdoc_test   },
  { "textstyle",     textstyle_test     },
  { "texturinggen",  texturinggen_test  },
  { "wuss",       wuss_test       },
  { "wuss-api",   wuss_api_test   },
  { "wuss-menu",  wuss_menu_test  },
  { "wuss-pointer", wuss_pointer_test },
  { "wuss-pointer-bounds", wuss_pointer_bounds_test },
  { "wuss-hourglass", wuss_hourglass_test },
  { "wuss-message", wuss_message_test },
  { "wuss-drag", wuss_drag_test },
  { "wuss-autoscroll", wuss_autoscroll_test },
  { "wuss-task", wuss_task_test },
  { "wuss-content", wuss_content_test },
  { "wuss-stack", wuss_stack_test },
  { "wuss-toolbar", wuss_toolbar_test },
  { "wuss-pane", wuss_pane_test },
  { "wuss-lifecycle", wuss_lifecycle_test },
  { "wuss-invalidate", wuss_invalidate_test },
  { "wuss-placement", wuss_placement_test },
  { "wuss-focus", wuss_focus_test },
  { "wuss-hidden", wuss_hidden_test },
  { "wuss-move", wuss_move_test },
  { "wuss-resize", wuss_resize_test },
  { "wuss-scroll", wuss_scroll_test },
  { "wuss-toggle", wuss_toggle_test },
  { "wuss-furniture", wuss_furniture_test },
  { "wuss-toolsprites", wuss_toolsprites_test },
  { "wuss-iconpool", wuss_iconpool_test },
  { "wuss-icon", wuss_icon_test },
  { "wuss-icon-draw", wuss_icon_draw_test },
  { "wuss-writable", wuss_writable_test },
  { "wuss-slider", wuss_slider_test },
  { "wuss-hover", wuss_hover_test },
  { "wuss-click", wuss_click_test },
  { "wuss-set-text", wuss_set_text_test },
  { "wuss-iconbar", wuss_iconbar_test },
  { "wuss-menu-desc", wuss_menu_desc_test },
  { "wuss-gadget", wuss_gadget_test },
  { "wuss-component", wuss_component_test },
  { "wuss-dcs", dcs_test },
  { "wuss-scaleview", scaleview_test },
  { "wuss-error", error_test },
  { "wuss-info", info_test },
  { "wuss-colourpicker", colourpicker_test },
  { "wuss-colourramp", colourramp_test },
};

static const int ntests = NELEMS(tests);

/* ----------------------------------------------------------------------- */

static int runtest(const char *resources, const test_t *t)
{
  clock_t  start, end;
  result_t rc;
  double   elapsed;

  printf(">>\n" ">> Begin %s tests\n" ">>\n", t->name);

  start = clock();
  rc = t->test(resources);
  end = clock();

#ifdef FORTIFY
  Fortify_CheckAllMemory();
#endif

  if (rc != result_TEST_PASSED)
  {
    printf("** ****************\n");
    printf("** * TEST FAILING *\n");
    printf("** ****************\n");
  }

  elapsed = (double)(end - start) / CLOCKS_PER_SEC;
  printf("<<\n" "<< %s tests complete in %.4fs.\n" "<<\n" "\n", t->name, elapsed);

  return rc;
}

int main(int argc, char *argv[])
{
  const char *resources = NULL;
  int         testargvidx[100];
  int         nargs;
  int         nrun;
  int         nfailures;
  clock_t     start, end;
  int         i;
  double      elapsed;
  int         npassed;

#ifdef _MSC_VER
  /* Route assert()/runtime-check failures to stderr instead of a blocking
   * dialog box, so a CI run reports the failure instead of hanging or
   * exiting silently. */
  _CrtSetReportMode(_CRT_ASSERT, _CRTDBG_MODE_FILE);
  _CrtSetReportFile(_CRT_ASSERT, _CRTDBG_FILE_STDERR);
  _CrtSetReportMode(_CRT_ERROR, _CRTDBG_MODE_FILE);
  _CrtSetReportFile(_CRT_ERROR, _CRTDBG_FILE_STDERR);
#endif

  /* Line-buffer stdout so output up to the point of a crash is still
   * flushed, even when redirected (Windows fully-buffers by default). */
  setvbuf(stdout, NULL, _IOLBF, BUFSIZ);

#ifdef FORTIFY
  Fortify_EnterScope();
#endif

  nrun      = 0;
  nfailures = 0;

  start = clock();

  nargs = 0;
  for (i = 1; i < argc; i++)
    if (strcmp(argv[i], "-resources") == 0)
      resources = argv[++i];
    else
      testargvidx[nargs++] = i;

  if (resources == NULL)
  {
    fprintf(stderr, "Error: No resources path was specified\n");
    goto cleanup;
  }

  if (nargs == 0)
  {
    /* run all tests */

    printf("++ Running all tests.\n");

    for (i = 0; i < ntests; i++)
    {
      nrun++;
      if (runtest(resources, &tests[i]) != result_TEST_PASSED)
        nfailures++;
    }
  }
  else
  {
    /* run the specified tests only */

    for (i = 0; i < nargs; i++)
    {
      int j;

      printf("++ Running specified tests only.\n");

      for (j = 0; j < ntests; j++)
        if (strcmp(tests[j].name, argv[testargvidx[i]]) == 0)
          break;

      if (j == ntests)
      {
        printf("** Unknown test '%s'.\n", argv[testargvidx[i]]);
      }
      else
      {
        nrun++;
        if (runtest(resources, &tests[j]) != result_TEST_PASSED)
          nfailures++;
      }
    }
  }

  end = clock();

  elapsed = (double)(end - start) / CLOCKS_PER_SEC;
  npassed = nrun - nfailures;
  printf("++ Tests completed in %.4fs: %d of %d tests passed.\n",
         elapsed,
         npassed,
         nrun);

cleanup:
#ifdef FORTIFY
  Fortify_LeaveScope();
  Fortify_OutputStatistics();
#endif

  exit(nfailures == 0 ? EXIT_SUCCESS : EXIT_FAILURE);
}
