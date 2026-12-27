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
#include "utils/rng.h"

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

/* A source node's output is its state: ints that the test holds. */
static result_t texturinggen_source_evaluate(void       *state,
                                             void *const inputs[],
                                             void      **output)
{
  NOT_USED(inputs);

  *output = state;
  return result_OK;
}

static void texturinggen_source_destroy(void *state)
{
  NOT_USED(state);
}

/* Evaluate a lone node of kind into out, its inputs fed from in[], where
 * NULL leaves one unlinked. */
static result_t texturinggen_filter(int        kind,
                                    const int *params,
                                    int *const in[nodegraph_MAX_INPUTS],
                                    int       *out)
{
  static const nodegraph_class_t values =
  {
    "Values", 0, { 0 }, TEXTURING_TYPE_VALUES, texturinggen_source_evaluate,
    texturinggen_source_destroy
  };
  static const nodegraph_class_t seed =
  {
    "Seed", 0, { 0 }, TEXTURING_TYPE_SEED, texturinggen_source_evaluate,
    texturinggen_source_destroy
  };

  result_t                 rc;
  texturing_ctx_t          ctx;
  nodegraph_t             *graph;
  nodegraph_node_t         node, source;
  const nodegraph_class_t *cls;
  int                      i;

  memset(&ctx, 0, sizeof(ctx));

  rc = nodegraph_create(NULL, &graph);
  if (rc != result_OK)
    return rc;

  rc = texturing_node_add(graph, &ctx, kind, params, 0, 0, &node);
  if (rc != result_OK)
    goto exit;

  cls = nodegraph_class(graph, node);
  for (i = 0; i < cls->ninputs; i++)
  {
    if (in[i] == NULL)
      continue;
    rc = nodegraph_add(graph,
                       cls->input_types[i] == TEXTURING_TYPE_SEED ? &seed
                                                                  : &values,
                       in[i], 0, 0, &source);
    if (rc == result_OK)
      rc = nodegraph_link(graph, source, node, i);
    if (rc != result_OK)
      goto exit;
  }

  rc = nodegraph_evaluate(graph);
  if (rc == result_OK)
    memcpy(out, texturing_node(graph, node)->out.values,
           TEXTURING_NPIXELS * sizeof(*out));

exit:
  nodegraph_destroy(graph);
  return rc;
}

/* A neutral Sawtooth Curve only clamps, and every shape stays in 0..255 and
 * reaches both halves of it, whatever the bias and gain. */
static result_t texturinggen_curve(int *in, int *out)
{
  static const int neutral[TEXTURING_NPARAMS] =
  {
    TEXTURING_CURVE_SAWTOOTH, 1, 0, 50, 50
  };

  result_t rc;
  int     *inputs[nodegraph_MAX_INPUTS] = { NULL };
  int      params[TEXTURING_NPARAMS];
  int      bend;
  int      i;
  int      low, high;

  for (i = 0; i < TEXTURING_NPIXELS; i++)
    in[i] = i % 1201 - 500; /* -500..700 */
  inputs[0] = in;

  rc = texturinggen_filter(TEXTURING_NODE_CURVE, neutral, inputs, out);
  if (rc != result_OK)
    return rc;
  for (i = 0; i < TEXTURING_NPIXELS; i++)
    if (out[i] != CLAMP(in[i], 0, 255))
    {
      printf("texturinggen: neutral Curve of %d gave %d\n", in[i], out[i]);
      return result_TEST_FAILED;
    }

  memcpy(params, neutral, sizeof(params));
  for (params[0] = 0; params[0] < TEXTURING_NCURVES; params[0]++)
    for (bend = 0; bend <= 100; bend += 25)
    {
      params[1] = 1 + bend * 15 / 100;
      params[2] = bend * 255 / 100;
      params[3] = 25 + bend / 2;
      params[4] = bend;
      rc = texturinggen_filter(TEXTURING_NODE_CURVE, params, inputs, out);
      if (rc != result_OK)
        return rc;

      low  = out[0];
      high = out[0];
      for (i = 1; i < TEXTURING_NPIXELS; i++)
      {
        low  = MIN(low, out[i]);
        high = MAX(high, out[i]);
      }
      if (low < 0 || low > 127 || high < 128 || high > 255)
      {
        printf("texturinggen: Curve shape %d, bend %d spans %d..%d\n",
               params[0], bend, low, high);
        return result_TEST_FAILED;
      }
    }

  return result_OK;
}

