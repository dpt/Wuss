/* wuss/test/texturing-gen-test.c -- texture node graph tests */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef FORTIFY
#include "fortify/fortify.h"
#endif

#include "base/result.h"
#include "base/utils.h"
#include "datastruct/nodegraph.h"
#include "framebuf/colour.h"
#include "io/path.h"

#include "../../../apps/wuss/tasks/texturing/texturing-gen.h"

#include "wuss/test/all-tests.h"

/* ----------------------------------------------------------------------- */

#define SEED 0x9E3779B9u

/* The scheme every test colours by. */
#define SCHEME 0

/* Return the first pixel of got that differs from want's values coloured by
 * SCHEME, or -1 if none. */
static int texturinggen_differs(const pixelfmt_rgba8888_t *got,
                                const unsigned char       *want)
{
  colour_t palette[256];
  int      i;

  texturing_palette(SCHEME, palette);
  for (i = 0; i < TEXTURING_NPIXELS; i++)
    if (got[i] != palette[want[i]].primary)
      return i;

  return -1;
}

/* Build a chain of kind, evaluate it into got and compare it with the
 * reference generator's want. */
static result_t texturinggen_check(const char             *what,
                                   pixelfmt_rgba8888_t    *got,
                                   unsigned char          *want,
                                   int                     kind,
                                   const int              *params,
                                   const texturing_tone_t *tone)
{
  result_t        rc;
  texturing_ctx_t ctx;
  nodegraph_t    *graph;

  memset(&ctx, 0, sizeof(ctx));
  ctx.pixels = got;

  rc = nodegraph_create(NULL, &graph);
  if (rc != result_OK)
    return rc;

  memset(got, 0xAA, TEXTURING_NPIXELS * sizeof(*got));
  rc = texturing_chain(graph, &ctx, SEED, kind, params, tone, SCHEME);
  if (rc == result_OK)
    rc = nodegraph_evaluate(graph);
  nodegraph_destroy(graph);
  if (rc != result_OK)
    return rc;

  rc = texturing_reference(SEED, kind, params, tone, want);
  if (rc != result_OK)
    return rc;

  if (texturinggen_differs(got, want) >= 0)
  {
    printf("texturinggen: %s: graph differs from reference\n", what);
    return result_TEST_FAILED;
  }

  return result_OK;
}

/* An Output fed by a Colourise of a Fill of level, or of nothing when level
 * is NULL, through an Effects node with no hook, gives flat want. */
static result_t texturinggen_flat(pixelfmt_rgba8888_t *got,
                                  unsigned char       *want,
                                  const int           *level,
                                  int                  value)
{
  result_t         rc;
  texturing_ctx_t  ctx;
  nodegraph_t     *graph;
  nodegraph_node_t out, fx, cz, fill;
  int              i;

  memset(&ctx, 0, sizeof(ctx));
  ctx.pixels = got;

  rc = nodegraph_create(NULL, &graph);
  if (rc != result_OK)
    return rc;

  memset(got, 0, TEXTURING_NPIXELS * sizeof(*got));
  rc = texturing_node_add(graph, &ctx, TEXTURING_NODE_OUTPUT, NULL, 0, 0,
                          &out);
  if (rc == result_OK)
    rc = texturing_node_add(graph, &ctx, TEXTURING_NODE_EFFECTS, NULL, 0, 0,
                            &fx);
  if (rc == result_OK)
    rc = texturing_node_add(graph, &ctx, TEXTURING_NODE_COLOURISE, NULL, 0,
                            0, &cz);
  if (rc == result_OK)
    rc = nodegraph_link(graph, cz, fx, 0);
  if (rc == result_OK)
    rc = nodegraph_link(graph, fx, out, 0);
  if (rc == result_OK && level != NULL)
  {
    rc = texturing_node_add(graph, &ctx, TEXTURING_NODE_FILL, level, 0, 0,
                            &fill);
    if (rc == result_OK)
      rc = nodegraph_link(graph, fill, cz, 0);
  }
  if (rc == result_OK)
    rc = nodegraph_evaluate(graph);
  nodegraph_destroy(graph);
  if (rc != result_OK)
    return rc;

  memset(want, value, TEXTURING_NPIXELS);
  i = texturinggen_differs(got, want);
  if (i >= 0)
  {
    printf("texturinggen: flat Output: pixel %d is not value %d\n", i,
           value);
    return result_TEST_FAILED;
  }

  return result_OK;
}

/* A Picture feeding an Output gives grey until a load, which a missing file
 * fails and a real one fills, opaque, into the Output. */
