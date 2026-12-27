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

#include "../../../apps/wuss/tasks/texturing/texturing-file.h"
#include "../../../apps/wuss/tasks/texturing/texturing-gen.h"

#include "wuss/wuss.h"
#include "wuss/test/all-tests.h"
#include "test/tmpdir.h"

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
    300, 100, 78, 222, 100, 100, 200, /* add .. max */
    150, 44, 188, 157, 255, 115       /* average .. burn */
  };
  /* operation, A, B, result: the ends, and values out of range */
  static const int ends[][4] =
  {
    { TEXTURING_MATHS_ADD_WRAP,   -10,    0, 246 },
    { TEXTURING_MATHS_OVERLAY,    100,  200, 157 },
    { TEXTURING_MATHS_OVERLAY,    -50,  300,   0 },
    { TEXTURING_MATHS_OVERLAY,    300,  -50, 255 },
    { TEXTURING_MATHS_HARD_LIGHT, 300,  -50,   0 },
    { TEXTURING_MATHS_DODGE,       50,  100,  82 },
    { TEXTURING_MATHS_DODGE,       90,    0,  90 },
    { TEXTURING_MATHS_DODGE,        0,  255,   0 },
    { TEXTURING_MATHS_DODGE,        1,  300, 255 },
    { TEXTURING_MATHS_BURN,        90,  255,  90 },
    { TEXTURING_MATHS_BURN,       255,    0, 255 },
    { TEXTURING_MATHS_BURN,       254,  -50,   0 }
  };

  result_t          rc;
  texturing_ctx_t   ctx;
  nodegraph_t      *graph;
  nodegraph_node_t  a, b, m;
  texturing_node_t *n;
  int               op;
  int               i;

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

  for (i = 0; i < (int) NELEMS(ends); i++)
  {
    n->params[0]                        = ends[i][0];
    texturing_node(graph, a)->params[0] = ends[i][1];
    texturing_node(graph, b)->params[0] = ends[i][2];
    texturing_dirty_all(graph);
    rc = nodegraph_evaluate(graph);
    if (rc != result_OK)
      goto exit;
    if (n->out.values[0] != ends[i][3])
    {
      printf("texturinggen: Maths %d of %d and %d gave %d, not %d\n",
             ends[i][0], ends[i][1], ends[i][2], n->out.values[0],
             ends[i][3]);
      rc = result_TEST_FAILED;
      goto exit;
    }
  }
  texturing_node(graph, a)->params[0] = a_level[0];
  texturing_dirty_all(graph);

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
  static const nodegraph_class_t image =
  {
    "Image", 0, { 0 }, TEXTURING_TYPE_IMAGE, texturinggen_source_evaluate,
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
                       cls->input_types[i] == TEXTURING_TYPE_SEED    ? &seed
                       : cls->input_types[i] == TEXTURING_TYPE_IMAGE ? &image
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

/* Normals of nothing or of a flat tile face straight out. A pyramid's four
 * sides face right, left, up and down, at 45 degrees where it rises 16 values
 * a pixel. Swap green turns up and down about, every normal of noise is one
 * unit long and it wraps. */
static result_t texturinggen_normals(int (*tiles)[TEXTURING_NPIXELS])
{
  /* a point on each side of the pyramid, and its normal */
  static const struct
  {
    int x, y;
    int r, g, b;
  }
  sides[] =
  {
    { 136, 128, 218, 128, 218 },
    { 120, 128,  38, 128, 218 },
    { 128, 120, 128, 218, 218 },
    { 128, 136, 128,  38, 218 },
    {  10,  10, 128, 128, 255 }
  };

  result_t     rc;
  int         *inputs[nodegraph_MAX_INPUTS] = { NULL };
  int          params[TEXTURING_NPARAMS]    = { 100, 0 };
  int          i, x, y, g;
  unsigned int want;
  int          red, green, blue, length;

  rc = texturinggen_filter(TEXTURING_NODE_NORMALS, params, inputs, tiles[1]);
  if (rc != result_OK)
    return rc;
  for (i = 0; i < TEXTURING_NPIXELS; i++)
    if ((unsigned int) tiles[1][i] != colour_rgb(128, 128, 255).primary)
    {
      printf("texturinggen: Normals of nothing are not flat\n");
      return result_TEST_FAILED;
    }

  for (i = 0; i < TEXTURING_NPIXELS; i++)
  {
    x           = abs(i % TEXTURING_SIZE - 128);
    y           = abs(i / TEXTURING_SIZE - 128);
    tiles[0][i] = MAX(255 - 16 * MAX(x, y), 0);
  }
  inputs[0] = tiles[0];
  for (params[1] = 0; params[1] < 2; params[1]++)
  {
    rc = texturinggen_filter(TEXTURING_NODE_NORMALS, params, inputs, tiles[1]);
    if (rc != result_OK)
      return rc;
    for (i = 0; i < (int) NELEMS(sides); i++)
    {
      g    = params[1] ? 256 - sides[i].g : sides[i].g;
      want = colour_rgb(sides[i].r, g, sides[i].b).primary;
      x    = tiles[1][sides[i].y * TEXTURING_SIZE + sides[i].x];
      if ((unsigned int) x != want)
      {
        printf("texturinggen: Normals side %d, swap %d: %08X not %08X\n", i,
               params[1], (unsigned int) x, want);
        return result_TEST_FAILED;
      }
    }
  }

  params[0] = 400;
  params[1] = 0;
  texturinggen_noise(SEED, tiles[0]);
  rc = texturinggen_filter(TEXTURING_NODE_NORMALS, params, inputs, tiles[1]);
  if (rc != result_OK)
    return rc;
  for (i = 0; i < TEXTURING_NPIXELS; i++)
  {
    red    = (tiles[1][i] & 255) - 128;
    green  = (tiles[1][i] >> 8 & 255) - 128;
    blue   = (tiles[1][i] >> 16 & 255) - 128;
    length = red * red + green * green + blue * blue;
    if (abs(length - 127 * 127) > 2 * 127)
    {
      printf("texturinggen: Normals pixel %d has length %d squared\n", i,
             length);
      return result_TEST_FAILED;
    }
  }

  return texturinggen_wraps(TEXTURING_NODE_NORMALS, params, 0, tiles);
}

/* A Regions with nothing to change copies its image. Otherwise it changes each
 * region as one, a region over the tile's edge included: here a band down both
 * sides and the rest, given as values and then found in the image. */
static result_t texturinggen_regions(int (*tiles)[TEXTURING_NPIXELS])
{
  result_t rc;
  int     *inputs[nodegraph_MAX_INPUTS] = { NULL };
  int      params[TEXTURING_NPARAMS]    = { 0, 0, 0, 0 };
  int      m;
  int      i, x, pass, side;
  int      from;
  int      moves[2];

  m = TEXTURING_SIZE - 1;

  texturinggen_noise(SEED, tiles[0]);
  inputs[0] = tiles[0];
  rc = texturinggen_filter(TEXTURING_NODE_REGIONS, params, inputs, tiles[2]);
  if (rc != result_OK)
    return rc;
  if (memcmp(tiles[0], tiles[2], sizeof(tiles[0])) != 0)
  {
    printf("texturinggen: Regions with no change is not a copy\n");
    return result_TEST_FAILED;
  }

  /* pixels 0 and 128 are the bands' firsts */
  params[0] = 16;
  params[2] = 180;
  params[3] = 50;
  for (pass = 0; pass < 2; pass++)
  {
    for (i = 0; i < TEXTURING_NPIXELS; i++)
    {
      x           = i & m;
      side        = x < 32 || x >= 224;
      tiles[1][i] = side ? 0 : 200;
      tiles[0][i] = (int) colour_rgb(200, pass && side ? 40 : 100, 50).primary;
    }
    inputs[TEXTURING_REGIONS_VALUES] = pass ? NULL : tiles[1];
    rc = texturinggen_filter(TEXTURING_NODE_REGIONS, params, inputs, tiles[2]);
    if (rc != result_OK)
      return rc;
    for (i = 0; i < TEXTURING_NPIXELS; i++)
      if (tiles[2][i] != tiles[2][tiles[1][i] ? 128 : 0])
      {
        printf("texturinggen: Regions pass %d, pixel %d is not its region's\n",
               pass, i);
        return result_TEST_FAILED;
      }
    if (tiles[2][0] == tiles[2][128] || tiles[2][0] == tiles[0][0])
    {
      printf("texturinggen: Regions pass %d changed too little\n", pass);
      return result_TEST_FAILED;
    }
  }

  /* number the pixels to see where each came from */
  for (i = 0; i < TEXTURING_NPIXELS; i++)
    tiles[0][i] = i;
  inputs[TEXTURING_REGIONS_VALUES] = tiles[1];
  params[1] = 100;
  params[2] = 0;
  params[3] = 0;
  rc = texturinggen_filter(TEXTURING_NODE_REGIONS, params, inputs, tiles[2]);
  if (rc != result_OK)
    return rc;
  moves[0] = tiles[2][0];
  moves[1] = tiles[2][128];
  for (i = 0; i < TEXTURING_NPIXELS; i++)
  {
    side = tiles[1][i] ? 1 : 0;
    x    = (i + moves[side] - side * 128) & m;
    from = ((i / TEXTURING_SIZE + moves[side] / TEXTURING_SIZE) & m) *
           TEXTURING_SIZE + x;
    if (tiles[2][i] != from)
    {
      printf("texturinggen: Regions moved pixel %d from %d not %d\n", i,
             tiles[2][i], from);
      return result_TEST_FAILED;
    }
  }
  if (moves[0] == 0 || moves[0] == moves[1] - 128)
  {
    printf("texturinggen: Regions did not move apart\n");
    return result_TEST_FAILED;
  }

  return result_OK;
}

/* The largest step in any channel between neighbours in an image, those over
 * its edges included. */
static int texturinggen_step(const int *image)
{
  int m;
  int most;
  int x, y, shift;
  int here, right, below;

  m    = TEXTURING_SIZE - 1;
  most = 0;
  for (y = 0; y < TEXTURING_SIZE; y++)
    for (x = 0; x < TEXTURING_SIZE; x++)
      for (shift = 0; shift < 32; shift += 8)
      {
        here  = image[y * TEXTURING_SIZE + x] >> shift & 255;
        right = image[y * TEXTURING_SIZE + ((x + 1) & m)] >> shift & 255;
        below = image[((y + 1) & m) * TEXTURING_SIZE + x] >> shift & 255;
        most  = MAX(most, MAX(abs(here - right), abs(here - below)));
      }
  return most;
}

/* A Seamless of a ramp, whose ends are far apart, has no steep step left in
 * it at its softest, by either method and at any border wide enough to fade
 * over. A flat image stays as it is, and Shift leaves the middle alone. */
static result_t texturinggen_seamless(int (*tiles)[TEXTURING_NPIXELS])
{
  result_t rc;
  int     *inputs[nodegraph_MAX_INPUTS] = { NULL };
  int      params[TEXTURING_NPARAMS]    = { 0 };
  int      i, x, y;

  for (i = 0; i < TEXTURING_NPIXELS; i++)
  {
    x           = i % TEXTURING_SIZE;
    y           = i / TEXTURING_SIZE;
    tiles[0][i] = (int) (0xFF000000u | (uint32_t) ((255 - x) << 16) |
                         (uint32_t) (y << 8) | (uint32_t) x);
    tiles[1][i] = (int) 0xFF01FE80u;
  }

  for (params[0] = 0; params[0] < TEXTURING_NSEAMLESSES; params[0]++)
    for (params[1] = 1; params[1] <= 50; params[1]++)
      for (params[2] = 0; params[2] <= 100; params[2] += 50)
      {
        inputs[0] = tiles[1];
        rc = texturinggen_filter(TEXTURING_NODE_SEAMLESS, params, inputs,
                                 tiles[2]);
        if (rc != result_OK)
          return rc;
        if (memcmp(tiles[1], tiles[2], sizeof(tiles[1])) != 0)
        {
          printf("texturinggen: Seamless %d,%d,%d changes a flat image\n",
                 params[0], params[1], params[2]);
          return result_TEST_FAILED;
        }

        inputs[0] = tiles[0];
        rc = texturinggen_filter(TEXTURING_NODE_SEAMLESS, params, inputs,
                                 tiles[2]);
        if (rc != result_OK)
          return rc;
        if (params[1] >= 15 && params[2] == 100 &&
            texturinggen_step(tiles[2]) > 16)
        {
          printf("texturinggen: Seamless %d,%d,%d leaves a step of %d\n",
                 params[0], params[1], params[2],
                 texturinggen_step(tiles[2]));
          return result_TEST_FAILED;
        }

        /* the tile's edges meet even where the fade is hard */
        for (i = 0; i < TEXTURING_SIZE; i++)
        {
          x = tiles[2][i * TEXTURING_SIZE] & 255;
          y = tiles[2][i * TEXTURING_SIZE + TEXTURING_SIZE - 1] & 255;
          if (abs(x - y) > 2)
          {
            printf("texturinggen: Seamless %d,%d,%d meets as %d and %d\n",
                   params[0], params[1], params[2], x, y);
            return result_TEST_FAILED;
          }
        }

        i = TEXTURING_NPIXELS / 2 + TEXTURING_SIZE / 2;
        if (params[0] == TEXTURING_SEAMLESS_SHIFT &&
            tiles[2][i] != tiles[0][i])
        {
          printf("texturinggen: Seamless %d,%d,%d changes the middle\n",
                 params[0], params[1], params[2]);
          return result_TEST_FAILED;
        }
      }

  return result_OK;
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

/* Which pixel of its input, at the same coordinates, Move must give at (x, y)
 * for params, or -1 where that is not one whole pixel. */
static int texturinggen_move_from(const int *params, int x, int y)
{
  int m, side, u, v, t;

  m    = TEXTURING_SIZE - 1;
  side = TEXTURING_SIZE / params[2];
  switch (params[0])
  {
  case TEXTURING_MOVE_MIRROR:
  case TEXTURING_MOVE_KALEIDOSCOPE:
    if (side * params[2] != TEXTURING_SIZE)
      return -1;
    u = x % side;
    v = y % side;
    if (u > side / 2)
      u = side - u;
    if (v > side / 2)
      v = side - v;
    if (params[0] == TEXTURING_MOVE_KALEIDOSCOPE && v > u)
    {
      t = u;
      u = v;
      v = t;
    }
    x = u + params[3];
    y = v + params[3];
    break;

  case TEXTURING_MOVE_TURN:
    /* clockwise, so the top moves to the right */
    for (t = 0; t < params[2] % 4; t++)
    {
      u = x;
      x = y;
      y = -u;
    }
    break;

  default:
    if (params[1] != 0)
      return -1;
    break;
  }
  return (y & m) * TEXTURING_SIZE + (x & m);
}

/* Move's Mirror, Turn and Kaleidoscope move whole pixels, as do Twirl and Wave
 * by nothing. Twirl turns clockwise about its middle and leaves its rim
 * alone, Wave pushes by a sine and nothing breaks at the tile's edges. */
static result_t texturinggen_move(int (*tiles)[TEXTURING_NPIXELS])
{
  static const int repeats[] = { 1, 2, 3, 4, 16 };

  result_t rc;
  int     *inputs[nodegraph_MAX_INPUTS] = { NULL };
  int      params[TEXTURING_NPARAMS]    = { 0 };
  int      m, i, j, x, y, from;
  int      inside, edge;

  m         = TEXTURING_SIZE - 1;
  inputs[0] = tiles[0];
  texturinggen_noise(SEED, tiles[0]);
  for (params[0] = 0; params[0] < TEXTURING_NMOVES; params[0]++)
    for (j = 0; j < (int) NELEMS(repeats); j++)
    {
      params[2] = repeats[j];
      params[3] = 37 * j;
      rc = texturinggen_filter(TEXTURING_NODE_MOVE, params, inputs, tiles[1]);
      if (rc != result_OK)
        return rc;
      for (i = 0; i < TEXTURING_NPIXELS; i++)
      {
        from = texturinggen_move_from(params, i % TEXTURING_SIZE,
                                      i / TEXTURING_SIZE);
        if (from >= 0 && tiles[1][i] != tiles[0][from])
        {
          printf("texturinggen: Move %d, %d repeats, is wrong at pixel %d\n",
                 params[0], params[2], i);
          return result_TEST_FAILED;
        }
      }
    }

  /* a value for each row, so that the result says how far down it read */
  for (i = 0; i < TEXTURING_NPIXELS; i++)
    tiles[0][i] = i / TEXTURING_SIZE;
  params[0] = TEXTURING_MOVE_TWIRL;
  params[1] = 25;
  params[2] = 1;
  params[3] = 0;
  rc = texturinggen_filter(TEXTURING_NODE_MOVE, params, inputs, tiles[1]);
  if (rc != result_OK)
    return rc;
  /* 10 to the right, turned by 76 degrees, was 9.7 above */
  x = tiles[1][128 * TEXTURING_SIZE + 138];
  y = tiles[1][128 * TEXTURING_SIZE + 255];
  if (x != 118 || y != 128 || tiles[1][0] != 0)
  {
    printf("texturinggen: Move's Twirl reads rows %d and %d\n", x, y);
    return result_TEST_FAILED;
  }

  /* a quarter of the way along a wave, a quarter of the tile */
  params[0] = TEXTURING_MOVE_WAVE;
  params[1] = 100;
  params[2] = 2;
  params[3] = 32;
  rc = texturinggen_filter(TEXTURING_NODE_MOVE, params, inputs, tiles[1]);
  if (rc != result_OK)
    return rc;
  if (tiles[1][16] != 64)
  {
    printf("texturinggen: Move's Wave reads row %d\n", tiles[1][16]);
    return result_TEST_FAILED;
  }

  /* a smooth input that tiles steps no further across the tile's edges than
   * it does inside them */
  for (i = 0; i < TEXTURING_NPIXELS; i++)
    tiles[0][i] = 16 * (abs(i % TEXTURING_SIZE - 128) +
                        abs(i / TEXTURING_SIZE - 128));
  params[1] = 30;
  for (params[0] = 0; params[0] < TEXTURING_NMOVES; params[0]++)
    for (params[2] = 1; params[2] <= 5; params[2]++)
    {
      rc = texturinggen_filter(TEXTURING_NODE_MOVE, params, inputs, tiles[1]);
      if (rc != result_OK)
        return rc;
      inside = 0;
      edge   = 0;
      for (y = 0; y < TEXTURING_SIZE; y++)
        for (x = 0; x < TEXTURING_SIZE; x++)
        {
          i = tiles[1][y * TEXTURING_SIZE + x];
          j = abs(i - tiles[1][y * TEXTURING_SIZE + ((x + 1) & m)]);
          if (x == m)
            edge = MAX(edge, j);
          else
            inside = MAX(inside, j);
          j = abs(i - tiles[1][((y + 1) & m) * TEXTURING_SIZE + x]);
          if (y == m)
            edge = MAX(edge, j);
          else
            inside = MAX(inside, j);
        }
      if (edge > inside + 1 || inside > 512)
      {
        printf("texturinggen: Move %d, %d repeats, steps %d inside, %d at "
               "the edges\n", params[0], params[2], inside, edge);
        return result_TEST_FAILED;
      }
    }

  return result_OK;
}

/* With no jitter the points of Cells are at the centres of squares, so each
 * mode's value is known at a centre and on a border. With full jitter, Vein's
 * lines have no breaks, across the tile's edges too: the value moves no faster
 * than the gap can. */
static result_t texturinggen_cells(int (*tiles)[TEXTURING_NPIXELS])
{
  /* the least and most at a centre, then on a border */
  static const int want[TEXTURING_NCELLS][4] =
  {
    {   0,   0,  64,  64 }, /* Distance */
    {   0, 255,   0,   0 }, /* Flat, with full edges */
    { 255, 255,   0,   0 }, /* Flagstone */
    {   0, 255,   0,   0 }, /* Spots */
    {   0,   0, 255, 255 }, /* Vein */
    {   0,   0, 255, 255 }  /* Wires */
  };

  result_t rc;
  int     *inputs[nodegraph_MAX_INPUTS] = { NULL };
  int      params[TEXTURING_NPARAMS];
  int      seed;
  int      m, centre, border, x, y, v, right, below;

  seed      = 12345;
  inputs[0] = &seed;

  m         = TEXTURING_SIZE - 1;
  params[0] = 3; /* 32 pixels each */
  params[1] = 100;
  for (params[4] = 0; params[4] < TEXTURING_NCELLS; params[4]++)
  {
    params[2] = 0;
    params[3] = params[4] == TEXTURING_CELLS_FLAT ? 100 : 0;
    rc = texturinggen_filter(TEXTURING_KIND_CELLS, params, inputs, tiles[0]);
    if (rc != result_OK)
      return rc;

    centre = tiles[0][48 * TEXTURING_SIZE + 48];
    border = tiles[0][48 * TEXTURING_SIZE + 64];
    if (centre < want[params[4]][0] || centre > want[params[4]][1] ||
        border < want[params[4]][2] || border > want[params[4]][3])
    {
      printf("texturinggen: Cells mode %d gave %d and %d\n", params[4],
             centre, border);
      return result_TEST_FAILED;
    }
  }

  params[2] = 100;
  params[3] = 0;
  params[4] = TEXTURING_CELLS_VEIN;
  rc = texturinggen_filter(TEXTURING_KIND_CELLS, params, inputs, tiles[0]);
  if (rc != result_OK)
    return rc;

  /* the gap moves by up to 2 pixels, 8 / 256 of a cell each, and Vein by 4
   * times that; 8 is for rounding */
  for (y = 0; y < TEXTURING_SIZE; y++)
    for (x = 0; x < TEXTURING_SIZE; x++)
    {
      v     = tiles[0][y * TEXTURING_SIZE + x];
      right = tiles[0][y * TEXTURING_SIZE + ((x + 1) & m)];
      below = tiles[0][((y + 1) & m) * TEXTURING_SIZE + x];
      if (abs(right - v) > 72 || abs(below - v) > 72)
      {
        printf("texturinggen: Cells's veins break at (%d,%d)\n", x, y);
        return result_TEST_FAILED;
      }
    }

  return result_OK;
}

/* Scatter's cones of one size slope no more steeply than a cone does, across
 * the tile's edges too, so none is cut short there or by the search for it.
 * Every shape draws something in 0..255, and a sum is never below the
 * highest. */
static result_t texturinggen_scatter(int (*tiles)[TEXTURING_NPIXELS])
{
  result_t rc;
  int     *inputs[nodegraph_MAX_INPUTS] = { NULL };
  int      params[TEXTURING_NPARAMS];
  int      seed;
  int      m, limit, x, y, i, v, right, below;
  int      low, high;

  seed      = 12345;
  inputs[0] = &seed;

  m         = TEXTURING_SIZE - 1;
  params[1] = 100;
  params[2] = 0;
  params[3] = TEXTURING_SCATTER_CONE;
  params[4] = TEXTURING_OVERLAP_HIGHEST;
  for (params[0] = 1; params[0] <= 6; params[0]++)
  {
    rc = texturinggen_filter(TEXTURING_KIND_SCATTER, params, inputs, tiles[0]);
    if (rc != result_OK)
      return rc;

    /* the radius is a cell, over which it falls by 256; 3 is for rounding */
    limit = (256 << params[0]) / TEXTURING_SIZE + 3;
    for (y = 0; y < TEXTURING_SIZE; y++)
      for (x = 0; x < TEXTURING_SIZE; x++)
      {
        v     = tiles[0][y * TEXTURING_SIZE + x];
        right = tiles[0][y * TEXTURING_SIZE + ((x + 1) & m)];
        below = tiles[0][((y + 1) & m) * TEXTURING_SIZE + x];
        if (abs(right - v) > limit || abs(below - v) > limit)
        {
          printf("texturinggen: Scatter at scale %d is cut at (%d,%d)\n",
                 params[0], x, y);
          return result_TEST_FAILED;
        }
      }
  }

  params[0] = 4;
  params[2] = 100;
  for (params[3] = 0; params[3] < TEXTURING_NSCATTERS; params[3]++)
  {
    params[4] = TEXTURING_OVERLAP_HIGHEST;
    rc = texturinggen_filter(TEXTURING_KIND_SCATTER, params, inputs, tiles[0]);
    if (rc != result_OK)
      return rc;
    params[4] = TEXTURING_OVERLAP_SUM;
    rc = texturinggen_filter(TEXTURING_KIND_SCATTER, params, inputs, tiles[1]);
    if (rc != result_OK)
      return rc;

    low  = 255;
    high = 0;
    for (i = 0; i < TEXTURING_NPIXELS; i++)
    {
      low  = MIN(low, tiles[0][i]);
      high = MAX(high, tiles[0][i]);
      if (tiles[1][i] < tiles[0][i])
        break;
    }
    if (i < TEXTURING_NPIXELS || low != 0 || high < 128 || high > 255 ||
        memcmp(tiles[0], tiles[1], sizeof(tiles[0])) == 0)
    {
      printf("texturinggen: Scatter shape %d is wrong\n", params[3]);
      return result_TEST_FAILED;
    }
  }

  return result_OK;
}

/* The most that any pixel differs from the next across or down, the tile's
 * edges included. */
static int texturinggen_steepest(const int *tile)
{
  int m, steepest, x, y, v;

  m        = TEXTURING_SIZE - 1;
  steepest = 0;
  for (y = 0; y < TEXTURING_SIZE; y++)
    for (x = 0; x < TEXTURING_SIZE; x++)
    {
      v        = tile[y * TEXTURING_SIZE + x];
      steepest = MAX(steepest,
                     abs(tile[y * TEXTURING_SIZE + ((x + 1) & m)] - v));
      steepest = MAX(steepest,
                     abs(tile[((y + 1) & m) * TEXTURING_SIZE + x] - v));
    }

  return steepest;
}

/* Broad Turbulence is smooth, across the tile's edges too, more bands use the
 * whole range and its warp changes it. */
static result_t texturinggen_turbulence(int (*tiles)[TEXTURING_NPIXELS])
{
  result_t rc;
  int     *inputs[nodegraph_MAX_INPUTS] = { NULL };
  int      params[TEXTURING_NPARAMS]    = { 1, 1, 0, 1 };
  int      steepest, low, high, i;

  rc = texturinggen_filter(TEXTURING_KIND_TURBULENCE, params, inputs,
                           tiles[0]);
  if (rc != result_OK)
    return rc;
  /* the push crosses its range in 128 pixels or more, which takes the wave
   * through at most a cycle and back: about 24 a pixel at its steepest */
  steepest = texturinggen_steepest(tiles[0]);
  if (steepest < 1 || steepest > 24)
  {
    printf("texturinggen: Turbulence has a step of %d\n", steepest);
    return result_TEST_FAILED;
  }

  params[0] = 2;
  params[1] = 16;
  params[3] = 7;
  rc = texturinggen_filter(TEXTURING_KIND_TURBULENCE, params, inputs,
                           tiles[0]);
  if (rc != result_OK)
    return rc;
  params[2] = 128;
  rc = texturinggen_filter(TEXTURING_KIND_TURBULENCE, params, inputs,
                           tiles[1]);
  if (rc != result_OK)
    return rc;

  low  = 255;
  high = 0;
  for (i = 0; i < TEXTURING_NPIXELS; i++)
  {
    low  = MIN(low, tiles[1][i]);
    high = MAX(high, tiles[1][i]);
  }
  if (low < 0 || low > 8 || high < 247 || high > 255 ||
      memcmp(tiles[0], tiles[1], sizeof(tiles[0])) == 0)
  {
    printf("texturinggen: Turbulence spans %d..%d\n", low, high);
    return result_TEST_FAILED;
  }

  return result_OK;
}

/* A small drop of Water disturbs only the pixels within its reach, half a
 * ring's phase turns its crests to troughs, and full-sized drops are smooth
 * across the tile's edges, folded or not. */
static result_t texturinggen_water(int (*tiles)[TEXTURING_NPIXELS])
{
  result_t rc;
  int     *inputs[nodegraph_MAX_INPUTS] = { NULL };
  int      params[TEXTURING_NPARAMS]    = { 1, 25, 2, 100, 0 };
  int      disturbed, steepest, i;

  rc = texturinggen_filter(TEXTURING_KIND_WATER, params, inputs, tiles[0]);
  if (rc != result_OK)
    return rc;
  params[4] = 128;
  rc = texturinggen_filter(TEXTURING_KIND_WATER, params, inputs, tiles[1]);
  if (rc != result_OK)
    return rc;

  disturbed = 0;
  for (i = 0; i < TEXTURING_NPIXELS; i++)
  {
    disturbed += tiles[0][i] != 128;
    if (abs(tiles[0][i] + tiles[1][i] - 256) > 1)
    {
      printf("texturinggen: Water at %d is %d, then %d\n", i, tiles[0][i],
             tiles[1][i]);
      return result_TEST_FAILED;
    }
  }
  /* a disc of radius 32 is 3217 pixels, less where the wave crosses zero */
  if (disturbed < 2500 || disturbed > 3217)
  {
    printf("texturinggen: a drop of Water disturbs %d pixels\n", disturbed);
    return result_TEST_FAILED;
  }

  params[0] = 8;
  params[1] = 100;
  params[2] = 1;
  params[3] = 100;
  rc = texturinggen_filter(TEXTURING_KIND_WATER, params, inputs, tiles[0]);
  if (rc != result_OK)
    return rc;
  /* a ring 128 pixels wide and 128 high climbs by 2 pi a pixel, or 1 more for
   * its fade, and few of the 8 drops do so at once */
  steepest = texturinggen_steepest(tiles[0]);
  if (steepest < 1 || steepest > 4 * 8)
  {
    printf("texturinggen: Water has a step of %d\n", steepest);
    return result_TEST_FAILED;
  }

  return result_OK;
}

/* A lone level or upright scratch is as wide as asked and, wherever it lies,
 * no part of it is lost at the tile's edges. */
static result_t texturinggen_scratches(int (*tiles)[TEXTURING_NPIXELS])
{
  result_t rc;
  int     *inputs[nodegraph_MAX_INPUTS] = { NULL };
  int      params[TEXTURING_NPARAMS]    = { 1, 100, 4, 0, 0 };
  int      seed, upright, i, v;
  int      lines[2][TEXTURING_SIZE];
  int      counts[2];

  inputs[0] = &seed;
  for (seed = 0; seed < 16; seed++)
  {
    upright   = seed & 1;
    params[3] = upright ? 0 : 90;
    rc = texturinggen_filter(TEXTURING_KIND_SCRATCHES, params, inputs,
                             tiles[0]);
    if (rc != result_OK)
      return rc;

    memset(lines, 0, sizeof(lines));
    for (i = 0; i < TEXTURING_NPIXELS; i++)
    {
      v = tiles[0][i];
      if (v < 0 || v > 255)
      {
        printf("texturinggen: Scratches at %d is %d\n", i, v);
        return result_TEST_FAILED;
      }
      lines[0][i / TEXTURING_SIZE] |= v > 0;
      lines[1][i % TEXTURING_SIZE] |= v > 0;
    }
    memset(counts, 0, sizeof(counts));
    for (i = 0; i < TEXTURING_SIZE; i++)
    {
      counts[0] += lines[0][i];
      counts[1] += lines[1][i];
    }
    /* half of its length at least, less its faint tips */
    if (counts[upright] < 4 || counts[upright] > 5 || counts[!upright] < 120)
    {
      printf("texturinggen: scratch %d covers %d rows and %d columns\n", seed,
             counts[0], counts[1]);
      return result_TEST_FAILED;
    }
  }

  return result_OK;
}

/* Erosion leaves flat ground alone. On a hill about the tile's corners it
 * wears both sides of the edges, raises nothing and digs no pits. */
static result_t texturinggen_erosion(int (*tiles)[TEXTURING_NPIXELS])
{
  result_t rc;
  int     *inputs[nodegraph_MAX_INPUTS] = { NULL };
  int      params[TEXTURING_NPARAMS]    = { 20, 400, 90, 25 };
  int      i, x, y;
  int      low, worn, first, last;

  rc = texturinggen_filter(TEXTURING_NODE_EROSION, params, inputs, tiles[1]);
  if (rc != result_OK)
    return rc;
  for (i = 0; i < TEXTURING_NPIXELS; i++)
    if (tiles[1][i] != 128)
    {
      printf("texturinggen: Erosion of flat ground is %d\n", tiles[1][i]);
      return result_TEST_FAILED;
    }

  low = 255;
  for (i = 0; i < TEXTURING_NPIXELS; i++)
  {
    x           = abs(i % TEXTURING_SIZE - 128);
    y           = abs(i / TEXTURING_SIZE - 128);
    tiles[0][i] = 20 + (x + y) * 200 / 256;
    low         = MIN(low, tiles[0][i]);
  }
  inputs[0] = tiles[0];
  rc = texturinggen_filter(TEXTURING_NODE_EROSION, params, inputs, tiles[1]);
  if (rc != result_OK)
    return rc;
  worn  = 0;
  first = 0;
  last  = 0;
  for (i = 0; i < TEXTURING_NPIXELS; i++)
  {
    if (tiles[1][i] > tiles[0][i] || tiles[1][i] < low)
    {
      printf("texturinggen: Erosion at %d made %d into %d\n", i, tiles[0][i],
             tiles[1][i]);
      return result_TEST_FAILED;
    }
    x      = tiles[1][i] < tiles[0][i];
    worn  += x;
    first += x && i % TEXTURING_SIZE == 0;
    last  += x && i % TEXTURING_SIZE == TEXTURING_SIZE - 1;
  }
  if (worn < TEXTURING_NPIXELS / 4 || first == 0 || last == 0)
  {
    printf("texturinggen: Erosion wore %d pixels, %d and %d at the edges\n",
           worn, first, last);
    return result_TEST_FAILED;
  }

  return result_OK;
}

/* No Wind is a copy. A bright line near the right edge, blown right, trails
 * fading streaks over the edge, no longer than asked, and nothing upwind. */
static result_t texturinggen_wind(int (*tiles)[TEXTURING_NPIXELS])
{
  const int line = 250;

  result_t rc;
  int     *inputs[nodegraph_MAX_INPUTS] = { NULL };
  int      params[TEXTURING_NPARAMS]    = { 0, 100, 90 };
  int      i, x, v, before;
  int      longest;

  texturinggen_noise(SEED, tiles[0]);
  inputs[0] = tiles[0];
  rc = texturinggen_filter(TEXTURING_NODE_WIND, params, inputs, tiles[1]);
  if (rc != result_OK)
    return rc;
  if (memcmp(tiles[0], tiles[1], sizeof(tiles[0])) != 0)
  {
    printf("texturinggen: Wind of no length is not a copy\n");
    return result_TEST_FAILED;
  }

  for (i = 0; i < TEXTURING_NPIXELS; i++)
    tiles[0][i] = i % TEXTURING_SIZE == line ? 255 : 0;
  params[0] = 100;
  rc = texturinggen_filter(TEXTURING_NODE_WIND, params, inputs, tiles[1]);
  if (rc != result_OK)
    return rc;
  longest = 0;
  before  = 0;
  for (i = 0; i < TEXTURING_NPIXELS; i++)
  {
    /* x is how far downwind of the line */
    x = i % TEXTURING_SIZE;
    v = tiles[1][i - x + ((x + line) & (TEXTURING_SIZE - 1))];
    if (x == 0 ? v != 255 : v > before || (x > params[0] && v != 0))
    {
      printf("texturinggen: Wind is %d, %d pixels on\n", v, x);
      return result_TEST_FAILED;
    }
    if (v > 0)
      longest = MAX(longest, x);
    before = v;
  }
  if (longest < 80)
  {
    printf("texturinggen: Wind's longest streak is %d\n", longest);
    return result_TEST_FAILED;
  }

  return result_OK;
}

/* Caustics under a flat surface are even, bending the light neither makes nor
 * loses any, and they wrap. */
static result_t texturinggen_caustics(int (*tiles)[TEXTURING_NPIXELS])
{
  static const int deep[TEXTURING_NPARAMS] = { 400, 400, 3 };

  result_t rc;
  int     *inputs[nodegraph_MAX_INPUTS] = { NULL };
  int      params[TEXTURING_NPARAMS]    = { 200, 100, 0 };
  int      i, total, high;

  rc = texturinggen_filter(TEXTURING_NODE_CAUSTICS, params, inputs, tiles[1]);
  if (rc != result_OK)
    return rc;
  for (i = 0; i < TEXTURING_NPIXELS; i++)
    if (tiles[1][i] != 64)
    {
      printf("texturinggen: flat Caustics are %d\n", tiles[1][i]);
      return result_TEST_FAILED;
    }

  texturinggen_noise(SEED, tiles[0]);
  inputs[0] = tiles[0];
  rc = texturinggen_filter(TEXTURING_NODE_CAUSTICS, params, inputs, tiles[1]);
  if (rc != result_OK)
    return rc;
  total = 0;
  high  = 0;
  for (i = 0; i < TEXTURING_NPIXELS; i++)
  {
    total += tiles[1][i];
    high   = MAX(high, tiles[1][i]);
  }
  /* each pixel is rounded down */
  if (total > 64 * TEXTURING_NPIXELS || total < 63 * TEXTURING_NPIXELS ||
      high < 128)
  {
    printf("texturinggen: Caustics total %d, at most %d\n", total, high);
    return result_TEST_FAILED;
  }

  return texturinggen_wraps(TEXTURING_NODE_CAUSTICS, deep, 1, tiles);
}

/* Every shape of Tiles is the same when moved by half a shape and a row, round
 * the tile's edges too, and has lines as wide as asked. Hexagons and triangles
 * that fade all the way slope evenly for any number of them, across the tile's
 * edges too. */
static result_t texturinggen_tiles(int (*tiles)[TEXTURING_NPIXELS])
{
  static const int counts[][2] = { { 7, 4 }, { 5, 3 }, { 1, 1 }, { 3, 7 } };

  result_t rc;
  int     *inputs[nodegraph_MAX_INPUTS] = { NULL };
  int      params[TEXTURING_NPARAMS];
  int      m, x, y, v, right, below, zeros, low, high, limit, i;

  m = TEXTURING_SIZE - 1;
  for (params[4] = 0; params[4] < TEXTURING_NTILES; params[4]++)
  {
    /* shapes 64 pixels wide in rows 64 high */
    params[0] = 4;
    params[1] = 2;
    params[2] = 8;
    params[3] = 0;
    rc = texturinggen_filter(TEXTURING_KIND_TILES, params, inputs, tiles[0]);
    if (rc != result_OK)
      return rc;

    for (y = 0; y < TEXTURING_SIZE; y++)
      for (x = 0; x < TEXTURING_SIZE; x++)
        if (tiles[0][y * TEXTURING_SIZE + x] !=
            tiles[0][((y + 64) & m) * TEXTURING_SIZE + ((x + 32) & m)])
        {
          printf("texturinggen: Tiles shape %d differs at (%d,%d)\n",
                 params[4], x, y);
          return result_TEST_FAILED;
        }

    /* measure the line on a hexagon's upright side, under a row of triangles
     * and at a scale's tip */
    zeros = 0;
    if (params[4] == TEXTURING_TILES_HEXAGONS)
      for (x = 0; x < 64; x++)
        zeros += tiles[0][x] == 0;
    else if (params[4] == TEXTURING_TILES_TRIANGLES)
      for (y = 48; y < 80; y++)
        zeros += tiles[0][y * TEXTURING_SIZE + 48] == 0;
    else
      for (y = 32; y < 64; y++)
        zeros += tiles[0][y * TEXTURING_SIZE + 32] == 0;
    if (zeros != 8)
    {
      printf("texturinggen: Tiles shape %d has a line of %d\n", params[4],
             zeros);
      return result_TEST_FAILED;
    }

    if (params[4] == TEXTURING_TILES_SCALES)
      continue; /* these end in a step */

    params[2] = 0;
    params[3] = 100;
    for (i = 0; i < (int) NELEMS(counts); i++)
    {
      params[0] = counts[i][0];
      params[1] = counts[i][1];
      rc = texturinggen_filter(TEXTURING_KIND_TILES, params, inputs,
                               tiles[0]);
      if (rc != result_OK)
        return rc;

      /* every middle here is at least 8 pixels from its shape's edge, over
       * which it rises by 255; 3 is for rounding */
      limit = 255 / 8 + 3;
      low   = 255;
      high  = 0;
      for (y = 0; y < TEXTURING_SIZE; y++)
        for (x = 0; x < TEXTURING_SIZE; x++)
        {
          v     = tiles[0][y * TEXTURING_SIZE + x];
          right = tiles[0][y * TEXTURING_SIZE + ((x + 1) & m)];
          below = tiles[0][((y + 1) & m) * TEXTURING_SIZE + x];
          low   = MIN(low, v);
          high  = MAX(high, v);
          if (abs(right - v) > limit || abs(below - v) > limit)
          {
            printf("texturinggen: Tiles shape %d, %d by %d, is cut at "
                   "(%d,%d)\n", params[4], params[0], params[1], x, y);
            return result_TEST_FAILED;
          }
        }
      if (low > limit || high < 255 - limit)
      {
        printf("texturinggen: Tiles shape %d, %d by %d, runs %d to %d\n",
               params[4], params[0], params[1], low, high);
        return result_TEST_FAILED;
      }
    }
  }

  return result_OK;
}

/* Run el, wrapped or not, over a noise tile moved by (dx,dy), and store what
 * comes out moved back again. */
static result_t texturinggen_moved_effect(const effectstack_element_t *el,
                                          int                          wrap,
                                          int                          dx,
                                          int                          dy,
                                          int                         *out)
{
  result_t  rc;
  int       m;
  uint32_t *pixels;
  int       x, y, at;
  bitmap_t  bm;

  m      = TEXTURING_SIZE - 1;
  pixels = malloc(TEXTURING_NPIXELS * sizeof(*pixels));
  if (pixels == NULL)
    return result_OOM;

  for (y = 0; y < TEXTURING_SIZE; y++)
    for (x = 0; x < TEXTURING_SIZE; x++)
    {
      at         = ((y + dy) & m) * TEXTURING_SIZE + ((x + dx) & m);
      pixels[at] = (uint32_t) (y * TEXTURING_SIZE + x + 1) * SEED;
    }

  rc = bitmap_init(NULL, &bm, SIZE2D(TEXTURING_SIZE, TEXTURING_SIZE),
                   pixelfmt_rgba8888, TEXTURING_SIZE * 4, NULL, pixels);
  if (rc == result_OK)
    rc = effectstack_apply_element(el, wrap, &bm, &bm);
  if (rc == result_OK)
    for (y = 0; y < TEXTURING_SIZE; y++)
      for (x = 0; x < TEXTURING_SIZE; x++)
      {
        at = ((y + dy) & m) * TEXTURING_SIZE + ((x + dx) & m);
        out[y * TEXTURING_SIZE + x] = (int) (pixels[at] & 0x7FFFFFFF);
      }

  free(pixels);

  return rc;
}

/* A wrapped effect treats every pixel alike, so moving the tile first makes no
 * difference. Without wrapping, the edges show. */
static result_t texturinggen_wrap(int (*tiles)[TEXTURING_NPIXELS])
{
  static const effectstack_element_t elements[] =
  {
    { EFFECTSTACK_SHARPEN, { { 0 } } },
    { EFFECTSTACK_BLUR,    { { 0 } } },
    { EFFECTSTACK_BLUR,    { { 0 } } },
    { EFFECTSTACK_BLUR,    { { 0 } } },
    { EFFECTSTACK_MEDIAN,  { { 0 } } },
    { EFFECTSTACK_ERODE,   { { 0 } } },
    { EFFECTSTACK_DILATE,  { { 0 } } },
    { EFFECTSTACK_EDGES,   { { 0 } } }
  };
  static const int amounts[] =
  {
    0, effects_blur_MIN_AMOUNT, 9, effects_blur_MAX_AMOUNT,
    effects_rank_MAX_RADIUS, 1, 2, 100
  };

  result_t              rc;
  int                   i, wrap;
  effectstack_element_t el;
  int                   same;

  for (i = 0; i < NELEMS(elements); i++)
    for (wrap = 0; wrap <= 1; wrap++)
    {
      el = elements[i];
      if (el.type == EFFECTSTACK_BLUR)
      {
        el.u.blur.method = i & 1 ? effects_blur_BOX : effects_blur_GAUSSIAN;
        el.u.blur.amount = amounts[i];
      }
      else if (el.type == EFFECTSTACK_EDGES)
      {
        el.u.strength = amounts[i];
      }
      else if (el.type != EFFECTSTACK_SHARPEN)
      {
        el.u.radius = amounts[i];
      }

      rc = texturinggen_moved_effect(&el, wrap, 0, 0, tiles[0]);
      if (rc == result_OK)
        rc = texturinggen_moved_effect(&el, wrap, 101, 53, tiles[1]);
      if (rc != result_OK)
        return rc;

      same = memcmp(tiles[0], tiles[1], sizeof(tiles[0])) == 0;
      if (same != wrap)
      {
        printf("texturinggen: effect %d with wrap %d %s\n", i, wrap,
               same ? "hides the edges" : "shows the edges");
        return result_TEST_FAILED;
      }
    }

  return result_OK;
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

/* An Effects node's client here: its own copy of the stack. */
#define FILE_MAX_EFFECTS (EFFECTSTACK__LIMIT + 1)
typedef struct texturinggen_client
{
  effectstack_element_t elements[FILE_MAX_EFFECTS];
  int                   nelements;
  int                   level;
}
texturinggen_client_t;

static void texturinggen_get(void *client, texturing_effect_list_t *list)
{
  texturinggen_client_t *c;

  c = client;
  list->elements  = c->elements;
  list->nelements = c->nelements;
  list->level     = c->level;
}

static result_t texturinggen_set(void                          *opaque,
                                 nodegraph_t                   *graph,
                                 nodegraph_node_t               n,
                                 const texturing_effect_list_t *list)
{
  texturinggen_client_t *c;
  effectstack_element_t *el;
  int                    i;

  NOT_USED(opaque);

  if (list->nelements > FILE_MAX_EFFECTS)
    return result_TOO_BIG;
  c = calloc(1, sizeof(*c));
  if (c == NULL)
    return result_OOM;

  texturing_node(graph, n)->client = c;
  c->level = list->level;
  for (i = 0; i < list->nelements; i++)
  {
    el  = &c->elements[i];
    *el = list->elements[i];
    if (el->type == EFFECTSTACK_TONE)
    {
      el->u.tone = tonemap_copy(el->u.tone);
      if (el->u.tone == NULL)
        return result_OOM;
    }
    c->nelements++;
  }
  return result_OK;
}

static void texturinggen_forget(void *client)
{
  texturinggen_client_t *c;
  int                    i;

  c = client;
  if (c == NULL)
    return;
  for (i = 0; i < c->nelements; i++)
    if (c->elements[i].type == EFFECTSTACK_TONE)
      tonemap_destroy(c->elements[i].u.tone);
  free(c);
}

/* Read the file at path into a new block with a NUL after it. */
static char *texturinggen_slurp(const char *path, size_t *size)
{
  FILE *f;
  long  length;
  char *text;

  text = NULL;
  f    = fopen(path, "rb");
  if (f == NULL)
    return NULL;
  if (fseek(f, 0, SEEK_END) == 0 && (length = ftell(f)) >= 0 &&
      fseek(f, 0, SEEK_SET) == 0)
  {
    *size = (size_t) length;
    text  = malloc(*size + 1);
    if (text != NULL)
      text[fread(text, 1, *size, f)] = '\0';
  }
  fclose(f);
  return text;
}

static int texturinggen_spit(const char *path, const char *text, size_t size)
{
  FILE *f;
  int   ok;

  f = fopen(path, "wb");
  if (f == NULL)
    return 0;
  ok = fwrite(text, 1, size, f) == size;
  return fclose(f) == 0 && ok;
}

/* Give the Effects node one of each effect, and a second tone map whose
 * channels differ. */
static result_t texturinggen_stack(nodegraph_t *graph, nodegraph_node_t n)
{
  static const tonemap_spec_t specs[] =
  {
    { tonemap_FLAG_INVERT, 10, 0, 200, 1, 2, 3 },
    { tonemap_FLAG_REFLECT, 290, 200, 0, 97, 98, 99 },
    { 0, 101, 102, 103, 51, 52, 53 }
  };

  result_t                rc;
  effectstack_element_t   elements[FILE_MAX_EFFECTS];
  texturing_effect_list_t list;
  int                     i;

  memset(elements, 0, sizeof(elements));
  for (i = 0; i < EFFECTSTACK__LIMIT; i++)
    elements[i].type = (effectstack_type_t) i;
  elements[i].type                         = EFFECTSTACK_TONE;
  elements[EFFECTSTACK_CLEAR].u.clear       = colour_rgba(1, 2, 254, 128);
  elements[EFFECTSTACK_BLUR].u.blur.method  = effects_blur_GAUSSIAN;
  elements[EFFECTSTACK_BLUR].u.blur.amount  = effects_blur_MAX_AMOUNT;
  elements[EFFECTSTACK_HUE].u.hue.hue        = -180;
  elements[EFFECTSTACK_HUE].u.hue.saturation = effects_hue_MAX_SATURATION;
  elements[EFFECTSTACK_HUE].u.hue.lightness  = -7;
  elements[EFFECTSTACK_MEDIAN].u.radius     = 5;
  elements[EFFECTSTACK_ERODE].u.radius      = effects_rank_MAX_RADIUS;
  elements[EFFECTSTACK_DILATE].u.radius     = 3;
  elements[EFFECTSTACK_EDGES].u.strength    = effects_edges_MAX_STRENGTH;
  elements[EFFECTSTACK_TONE].u.tone         = tonemap_create(NULL);
  elements[i].u.tone                       = tonemap_create(NULL);

  rc = result_OOM;
  if (elements[EFFECTSTACK_TONE].u.tone != NULL && elements[i].u.tone != NULL)
  {
    tonemap_set(elements[EFFECTSTACK_TONE].u.tone, tonemap_CHANNEL_RGB,
                &specs[0]);
    tonemap_set(elements[i].u.tone, tonemap_CHANNEL_RED, &specs[0]);
    tonemap_set(elements[i].u.tone, tonemap_CHANNEL_GREEN, &specs[1]);
    tonemap_set(elements[i].u.tone, tonemap_CHANNEL_BLUE, &specs[2]);
    tonemap_set(elements[i].u.tone, tonemap_CHANNEL_ALPHA, &specs[1]);

    list.elements  = elements;
    list.nelements = i + 1;
    list.level     = EFFECTSTACK_LEVEL_MIN;
    rc = texturinggen_set(NULL, graph, n, &list);
  }
  tonemap_destroy(elements[i].u.tone);
  tonemap_destroy(elements[EFFECTSTACK_TONE].u.tone);
  return rc;
}

/* Are two Effects nodes' clients alike? */
static int texturinggen_same_stack(const texturinggen_client_t *a,
                                   const texturinggen_client_t *b)
{
  static const tonemap_channels_t channels[] =
  {
    tonemap_CHANNEL_RED, tonemap_CHANNEL_GREEN, tonemap_CHANNEL_BLUE,
    tonemap_CHANNEL_ALPHA
  };

  int            i;
  size_t         c;
  tonemap_spec_t s, t;

  if (a->nelements != b->nelements || a->level != b->level)
    return 0;

  for (i = 0; i < a->nelements; i++)
  {
    if (a->elements[i].type != b->elements[i].type)
      return 0;
    if (a->elements[i].type == EFFECTSTACK_CLEAR &&
        a->elements[i].u.clear.primary != b->elements[i].u.clear.primary)
      return 0;
    if (a->elements[i].type == EFFECTSTACK_BLUR &&
        (a->elements[i].u.blur.method != b->elements[i].u.blur.method ||
         a->elements[i].u.blur.amount != b->elements[i].u.blur.amount))
      return 0;
    if (a->elements[i].type == EFFECTSTACK_HUE &&
        memcmp(&a->elements[i].u.hue, &b->elements[i].u.hue,
               sizeof(a->elements[i].u.hue)) != 0)
      return 0;
    if ((a->elements[i].type == EFFECTSTACK_MEDIAN ||
         a->elements[i].type == EFFECTSTACK_ERODE ||
         a->elements[i].type == EFFECTSTACK_DILATE) &&
        a->elements[i].u.radius != b->elements[i].u.radius)
      return 0;
    if (a->elements[i].type == EFFECTSTACK_EDGES &&
        a->elements[i].u.strength != b->elements[i].u.strength)
      return 0;
    if (a->elements[i].type != EFFECTSTACK_TONE)
      continue;

    if (tonemap_has_alpha(a->elements[i].u.tone) !=
          tonemap_has_alpha(b->elements[i].u.tone) ||
        tonemap_rgb_in_sync(a->elements[i].u.tone) !=
          tonemap_rgb_in_sync(b->elements[i].u.tone))
      return 0;
    for (c = 0; c < NELEMS(channels); c++)
    {
      if (channels[c] == tonemap_CHANNEL_ALPHA &&
          !tonemap_has_alpha(a->elements[i].u.tone))
        continue;
      tonemap_get_values(a->elements[i].u.tone, channels[c], &s);
      tonemap_get_values(b->elements[i].u.tone, channels[c], &t);
      if (s.flags != t.flags || s.gamma != t.gamma ||
          s.brightness != t.brightness || s.contrast != t.contrast ||
          s.midd != t.midd || s.bias != t.bias || s.gain != t.gain)
        return 0;
    }
  }
  return 1;
}

/* Run formula with A as a, or unlinked if NULL, into out. */
static result_t texturinggen_formula(const char *formula,
                                     const int  *a,
                                     int        *out)
{
  result_t         rc;
  texturing_expr_t expr;

  rc = texturing_expr_compile(formula, &expr, NULL);
  if (rc != result_OK)
  {
    printf("texturinggen: '%s' does not compile\n", formula);
    return rc;
  }
  texturing_expr_run(&expr, SEED, a, NULL, out);
  return result_OK;
}

/* Formulae give the values they should, repeat where they should and are
 * turned away at the character that is wrong. */
static result_t texturinggen_expression(int (*tiles)[TEXTURING_NPIXELS])
{
  /* the value everywhere, but for rounding */
  static const struct
  {
    const char *formula;
    int         value;
  }
  constants[] =
  {
    { "1", 255 },
    { " .5 ", 128 },
    { "1 + 2 * 3", 7 * 255 },
    { "(1 + 2) * 3", 9 * 255 },
    { "5 - 2 - 1", 2 * 255 },
    { "8 / 4 / 2", 255 },
    { "2 ^ 3 ^ 2 / 512", 255 }, /* 2 ^ 9 */
    { "-2 ^ 2", -4 * 255 },
    { "2 ^ -1", 128 },
    { "2 * -3", -6 * 255 },
    { "SIN(0.25)", 255 },
    { "cos(0.5)", -255 },
    { "sqrt(9)", 3 * 255 },
    { "abs(-1)", 255 },
    { "int(-0.5)", -255 },
    { "frac(-0.25) * 4", 3 * 255 },
    { "min(1, 2) + max(1, 2)", 3 * 255 },
    { "mod(-1, 4)", 3 * 255 },
    { "mod(7, -4)", -255 },
    { "if(1, 2, 3)", 2 * 255 },
    { "if(0, 2, 3)", 3 * 255 },
    { "b", 128 },
    { "1 / 0", 0 }, /* these have no answer */
    { "sqrt(-1)", 0 },
    { "mod(1, 0)", 0 },
    { "0 ^ -1", 0 },
    { "32767 * 32767 - 32767", 255 }, /* saturates just below 32768 */
    { "-32767 * 32767 / -32767 / 2 * 2", 255 },
    { "abs(-32767 - 2) / 32767", 255 }
  };
  /* formulae that agree at every pixel */
  static const char *const same[][2] =
  {
    { "sin(3 * x) * cos(2 * y)", "sin(3 * (x + 1)) * cos(2 * (y - 1))" },
    { "noise(x, y, 7)", "noise(x + 1, y - 2, 7)" },
    { "X*Y", "y * x" },
    { "a", "0 + a" }
  };
  static const struct
  {
    const char *formula;
    int         bad; /* where */
  }
  wrong[] =
  {
    { "", 0 },        { "1 +", 3 },   { "(1", 2 },         { "1)", 1 },
    { "1 2", 2 },     { "z", 0 },     { "sinx", 0 },       { "sin 1", 4 },
    { "min(1)", 5 },  { "x\"", 1 },   { "x\\", 1 },        { "1.2.3", 3 },
    { ".", 0 },       { "32768", 0 }, { "sin(1, 2)", 5 },  { "+1", 0 },
    { "1e3", 1 },     { "x\n", 1 }
  };

  result_t         rc;
  size_t           i;
  int              p;
  char             text[TEXTURING_FORMULA_SIZE + 1];
  texturing_expr_t expr;
  const char      *bad;
  int              lo, hi;

  for (i = 0; i < NELEMS(constants); i++)
  {
    rc = texturinggen_formula(constants[i].formula, NULL, tiles[0]);
    if (rc != result_OK)
      return rc;
    for (p = 0; p < TEXTURING_NPIXELS; p++)
      if (abs(tiles[0][p] - constants[i].value) > 1)
      {
        printf("texturinggen: '%s' gives %d, not %d\n", constants[i].formula,
               tiles[0][p], constants[i].value);
        return result_TEST_FAILED;
      }
  }

  texturinggen_noise(SEED, tiles[2]);
  for (i = 0; i < NELEMS(same); i++)
  {
    rc = texturinggen_formula(same[i][0], tiles[2], tiles[0]);
    if (rc == result_OK)
      rc = texturinggen_formula(same[i][1], tiles[2], tiles[1]);
    if (rc != result_OK)
      return rc;
    if (memcmp(tiles[0], tiles[1], sizeof(tiles[0])) != 0)
    {
      printf("texturinggen: '%s' is not '%s'\n", same[i][0], same[i][1]);
      return result_TEST_FAILED;
    }
  }

  /* the last is A untouched */
  if (memcmp(tiles[0], tiles[2], sizeof(tiles[0])) != 0)
  {
    printf("texturinggen: 'a' changes A\n");
    return result_TEST_FAILED;
  }

  /* noise is not flat, and stays within its range */
  rc = texturinggen_formula("noise(x, y, 16)", NULL, tiles[0]);
  if (rc != result_OK)
    return rc;
  lo = 255;
  hi = 0;
  for (p = 0; p < TEXTURING_NPIXELS; p++)
  {
    lo = MIN(lo, tiles[0][p]);
    hi = MAX(hi, tiles[0][p]);
  }
  if (lo < 0 || lo > 40 || hi < 215 || hi > 255)
  {
    printf("texturinggen: noise runs from %d to %d\n", lo, hi);
    return result_TEST_FAILED;
  }

  for (i = 0; i < NELEMS(wrong); i++)
  {
    bad = NULL;
    rc  = texturing_expr_compile(wrong[i].formula, &expr, &bad);
    if (rc != result_PARSE_ERROR || bad != wrong[i].formula + wrong[i].bad)
    {
      printf("texturinggen: '%s' is not turned away at %d\n",
             wrong[i].formula, wrong[i].bad);
      return result_TEST_FAILED;
    }
  }

  /* the longest formulae, by operands waiting, nesting and length */
  for (p = 0; p < TEXTURING_FORMULA_SIZE; p++)
    text[p] = p & 1 ? '^' : '1';
  text[TEXTURING_FORMULA_SIZE - 1] = '\0';
  rc = texturinggen_formula(text, NULL, tiles[0]);
  if (rc != result_OK)
    return rc;
  memset(text, '-', TEXTURING_FORMULA_SIZE - 2);
  text[TEXTURING_FORMULA_SIZE - 2] = 'x';
  rc = texturinggen_formula(text, NULL, tiles[0]);
  if (rc != result_OK)
    return rc;
  memset(text, ' ', TEXTURING_FORMULA_SIZE);
  text[0]                      = 'x';
  text[TEXTURING_FORMULA_SIZE] = '\0';
  if (texturing_expr_compile(text, &expr, &bad) != result_PARSE_ERROR)
  {
    printf("texturinggen: a formula too long compiles\n");
    return result_TEST_FAILED;
  }

  return result_OK;
}

/* Is every node of a the same in b? Neither graph has had a node removed, so
 * their node handles match. */
static int texturinggen_same_graph(nodegraph_t *a, nodegraph_t *b)
{
  nodegraph_node_t        n;
  const texturing_node_t *p, *q;
  int                     px, py, qx, qy;
  int                     i;

  for (n = nodegraph_next(a, nodegraph_NONE); n != nodegraph_NONE;
       n = nodegraph_next(a, n))
  {
    p = texturing_node(a, n);
    q = texturing_node(b, n);
    if (q == NULL)
      return 0;
    (void) nodegraph_get_pos(a, n, &px, &py);
    (void) nodegraph_get_pos(b, n, &qx, &qy);
    if (p->kind != q->kind || p->muted != q->muted || px != qx || py != qy ||
        memcmp(p->params, q->params, sizeof(p->params)) != 0)
      return 0;

    for (i = 0; i < nodegraph_class(a, n)->ninputs; i++)
      if (nodegraph_source(a, n, i) != nodegraph_source(b, n, i))
        return 0;

    if (p->kind == TEXTURING_NODE_RAMP)
    {
      if (p->nstops != q->nstops || p->blend != q->blend)
        return 0;
      for (i = 0; i < p->nstops; i++)
        if (p->stops[i].pos != q->stops[i].pos ||
            p->stops[i].colour.primary != q->stops[i].colour.primary)
          return 0;
    }
    if (p->kind == TEXTURING_NODE_EXPRESSION &&
        strcmp(p->formula, q->formula) != 0)
      return 0;
    if (p->kind == TEXTURING_NODE_PICTURE &&
        memcmp(p->out.image, q->out.image, sizeof(p->out.image)) != 0)
      return 0;
    if (p->kind == TEXTURING_NODE_EFFECTS &&
        !texturinggen_same_stack(p->client, q->client))
      return 0;
  }
  return 1;
}

/* Every kind of node comes back from a file as it went, its parameters at
 * either end of their ranges. */
static result_t texturinggen_file(void)
{
  /* from, to, input */
  static const int links[][3] =
  {
    { TEXTURING_KIND_CLOUDS,    TEXTURING_NODE_BLEND,     0 },
    { TEXTURING_NODE_WARP,      TEXTURING_NODE_BLEND,     1 },
    { TEXTURING_KIND_MARBLE,    TEXTURING_NODE_WARP,      0 },
    { TEXTURING_KIND_WOOD,      TEXTURING_NODE_WARP,      2 },
    { TEXTURING_NODE_BLEND,     TEXTURING_NODE_TONE,      0 },
    { TEXTURING_NODE_SEED,      TEXTURING_NODE_TONE,      1 },
    { TEXTURING_NODE_TONE,      TEXTURING_NODE_COLOURISE, 0 },
    { TEXTURING_NODE_RAMP,      TEXTURING_NODE_COLOURISE, 1 },
    { TEXTURING_NODE_COLOURISE, TEXTURING_NODE_EFFECTS,   0 },
    { TEXTURING_NODE_EFFECTS,   TEXTURING_NODE_OUTPUT,    0 }
  };

  result_t          rc;
  char              path[DPTLIB_MAXPATH];
  texturing_ctx_t   ctx;
  nodegraph_t      *graph;
  nodegraph_t      *loaded;
  int               high;
  int               kind;
  nodegraph_node_t  nodes[TEXTURING_NNODES];
  texturing_node_t *n;
  int               i;
  rng_t             rng;

  memset(&ctx, 0, sizeof(ctx));
  ctx.forget = texturinggen_forget;
  if (!test_tmppath(path, sizeof(path), "wuss-texturing-test.texture"))
    return result_TEST_FAILED;

  rng_seed(&rng, SEED);
  for (high = 0; high < 2; high++)
  {
    loaded = NULL;
    rc     = nodegraph_create(NULL, &graph);
    if (rc != result_OK)
      return rc;

    for (kind = 0; kind < TEXTURING_NNODES; kind++)
    {
      /* within the 912 by 748 that a loaded node may sit in */
      rc = texturing_node_add(graph, &ctx, kind, NULL, kind * 20, kind * 15,
                              &nodes[kind]);
      if (rc != result_OK)
        goto exit;
      n        = texturing_node(graph, nodes[kind]);
      n->muted = high && texturing_can_mute(kind);
      for (i = 0; kind < TEXTURING_NCONFS && i < TEXTURING_NPARAMS &&
                  texturing_rows[kind][i].label != NULL; i++)
        n->params[texturing_rows[kind][i].offset / sizeof(int)] =
          high ? texturing_rows[kind][i].max : texturing_rows[kind][i].min;
    }
    for (i = 0; i < (int) NELEMS(links); i++)
    {
      rc = nodegraph_link(graph, nodes[links[i][0]], nodes[links[i][1]],
                          links[i][2]);
      if (rc != result_OK)
        goto exit;
    }

    texturing_node(graph, nodes[TEXTURING_NODE_COLOURS])->params[0] =
      high ? TEXTURING_NSCHEMES - 1 : 0;
    texturing_node(graph, nodes[TEXTURING_NODE_SEED])->params[0] =
      high ? -1 : 0;
    if (high)
    {
      n             = texturing_node(graph, nodes[TEXTURING_NODE_RAMP]);
      n->nstops     = TEXTURING_RAMP_MAX_STOPS;
      n->blend      = colourspace_BLEND_OKLAB;
      for (i = 0; i < n->nstops; i++)
      {
        n->stops[i].pos    = (unsigned int) i * 17;
        n->stops[i].colour = colour_rgba(i, 255 - i, i * 16, i * 17);
      }
      rc = texturing_formula_set(
        texturing_node(graph, nodes[TEXTURING_NODE_EXPRESSION]),
        "If(a - .5, Noise(x, y, 8) ^ 2, (b + 1) / 2)", NULL);
      if (rc != result_OK)
        goto exit;
      n            = texturing_node(graph, nodes[TEXTURING_NODE_PICTURE]);
      n->params[0] = 1;
      for (i = 0; i < TEXTURING_NPIXELS; i++)
        n->out.image[i] = (pixelfmt_rgba8888_t)
          (rng_xorshift32(&rng) | PIXELFMT_xxxA8888_MASK);
    }
    else
    {
      /* an unloaded Picture's image is unset and is not saved */
      memset(texturing_node(graph, nodes[TEXTURING_NODE_PICTURE])->out.image,
             0, TEXTURING_NPIXELS * sizeof(pixelfmt_rgba8888_t));
    }
    rc = texturinggen_stack(graph, nodes[TEXTURING_NODE_EFFECTS]);
    if (rc == result_OK)
      rc = texturing_save(graph, texturinggen_get, path);
    if (rc == result_OK)
      rc = texturing_load(path, &ctx, texturinggen_set, NULL, &loaded);
    if (rc != result_OK)
    {
      printf("texturinggen: file round trip failed: %s\n",
             wuss_result_string(rc));
      goto exit;
    }
    if (!high)
      memset(texturing_node(loaded, nodes[TEXTURING_NODE_PICTURE])->out.image,
             0, TEXTURING_NPIXELS * sizeof(pixelfmt_rgba8888_t));
    if (!texturinggen_same_graph(graph, loaded) ||
        !texturinggen_same_graph(loaded, graph))
    {
      printf("texturinggen: file %d comes back changed\n", high);
      rc = result_TEST_FAILED;
      goto exit;
    }

    nodegraph_destroy(loaded);
    nodegraph_destroy(graph);
    (void) remove(path);
  }

  return result_OK;

exit:
  (void) remove(path);
  if (loaded != NULL)
    nodegraph_destroy(loaded);
  nodegraph_destroy(graph);
  return rc;
}

/* Files that are wrong are turned away, and leave nothing behind. */
static result_t texturinggen_bad_files(void)
{
#define HEAD "{\"format\":\"wuss-texture\",\"version\":1,\"nodes\":["
#define OUT  "{\"id\":1,\"kind\":\"Output\"}"

  static const struct
  {
    int         good;
    const char *text;
  }
  cases[] =
  {
    { 1, HEAD OUT "]}" },
    { 1, " { \"new\" : [ 1.5e3 , { } , \"\\u00e9\\n\" ] ,\n\"format\":"
         "\"wuss\\u002Dtexture\",\"version\":1,\"nodes\":[" OUT "]}\n" },
    { 1, HEAD OUT ",{\"id\":9,\"kind\":\"Clouds\",\"x\":-5,\"y\":99999}]}" },
    { 0, HEAD OUT ",{\"id\":9,\"kind\":\"Cloud\"}]}" },
    { 0, "" },
    { 0, "{}" },
    { 0, "[]" },
    { 0, "null" },
    { 0, HEAD "]}" },
    { 0, HEAD OUT "]" },
    { 0, HEAD OUT "]}x" },
    { 0, HEAD OUT ",]}" },
    { 0, HEAD OUT "],}" },
    { 0, HEAD "1]}" },
    { 0, HEAD OUT "," OUT "]}" },                         /* same id */
    { 0, HEAD OUT ",{\"id\":2,\"kind\":\"Output\"}]}" },  /* two Outputs */
    { 0, HEAD "{\"id\":1,\"kind\":\"Seed\"}]}" },         /* no Output */
    { 0, HEAD OUT ",{\"kind\":\"Seed\"}]}" },             /* no id */
    { 0, HEAD OUT ",{\"id\":2}]}" },                      /* no kind */
    { 0, HEAD OUT ",{\"id\":2.5,\"kind\":\"Seed\"}]}" },
    { 0, HEAD OUT ",{\"id\":02,\"kind\":\"Seed\"}]}" },
    { 0, HEAD OUT ",{\"id\":2,\"kind\":\"Seed\",\"seed\":-1}]}" },
    { 0, HEAD OUT ",{\"id\":2,\"kind\":\"Seed\",\"seed\":1e99}]}" },
    { 0, HEAD OUT ",{\"id\":2,\"kind\":\"Seed\",\"x\":\"1\"}]}" },
    { 0, HEAD OUT ",{\"id\":2,\"kind\":\"Clouds\","
         "\"params\":{\"Scale\":6}}]}" },
    { 0, HEAD OUT ",{\"id\":2,\"kind\":\"Stone\","
         "\"params\":{\"Light\":44}}]}" },
    { 0, HEAD OUT ",{\"id\":2,\"kind\":\"Maths\","
         "\"params\":{\"Mode\":\"Divide\"}}]}" },
    { 0, HEAD OUT ",{\"id\":2,\"kind\":\"Colours\",\"scheme\":\"No\"}]}" },
    { 0, HEAD OUT ",{\"id\":2,\"kind\":\"Ramp\"}]}" },    /* no stops */
    { 0, HEAD OUT ",{\"id\":2,\"kind\":\"Ramp\",\"stops\":["
         "{\"pos\":9,\"colour\":\"#00000000\"},"
         "{\"pos\":8,\"colour\":\"#00000000\"}]}]}" },    /* out of order */
    { 0, HEAD OUT ",{\"id\":2,\"kind\":\"Ramp\",\"stops\":["
         "{\"pos\":9,\"colour\":\"#0000000\"}]}]}" },
    { 0, HEAD OUT ",{\"id\":2,\"kind\":\"Picture\",\"image\":\"AAAA\"}]}" },
    { 1, HEAD OUT ",{\"id\":2,\"kind\":\"Expression\"}]}" },
    { 0, HEAD OUT ",{\"id\":2,\"kind\":\"Expression\","
         "\"formula\":\"x +\"}]}" },
    { 0, HEAD OUT ",{\"id\":2,\"kind\":\"Expression\",\"formula\":1}]}" },
    { 0, HEAD OUT ",{\"id\":2,\"kind\":\"Effects\",\"effects\":["
         "{\"effect\":\"Tone\",\"Red\":{\"gamma\":10}},"
         "{\"effect\":\"Tone\",\"Red\":{\"gamma\":9}}]}]}" },
    { 0, HEAD OUT ",{\"id\":2,\"kind\":\"Effects\",\"effects\":["
         "{\"effect\":\"Blur\",\"amount\":1}]}]}" },
    { 0, HEAD OUT ",{\"id\":2,\"kind\":\"Effects\",\"effects\":[{}]}]}" },
    { 0, HEAD "{\"id\":1,\"kind\":\"Output\",\"inputs\":[2]}]}" },
    { 0, HEAD "{\"id\":1,\"kind\":\"Output\",\"inputs\":[null,null]}]}" },
    { 0, HEAD "{\"id\":1,\"kind\":\"Output\",\"inputs\":[2]},"
         "{\"id\":2,\"kind\":\"Seed\"}]}" },              /* unlike types */
    { 0, HEAD OUT ",{\"id\":2,\"kind\":\"Curve\",\"inputs\":[3]},"
         "{\"id\":3,\"kind\":\"Curve\",\"inputs\":[2]}]}" }, /* a loop */
    { 0, "{\"format\":\"other\",\"version\":1,\"nodes\":[" OUT "]}" },
    { 0, "{\"format\":\"wuss-texture\",\"version\":2,\"nodes\":[" OUT "]}" },
    { 0, "{\"format\":\"wuss-texture\",\"nodes\":[" OUT "]}" },
    { 0, HEAD OUT "],\"a\":\"\\x\"}" },
    { 0, HEAD OUT "],\"a\":\"\\u12\"}" },
    { 0, HEAD OUT "],\"a\":\"\\u0000\"}" },
    { 0, HEAD OUT "],\"a\":\"\n\"}" },
    { 0, HEAD OUT "],\"a\":\"" },
    { 0, HEAD OUT "],\"a\":-}" },
    { 0, HEAD OUT "],\"a\":1.}" },
    { 0, HEAD OUT "],\"a\":[[[[[[[[[[[[[[[[[[]]]]]]]]]]]]]]]]]]}" }
  };

  result_t        rc;
  char            path[DPTLIB_MAXPATH];
  texturing_ctx_t ctx;
  nodegraph_t    *graph;
  char           *text;
  size_t          size;
  rng_t           rng;
  size_t          i;
  size_t          at;
  char            was;

  text = NULL;
  memset(&ctx, 0, sizeof(ctx));
  ctx.forget = texturinggen_forget;
  if (!test_tmppath(path, sizeof(path), "wuss-texturing-bad.texture"))
    return result_TEST_FAILED;

  for (i = 0; i < NELEMS(cases); i++)
  {
    if (!texturinggen_spit(path, cases[i].text, strlen(cases[i].text)))
    {
      rc = result_TEST_FAILED;
      goto exit;
    }
    rc = texturing_load(path, &ctx, texturinggen_set, NULL, &graph);
    if (graph != NULL)
      nodegraph_destroy(graph);
    if ((rc == result_OK) != cases[i].good ||
        (rc == result_OK) != (graph != NULL))
    {
      printf("texturinggen: bad file %d gives %s\n", (int) i,
             wuss_result_string(rc));
      rc = result_TEST_FAILED;
      goto exit;
    }
  }

  /* bytes changed at random must not crash it, whatever it makes of them */
  rc = nodegraph_create(NULL, &graph);
  if (rc != result_OK)
    goto exit;
  rc = texturing_chain(graph, &ctx, 1, TEXTURING_KIND_CLOUDS, NULL,
                       (const texturing_tone_t *)
                       texturing_defaults[TEXTURING_NODE_TONE], 0);
  if (rc == result_OK)
    rc = texturing_node_add(graph, &ctx, TEXTURING_NODE_RAMP, NULL, 0, 0,
                            &(nodegraph_node_t) { 0 });
  if (rc == result_OK)
    rc = texturing_save(graph, texturinggen_get, path);
  nodegraph_destroy(graph);
  if (rc != result_OK)
    goto exit;
  text = texturinggen_slurp(path, &size);
  if (text == NULL)
  {
    rc = result_TEST_FAILED;
    goto exit;
  }
  rng_seed(&rng, SEED);
  for (i = 0; i < 400; i++)
  {
    at       = rng_xorshift32(&rng) % size;
    was      = text[at];
    text[at] = "\"\\[]{},:-0123456789null\0"[rng_xorshift32(&rng) % 24];
    if (!texturinggen_spit(path, text, i & 1 ? size : at + 1))
    {
      rc = result_TEST_FAILED;
      goto exit;
    }
    text[at] = was;
    if (texturing_load(path, &ctx, texturinggen_set, NULL, &graph) ==
        result_OK)
      nodegraph_destroy(graph);
  }

  rc = result_OK;
exit:
  free(text);
  (void) remove(path);
  return rc;

#undef OUT
#undef HEAD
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
    rc = texturinggen_normals(tiles);
  if (rc == result_OK)
    rc = texturinggen_regions(tiles);
  if (rc == result_OK)
    rc = texturinggen_expression(tiles);
  if (rc == result_OK)
    rc = texturinggen_warp(tiles);
  if (rc == result_OK)
    rc = texturinggen_move(tiles);
  if (rc == result_OK)
    rc = texturinggen_cells(tiles);
  if (rc == result_OK)
    rc = texturinggen_scatter(tiles);
  if (rc == result_OK)
    rc = texturinggen_tiles(tiles);
  if (rc == result_OK)
    rc = texturinggen_turbulence(tiles);
  if (rc == result_OK)
    rc = texturinggen_water(tiles);
  if (rc == result_OK)
    rc = texturinggen_caustics(tiles);
  if (rc == result_OK)
    rc = texturinggen_scratches(tiles);
  if (rc == result_OK)
    rc = texturinggen_erosion(tiles);
  if (rc == result_OK)
    rc = texturinggen_wind(tiles);
  if (rc == result_OK)
    rc = texturinggen_wrap(tiles);
  if (rc == result_OK)
    rc = texturinggen_seamless(tiles);
  if (rc == result_OK)
    rc = texturinggen_mute();
  if (rc == result_OK)
    rc = texturinggen_file();
  if (rc == result_OK)
    rc = texturinggen_bad_files();

exit:
  free(tiles);
  free(want);
  free(got);

  return rc == result_OK ? result_TEST_PASSED : rc;
}