/* Fill tile with noise, 0..255, that does not repeat within it. */
static void texturinggen_noise(uint32_t seed, int *tile)
{
  int i;

  for (i = 0; i < TEXTURING_NPIXELS; i++)
    tile[i] = (int) (rng_hash32(seed, (uint32_t) i) & 255);
}

/* The index of the pixel (37, 201) on from pixel i, wrapped. */
static int texturinggen_moved(int i)
{
  int x, y;

  x = (i % TEXTURING_SIZE + 37) % TEXTURING_SIZE;
  y = (i / TEXTURING_SIZE + 201) % TEXTURING_SIZE;
  return y * TEXTURING_SIZE + x;
}

/* A node of kind treats every pixel alike, the tile's edges included: moving
 * both its values inputs, at 0 and other, moves its output to match.
 * tiles[0..3] are overwritten. */
static result_t texturinggen_wraps(int                             kind,
                                   const int                      *params,
                                   int                             other,
                                   int (*tiles)[TEXTURING_NPIXELS])
{
  result_t rc;
  int     *inputs[nodegraph_MAX_INPUTS] = { NULL };
  int      i;

  texturinggen_noise(SEED, tiles[0]);
  texturinggen_noise(SEED + 1, tiles[1]);
  inputs[0]     = tiles[0];
  inputs[other] = tiles[1];
  rc = texturinggen_filter(kind, params, inputs, tiles[2]);
  if (rc != result_OK)
    return rc;

  for (i = 0; i < TEXTURING_NPIXELS; i++)
    tiles[3][texturinggen_moved(i)] = tiles[0][i];
  memcpy(tiles[0], tiles[3], sizeof(tiles[0]));
  for (i = 0; i < TEXTURING_NPIXELS; i++)
    tiles[3][texturinggen_moved(i)] = tiles[1][i];
  memcpy(tiles[1], tiles[3], sizeof(tiles[1]));
  rc = texturinggen_filter(kind, params, inputs, tiles[3]);
  if (rc != result_OK)
    return rc;

  for (i = 0; i < TEXTURING_NPIXELS; i++)
    if (tiles[3][texturinggen_moved(i)] != tiles[2][i])
    {
      printf("texturinggen: %s does not wrap at pixel %d\n",
             texturing_node_names[kind], i);
      return result_TEST_FAILED;
    }

  return result_OK;
}

/* A Relief of no height is its base, opposite lights give opposite slopes
 * and it wraps. */
static result_t texturinggen_relief(int (*tiles)[TEXTURING_NPIXELS])
{
  static const int oblique[TEXTURING_NPARAMS] = { 250, 135, 40, 8 };

  result_t rc;
  int     *inputs[nodegraph_MAX_INPUTS] = { NULL };
  int      params[TEXTURING_NPARAMS]    = { 100, 0, 100, 3 };
  int      varies;
  int      i;

  texturinggen_noise(SEED, tiles[0]);
  inputs[1] = tiles[0];
  rc = texturinggen_filter(TEXTURING_NODE_RELIEF, params, inputs, tiles[1]);
  if (rc != result_OK)
    return rc;
  if (memcmp(tiles[0], tiles[1], sizeof(tiles[0])) != 0)
  {
    printf("texturinggen: flat Relief is not its base\n");
    return result_TEST_FAILED;
  }

  inputs[0] = tiles[0];
  inputs[1] = NULL;
  for (params[1] = 0; params[1] < 180; params[1] += 45)
  {
    rc = texturinggen_filter(TEXTURING_NODE_RELIEF, params, inputs, tiles[1]);
    if (rc != result_OK)
      return rc;
    params[1] += 180;
    rc = texturinggen_filter(TEXTURING_NODE_RELIEF, params, inputs, tiles[2]);
    params[1] -= 180;
    if (rc != result_OK)
      return rc;

    varies = 0;
    for (i = 0; i < TEXTURING_NPIXELS; i++)
    {
      varies |= tiles[1][i] != 128;
      if (tiles[1][i] - 128 != 128 - tiles[2][i])
        break;
    }
    if (i < TEXTURING_NPIXELS || !varies)
    {
      printf("texturinggen: Relief lit from %d is not opposite\n", params[1]);
      return result_TEST_FAILED;
    }
  }

  return texturinggen_wraps(TEXTURING_NODE_RELIEF, oblique, 1, tiles);
}