static result_t texturinggen_picture(pixelfmt_rgba8888_t *got,
                                     const char          *resources)
{
  result_t          rc;
  texturing_ctx_t   ctx;
  nodegraph_t      *graph;
  nodegraph_node_t  out, pic;
  texturing_node_t *n;
  int               i;

  memset(&ctx, 0, sizeof(ctx));
  ctx.pixels = got;

  rc = nodegraph_create(NULL, &graph);
  if (rc != result_OK)
    return rc;

  rc = texturing_node_add(graph, &ctx, TEXTURING_NODE_OUTPUT, NULL, 0, 0,
                          &out);
  if (rc == result_OK)
    rc = texturing_node_add(graph, &ctx, TEXTURING_NODE_PICTURE, NULL, 0, 0,
                            &pic);
  if (rc == result_OK)
    rc = nodegraph_link(graph, pic, out, 0);
  if (rc == result_OK)
    rc = nodegraph_evaluate(graph);
  if (rc != result_OK)
    goto exit;

  n = texturing_node(graph, pic);
  if (got[0] != colour_rgb(128, 128, 128).primary ||
      texturing_picture_load(n, "no-such-picture.png") == result_OK ||
      n->params[0] != 0)
  {
    printf("texturinggen: unloaded Picture is not grey\n");
    rc = result_TEST_FAILED;
    goto exit;
  }

  rc = texturing_picture_load(n, pathf("%s/resources/bmfonts/Tiny/Regular.png",
                                       resources));
  if (rc != result_OK)
    goto exit;
  nodegraph_dirty(graph, pic);
  rc = nodegraph_evaluate(graph);
  if (rc != result_OK)
    goto exit;

  for (i = 0; i < TEXTURING_NPIXELS; i++)
    if (got[i] != n->out.image[i] || PIXELFMT_xxxA8888(got[i]) != 255)
    {
      printf("texturinggen: loaded Picture: pixel %d is wrong\n", i);
      rc = result_TEST_FAILED;
      goto exit;
    }

exit:
  nodegraph_destroy(graph);
  return rc;
}

/* A Maths node of Fills 200 and 100 gives each operation's value, and with
 * B unlinked reads it as 128. */
static result_t texturinggen_maths(void)
{
  static const int a_level[TEXTURING_NPARAMS] = { 200 };
  static const int b_level[TEXTURING_NPARAMS] = { 100 };
  static const int want[TEXTURING_NMATHS] =
  {
    300, 100, 78, 222, 100, 100, 200 /* add .. max */
  };

  result_t          rc;
  texturing_ctx_t   ctx;
  nodegraph_t      *graph;
  nodegraph_node_t  a, b, m;
  texturing_node_t *n;
  int               op;

  memset(&ctx, 0, sizeof(ctx));

  rc = nodegraph_create(NULL, &graph);
  if (rc != result_OK)
    return rc;

  rc = texturing_node_add(graph, &ctx, TEXTURING_NODE_FILL, a_level, 0, 0,
                          &a);
  if (rc == result_OK)
    rc = texturing_node_add(graph, &ctx, TEXTURING_NODE_FILL, b_level, 0, 0,
                            &b);
  if (rc == result_OK)
    rc = texturing_node_add(graph, &ctx, TEXTURING_NODE_MATHS, NULL, 0, 0,
                            &m);
  if (rc == result_OK)
    rc = nodegraph_link(graph, a, m, 0);
  if (rc == result_OK)
    rc = nodegraph_link(graph, b, m, 1);
  if (rc != result_OK)
    goto exit;

  n = texturing_node(graph, m);
  for (op = 0; op < TEXTURING_NMATHS; op++)
  {
    n->params[0] = op;
    nodegraph_dirty(graph, m);
    rc = nodegraph_evaluate(graph);
    if (rc != result_OK)
      goto exit;
    if (n->out.values[0] != want[op] ||
        n->out.values[TEXTURING_NPIXELS - 1] != want[op])
    {
      printf("texturinggen: Maths %d gave %d, not %d\n", op,
             n->out.values[0], want[op]);
      rc = result_TEST_FAILED;
      goto exit;
    }
  }

  n->params[0] = TEXTURING_MATHS_SUBTRACT;
  rc = nodegraph_unlink(graph, m, 1);
  if (rc == result_OK)
    rc = nodegraph_evaluate(graph);
  if (rc == result_OK && n->out.values[0] != 200 - 128)
  {
    printf("texturinggen: Maths unlinked B gave %d\n", n->out.values[0]);
    rc = result_TEST_FAILED;
  }

exit:
  nodegraph_destroy(graph);
  return rc;
}