/* A Warp by nothing is its input, a flat input stays flat however pushed, a
 * flat displacement moves it by whole pixels one way only, and it wraps. */
static result_t texturinggen_warp(int (*tiles)[TEXTURING_NPIXELS])
{
  static const int still[TEXTURING_NPARAMS] =
  {
    0, 2, 4, TEXTURING_WARP_BOTH
  };
  static const int far[TEXTURING_NPARAMS] =
  {
    64, 5, 7, TEXTURING_WARP_BOTH
  };
  static const int across[TEXTURING_NPARAMS] =
  {
    64, 1, 1, TEXTURING_WARP_ACROSS
  };

  result_t rc;
  int     *inputs[nodegraph_MAX_INPUTS] = { NULL };
  int      seed;
  int      i, x, y;

  seed = 12345;
  texturinggen_noise(SEED, tiles[0]);
  inputs[0]                   = tiles[0];
  inputs[TEXTURING_WARP_SEED] = &seed;
  rc = texturinggen_filter(TEXTURING_NODE_WARP, still, inputs, tiles[1]);
  if (rc != result_OK)
    return rc;
  if (memcmp(tiles[0], tiles[1], sizeof(tiles[0])) != 0)
  {
    printf("texturinggen: Warp by nothing changed its input\n");
    return result_TEST_FAILED;
  }

  rc = texturinggen_filter(TEXTURING_NODE_WARP, far, inputs, tiles[1]);
  if (rc != result_OK)
    return rc;
  if (memcmp(tiles[0], tiles[1], sizeof(tiles[0])) == 0)
  {
    printf("texturinggen: Warp by its noise did nothing\n");
    return result_TEST_FAILED;
  }

  /* 192 is half way from 128 to 256, so half of the 64 pixels */
  for (i = 0; i < TEXTURING_NPIXELS; i++)
    tiles[2][i] = 192;
  inputs[TEXTURING_WARP_DISPLACEMENT] = tiles[2];
  rc = texturinggen_filter(TEXTURING_NODE_WARP, across, inputs, tiles[1]);
  if (rc != result_OK)
    return rc;
  for (y = 0; y < TEXTURING_SIZE; y++)
    for (x = 0; x < TEXTURING_SIZE; x++)
      if (tiles[1][y * TEXTURING_SIZE + x] !=
          tiles[0][y * TEXTURING_SIZE + (x + 32) % TEXTURING_SIZE])
      {
        printf("texturinggen: Warp across is wrong at (%d,%d)\n", x, y);
        return result_TEST_FAILED;
      }

  for (i = 0; i < TEXTURING_NPIXELS; i++)
    tiles[0][i] = -77;
  inputs[TEXTURING_WARP_DISPLACEMENT] = NULL;
  rc = texturinggen_filter(TEXTURING_NODE_WARP, far, inputs, tiles[1]);
  if (rc != result_OK)
    return rc;
  if (memcmp(tiles[0], tiles[1], sizeof(tiles[0])) != 0)
  {
    printf("texturinggen: Warp of a flat input is not flat\n");
    return result_TEST_FAILED;
  }

  return texturinggen_wraps(TEXTURING_NODE_WARP, far,
                            TEXTURING_WARP_DISPLACEMENT, tiles);
}

/* A muted node gives its input's own output, a copy of a node takes on its
 * settings, and only what the Output depends on counts as used. */
static result_t texturinggen_mute(void)
{
  static const int level[TEXTURING_NPARAMS] = { 90 };

  result_t         rc;
  texturing_ctx_t  ctx;
  nodegraph_t     *graph;
  nodegraph_node_t fill, tone, relief, copy, output;
  int              nunused;

  memset(&ctx, 0, sizeof(ctx));

  rc = nodegraph_create(NULL, &graph);
  if (rc != result_OK)
    return rc;

  rc = texturing_node_add(graph, &ctx, TEXTURING_NODE_FILL, level, 0, 0,
                          &fill);
  if (rc == result_OK)
    rc = texturing_node_add(graph, &ctx, TEXTURING_NODE_TONE, NULL, 0, 0,
                            &tone);
  if (rc == result_OK)
    rc = texturing_node_add(graph, &ctx, TEXTURING_NODE_RELIEF, NULL, 0, 0,
                            &relief);
  if (rc == result_OK)
    rc = texturing_node_add(graph, &ctx, TEXTURING_NODE_FILL, NULL, 0, 0,
                            &copy);
  if (rc == result_OK)
    rc = nodegraph_link(graph, fill, tone, 0);
  if (rc == result_OK)
    rc = nodegraph_link(graph, tone, relief, 0);
  if (rc == result_OK)
    rc = nodegraph_link(graph, fill, relief, 1);
  if (rc != result_OK)
    goto exit;

  /* a Tone passes its input; a Relief its base, not its height */
  texturing_node(graph, relief)->muted = 1;
  rc = nodegraph_evaluate(graph);
  if (rc != result_OK)
    goto exit;
  if (nodegraph_output(graph, relief) != nodegraph_output(graph, fill))
  {
    printf("texturinggen: muted Relief did not pass its base\n");
    rc = result_TEST_FAILED;
    goto exit;
  }

  texturing_node(graph, tone)->muted = 1;
  nodegraph_dirty(graph, tone);
  rc = nodegraph_evaluate(graph);
  if (rc != result_OK)
    goto exit;
  if (nodegraph_output(graph, tone) != nodegraph_output(graph, fill))
  {
    printf("texturinggen: muted Tone did not pass its input\n");
    rc = result_TEST_FAILED;
    goto exit;
  }

  /* with nothing to pass it reads as unlinked */
  (void) nodegraph_unlink(graph, tone, 0);
  rc = nodegraph_evaluate(graph);
  if (rc != result_OK)
    goto exit;
  if (nodegraph_output(graph, tone) != NULL ||
      texturing_can_mute(TEXTURING_NODE_FILL) ||
      texturing_can_mute(TEXTURING_NODE_COLOURISE) ||
      texturing_can_mute(TEXTURING_NODE_OUTPUT) ||
      !texturing_can_mute(TEXTURING_NODE_EFFECTS))
  {
    printf("texturinggen: wrong nodes can mute\n");
    rc = result_TEST_FAILED;
    goto exit;
  }

  texturing_node_copy(texturing_node(graph, copy),
                      texturing_node(graph, fill));
  if (texturing_node(graph, copy)->params[0] != level[0])
  {
    printf("texturinggen: copy has the wrong level\n");
    rc = result_TEST_FAILED;
    goto exit;
  }

  /* a chain is all used, until its Output is cut off */
  rc = texturing_chain(graph, &ctx, 1, TEXTURING_KIND_CLOUDS, NULL,
                       (const texturing_tone_t *)
                       texturing_defaults[TEXTURING_NODE_TONE], 0);
  if (rc != result_OK)
    goto exit;
  nunused = texturing_mark_used(graph);
  for (output = nodegraph_next(graph, nodegraph_NONE);
       texturing_node(graph, output)->kind != TEXTURING_NODE_OUTPUT;
       output = nodegraph_next(graph, output))
    ;
  (void) nodegraph_unlink(graph, output, 0);
  if (nunused != 0 || texturing_mark_used(graph) != 5 ||
      !texturing_node(graph, output)->used)
  {
    printf("texturinggen: wrong nodes are used\n");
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
  int                (*tiles)[TEXTURING_NPIXELS]; /* for the lone nodes */
  int                  k;

  got   = malloc(TEXTURING_NPIXELS * sizeof(*got));
  want  = malloc(TEXTURING_NPIXELS);
  tiles = malloc(4 * sizeof(*tiles));
  if (got == NULL || want == NULL || tiles == NULL)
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
  if (rc == result_OK)
    rc = texturinggen_curve(tiles[0], tiles[1]);
  if (rc == result_OK)
    rc = texturinggen_relief(tiles);
  if (rc == result_OK)
    rc = texturinggen_warp(tiles);
  if (rc == result_OK)
    rc = texturinggen_mute();

exit:
  free(tiles);
  free(want);
  free(got);

  return rc == result_OK ? result_TEST_PASSED : rc;
}