static const int fill_low[TEXTURING_NPARAMS]  = { 40 };
static const int fill_high[TEXTURING_NPARAMS] = { 300 };

/* A Ramp starts as Sky's palette, and a Fill of 300 colourised by it gives
 * its last stop's colour, which follows the stops as they change. */
static result_t texturinggen_ramp(pixelfmt_rgba8888_t *got)
{
  result_t          rc;
  texturing_ctx_t   ctx;
  nodegraph_t      *graph;
  nodegraph_node_t  fill, ramp, col, out;
  texturing_node_t *n;
  colour_t          sky[256];
  int               i;

  memset(&ctx, 0, sizeof(ctx));
  ctx.pixels = got;

  rc = nodegraph_create(NULL, &graph);
  if (rc != result_OK)
    return rc;

  rc = texturing_node_add(graph, &ctx, TEXTURING_NODE_FILL, fill_high, 0, 0,
                          &fill);
  if (rc == result_OK)
    rc = texturing_node_add(graph, &ctx, TEXTURING_NODE_RAMP, NULL, 0, 0,
                            &ramp);
  if (rc == result_OK)
    rc = texturing_node_add(graph, &ctx, TEXTURING_NODE_COLOURISE, NULL, 0,
                            0, &col);
  if (rc == result_OK)
    rc = texturing_node_add(graph, &ctx, TEXTURING_NODE_OUTPUT, NULL, 0, 0,
                            &out);
  if (rc == result_OK)
    rc = nodegraph_link(graph, fill, col, 0);
  if (rc == result_OK)
    rc = nodegraph_link(graph, ramp, col, TEXTURING_COLOURISE_SCHEME);
  if (rc == result_OK)
    rc = nodegraph_link(graph, col, out, 0);
  if (rc == result_OK)
    rc = nodegraph_evaluate(graph);
  if (rc != result_OK)
    goto exit;

  n = texturing_node(graph, ramp);
  texturing_palette(TEXTURING_SCHEME_SKY, sky);
  for (i = 0; i < 256; i++)
    if (n->out.palette[i].primary != sky[i].primary)
    {
      printf("texturinggen: new Ramp differs from Sky at %d\n", i);
      rc = result_TEST_FAILED;
      goto exit;
    }
  if (got[0] != sky[255].primary)
  {
    printf("texturinggen: Ramp colourised wrongly\n");
    rc = result_TEST_FAILED;
    goto exit;
  }

  n->nstops          = 2;
  n->stops[1].colour = colour_rgb(0x00, 0x00, 0xFF);
  nodegraph_dirty(graph, ramp);
  rc = nodegraph_evaluate(graph);
  if (rc == result_OK && got[0] != colour_rgb(0x00, 0x00, 0xFF).primary)
  {
    printf("texturinggen: changed Ramp did not reach the Output\n");
    rc = result_TEST_FAILED;
  }

exit:
  nodegraph_destroy(graph);
  return rc;
}

result_t texturinggen_test(const char *resources)
{
  result_t             rc;
  pixelfmt_rgba8888_t *got;
  unsigned char       *want;
  int                  k;

  got  = malloc(TEXTURING_NPIXELS * sizeof(*got));
  want = malloc(TEXTURING_NPIXELS);
  if (got == NULL || want == NULL)
  {
    rc = result_OOM;
    goto exit;
  }

  for (k = 0; k < TEXTURING_NKINDS; k++)
  {
    rc = texturinggen_check(texturing_node_names[k], got, want, k,
                            texturing_defaults[k],
                            (const texturing_tone_t *)
                            texturing_defaults[TEXTURING_NODE_TONE]);
    if (rc != result_OK)
      goto exit;
  }

  for (k = 0; k < texturing_npresets; k++)
  {
    rc = texturinggen_check(texturing_presets[k].name, got, want,
                            texturing_presets[k].kind,
                            texturing_presets[k].params,
                            &texturing_presets[k].tone);
    if (rc != result_OK)
      goto exit;
  }

  rc = texturinggen_flat(got, want, NULL, 128);
  if (rc == result_OK)
    rc = texturinggen_flat(got, want, fill_low, 40);
  if (rc == result_OK)
    rc = texturinggen_flat(got, want, fill_high, 255); /* clamped */
  if (rc == result_OK)
    rc = texturinggen_picture(got, resources);
  if (rc == result_OK)
    rc = texturinggen_maths();
  if (rc == result_OK)
    rc = texturinggen_ramp(got);

exit:
  free(want);
  free(got);

  return rc == result_OK ? result_TEST_PASSED : rc;
}
