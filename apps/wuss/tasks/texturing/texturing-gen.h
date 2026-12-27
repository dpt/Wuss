/* wuss/tasks/texturing/texturing-gen.h -- texture generation as a node graph */

#ifndef TASKS_TEXTURING_GEN_H
#define TASKS_TEXTURING_GEN_H

#include <stdint.h>

#include "base/result.h"
#include "datastruct/nodegraph.h"
#include "framebuf/colour.h"
#include "framebuf/colourspace.h"
#include "framebuf/pixelfmt.h"

#include "../common/confdlg.h"

#include "texturing-expr.h"

/* Texture edge in pixels, as a power of two so that every lattice step is a
 * shift and a mask. */
#define TEXTURING_LOG2_SIZE 8
#define TEXTURING_SIZE      (1 << TEXTURING_LOG2_SIZE)
#define TEXTURING_NPIXELS   (TEXTURING_SIZE * TEXTURING_SIZE)

/* Most parameters any node has. Matches CONFDLG_MAX_ROWS. */
#define TEXTURING_NPARAMS 5

/* Node kinds: the generators, then the filters. */
enum
{
  TEXTURING_KIND_CLOUDS,
  TEXTURING_KIND_MARBLE,
  TEXTURING_KIND_WOOD,
  TEXTURING_KIND_CELLS,
  TEXTURING_KIND_STONE,
  TEXTURING_KIND_WEAVE,
  TEXTURING_KIND_VEINS,
  TEXTURING_KIND_CHECKS,
  TEXTURING_KIND_GRADIENT,
  TEXTURING_KIND_STRIPES,
  TEXTURING_KIND_DOTS,
  TEXTURING_KIND_BRICKS,
  TEXTURING_KIND_SCATTER,
  TEXTURING_KIND_TILES,
  TEXTURING_KIND_TURBULENCE,
  TEXTURING_KIND_WATER,
  TEXTURING_KIND_SCRATCHES,
  TEXTURING_NKINDS,
  TEXTURING_NODE_TONE = TEXTURING_NKINDS, /* grain, level; one input */
  TEXTURING_NODE_BLEND,                   /* amount; inputs A and B */
  TEXTURING_NODE_FILL,                    /* level; no inputs */
  TEXTURING_NODE_MATHS,                   /* operation; inputs A and B */
  TEXTURING_NODE_CURVE,                   /* values through a table */
  TEXTURING_NODE_RELIEF,                  /* inputs height and base */
  TEXTURING_NODE_WARP,                    /* values pushed about */
  TEXTURING_NODE_MOVE,                    /* values moved in a pattern */
  TEXTURING_NODE_CAUSTICS,                /* light bent by a height */
  TEXTURING_NODE_EROSION,                 /* a height worn by water */
  TEXTURING_NODE_WIND,                    /* values blown into streaks */
  TEXTURING_NODE_SEAMLESS,                /* an image made to tile */
  TEXTURING_NODE_NORMALS,                 /* values to a normal map */
  TEXTURING_NODE_REGIONS,                 /* an image varied in patches */
  TEXTURING_NODE_OUTPUT,                 /* an image into the pixels */
  TEXTURING_NODE_COLOURS,                 /* scheme; no inputs */
  TEXTURING_NODE_SEED,                    /* seed; no inputs */
  TEXTURING_NODE_COLOURISE,               /* values, scheme to an image */
  TEXTURING_NODE_EFFECTS,                 /* an image through effects */
  TEXTURING_NODE_PICTURE,                 /* an image from a file */
  TEXTURING_NODE_RAMP,                    /* stops to a scheme; no inputs */
  TEXTURING_NODE_EXPRESSION,              /* a formula; inputs A and B */
  TEXTURING_NNODES
};

/* Port types: a tile of unclamped values, a colour scheme (256 colours, one
 * per value), a seed and a tile of rgba8888 pixels. */
#define TEXTURING_TYPE_VALUES 0
#define TEXTURING_TYPE_SCHEME 1
#define TEXTURING_TYPE_SEED   2
#define TEXTURING_TYPE_IMAGE  3
#define TEXTURING_NTYPES      4

/* Colourise's input for the colour scheme, from a Colours or Ramp node. An
 * unlinked scheme input reads as the first scheme. */
#define TEXTURING_COLOURISE_SCHEME 1

/* Most stops a Ramp node holds. */
#define TEXTURING_RAMP_MAX_STOPS 16

/* The seed input of a generator, and of a Tone for its grain. An unlinked
 * seed input reads as zero. */
#define TEXTURING_GENERATOR_SEED 0
#define TEXTURING_TONE_SEED      1

/* Warp's inputs after its values: the seed of its own noise, and values to
 * push by instead of that noise. */
#define TEXTURING_WARP_SEED         1
#define TEXTURING_WARP_DISPLACEMENT 2

/* Erosion and Wind's seed input. */
#define TEXTURING_WEAR_SEED 1

/* Regions's inputs after its image: values to find the regions in, instead of
 * that image, and the seed of the changes. */
#define TEXTURING_REGIONS_VALUES 1
#define TEXTURING_REGIONS_SEED   2

/* Expression's seed input, after its A and B, for its formula's noise. */
#define TEXTURING_EXPRESSION_SEED 2

/* Cells's modes, its params[4]. A pixel's gap is how much further its second
 * nearest point is than its nearest, 0 on the border between two cells. */
enum
{
  TEXTURING_CELLS_DISTANCE,  /* squared, to the nearest point */
  TEXTURING_CELLS_FLAT,      /* one value for each cell */
  TEXTURING_CELLS_FLAGSTONE, /* the gap's root: flat stones, thin joints */
  TEXTURING_CELLS_SPOTS,     /* the least gap of three sizes of cell */
  TEXTURING_CELLS_VEIN,      /* bright borders only */
  TEXTURING_CELLS_WIRES,     /* the same, by Manhattan distance */
  TEXTURING_NCELLS
};

/* Scatter's shapes, its params[3]. */
enum
{
  TEXTURING_SCATTER_CONE,
  TEXTURING_SCATTER_DOME,
  TEXTURING_SCATTER_STAR, /* four thin points */
  TEXTURING_SCATTER_RING,
  TEXTURING_NSCATTERS
};

/* What Scatter gives where shapes overlap, its params[4]. */
enum
{
  TEXTURING_OVERLAP_HIGHEST,
  TEXTURING_OVERLAP_SUM,
  TEXTURING_NOVERLAPS
};

/* Tiles's shapes, its params[4]. */
enum
{
  TEXTURING_TILES_HEXAGONS,
  TEXTURING_TILES_TRIANGLES,
  TEXTURING_TILES_SCALES, /* each row hangs over the next */
  TEXTURING_NTILES
};

/* Maths's operations, its params[0]. Values run 0..255, so those that
 * multiply scale their products back into that range. Overlay, Hard light,
 * Dodge and Burn change A by B, and clamp both first. */
enum
{
  TEXTURING_MATHS_ADD,
  TEXTURING_MATHS_SUBTRACT,
  TEXTURING_MATHS_MULTIPLY,
  TEXTURING_MATHS_SCREEN,
  TEXTURING_MATHS_DIFFERENCE,
  TEXTURING_MATHS_MIN,
  TEXTURING_MATHS_MAX,
  TEXTURING_MATHS_AVERAGE,
  TEXTURING_MATHS_ADD_WRAP,   /* the sum modulo 256 */
  TEXTURING_MATHS_OVERLAY,    /* Multiply where A is dark, else Screen */
  TEXTURING_MATHS_HARD_LIGHT, /* the same, but where B is dark */
  TEXTURING_MATHS_DODGE,      /* A brightened by B */
  TEXTURING_MATHS_BURN,       /* A darkened by the lack of B */
  TEXTURING_NMATHS
};

/* Curve's shapes, its params[0]. Each is one period over values 0..255 and
 * stays in that range. */
enum
{
  TEXTURING_CURVE_SAWTOOTH,
  TEXTURING_CURVE_TRIANGLE,
  TEXTURING_CURVE_SINE,
  TEXTURING_CURVE_BELL,  /* a narrow peak over a broad floor */
  TEXTURING_CURVE_ROUND, /* a broad arch between narrow grooves */
  TEXTURING_CURVE_STEPS, /* four flat levels */
  TEXTURING_NCURVES
};

/* Warp's directions, its params[3]. */
enum
{
  TEXTURING_WARP_BOTH,
  TEXTURING_WARP_ACROSS,
  TEXTURING_WARP_DOWN,
  TEXTURING_NWARPS
};

/* Move's modes, its params[0]. Each tiles if its input does, and Mirror and
 * Kaleidoscope tile whatever their input. */
enum
{
  TEXTURING_MOVE_MIRROR,       /* across and down */
  TEXTURING_MOVE_TURN,         /* by quarter turns */
  TEXTURING_MOVE_TWIRL,        /* whirlpools, still at their rims */
  TEXTURING_MOVE_WAVE,         /* across and down */
  TEXTURING_MOVE_KALEIDOSCOPE, /* Mirror, and along the diagonals too */
  TEXTURING_NMOVES
};

/* Seamless's methods, its params[0]. */
enum
{
  TEXTURING_SEAMLESS_SHIFT,   /* hide the edges under a copy moved half way */
  TEXTURING_SEAMLESS_STRETCH, /* overlap opposite edges, stretch the rest */
  TEXTURING_NSEAMLESSES
};

/* Tone's parameters, laid out as a node's params[]: per-pixel grain, the
 * noise amplitude it adds to a value, and a level added to every value. */
typedef struct texturing_tone
{
  int grain; /* amplitude, 0..TEXTURING_GRAIN_MAX */
  int level;
}
texturing_tone_t;

#define TEXTURING_GRAIN_MAX 128

/* Run an Effects node's effects, kept in its client, over in into out. */
typedef result_t (texturing_effect_fn_t)(void                      *client,
                                         const pixelfmt_rgba8888_t *in,
                                         pixelfmt_rgba8888_t       *out);

/* Free an Effects node's client, as the node goes. */
typedef void (texturing_forget_fn_t)(void *client);

/* What every node of one graph shares: the pixels the Output node writes,
 * and the hooks behind Effects nodes. With effect NULL, an Effects node
 * passes its image through. */
typedef struct texturing_ctx
{
  pixelfmt_rgba8888_t   *pixels; /* TEXTURING_NPIXELS */
  texturing_effect_fn_t *effect;
  texturing_forget_fn_t *forget;
}
texturing_ctx_t;

/* A node's state. Its output is values[], unclamped, so a level added
 * downstream sees what a clamp would have lost, for Colourise and Effects
 * an image, or for Colours and Ramp a palette. An Effects node's client is
 * set by the task. A Ramp node keeps its stops, in order of position, and an
 * Expression its formula, which always compiles. */
typedef struct texturing_node
{
  const texturing_ctx_t *ctx;
  int                    kind;
  int                    params[TEXTURING_NPARAMS];
  int                    muted; /* pass an input through, unprocessed */
  int                    used;  /* set by texturing_mark_used */
  void                  *client;
  colour_stop_t          stops[TEXTURING_RAMP_MAX_STOPS];
  int                    nstops;
  colourspace_blend_t    blend; /* the model a Ramp's stops blend through */
  char                   formula[TEXTURING_FORMULA_SIZE];
  union
  {
    int                 values[TEXTURING_NPIXELS];
    pixelfmt_rgba8888_t image[TEXTURING_NPIXELS];
    colour_t            palette[256];
  }
  out;
}
texturing_node_t;

/* A colour scheme, as 0xRRGGBB. A smooth scheme ramps through its first
 * three stops at values 0, 128 and 255. A stepped scheme maps each fifth of
 * the value range to one of its five stops exactly, giving the few close
 * tones of the RISC OS desktop textures; grain then speckles between
 * them. */
typedef struct texturing_scheme
{
  const char  *name;
  int          stepped;
  unsigned int stops[5];
}
texturing_scheme_t;

#define TEXTURING_NSCHEMES 23

/* The stepped schemes come first, then the smooth ones. */
#define TEXTURING_NSTEPPED 9

/* The first smooth scheme, which a new Colours node starts on. */
#define TEXTURING_SCHEME_SKY TEXTURING_NSTEPPED

extern const texturing_scheme_t texturing_schemes[TEXTURING_NSCHEMES];

/* Fill palette[] with scheme's colour for each value 0..255. */
void texturing_palette(int scheme, colour_t palette[256]);

/* A preset: a generator and its parameters, the tone and a colour scheme. */
typedef struct texturing_preset
{
  const char      *name;
  int              kind;
  int              params[TEXTURING_NPARAMS];
  texturing_tone_t tone;
  int              scheme;
}
texturing_preset_t;

extern const char              *texturing_node_names[TEXTURING_NNODES];
extern const int                texturing_defaults[TEXTURING_NNODES]
                                                  [TEXTURING_NPARAMS];
extern const texturing_preset_t texturing_presets[];
extern const int                texturing_npresets;

/* The kinds whose parameters are dialogue rows: all those before Output. */
#define TEXTURING_NCONFS TEXTURING_NODE_OUTPUT

/* Each such kind's parameters: their names, their ranges and their places in
 * params[]. A kind with fewer than TEXTURING_NPARAMS ends at a NULL label. */
extern const confdlg_row_t texturing_rows[TEXTURING_NCONFS][TEXTURING_NPARAMS];

/* Add a node of kind with params (or the kind's defaults if NULL) at x,y. */
result_t texturing_node_add(nodegraph_t           *graph,
                            const texturing_ctx_t *ctx,
                            int                    kind,
                            const int             *params,
                            int                    x,
                            int                    y,
                            nodegraph_node_t      *node);

/* Load the PNG or JPEG at path into a Picture node, resampled to fill the
 * tile and made opaque. Until a load succeeds the node gives flat grey. On
 * failure the node keeps what it had. The caller dirties the node. */
result_t texturing_picture_load(texturing_node_t *n, const char *path);

/* Give an Expression node formula. If it does not compile, the node keeps what
 * it had: see texturing_expr_compile for bad. The caller dirties the node. */
result_t texturing_formula_set(texturing_node_t *n,
                               const char       *formula,
                               const char      **bad);

/* The node's state, as passed to texturing_node_add. */
texturing_node_t *texturing_node(nodegraph_t *graph, nodegraph_node_t node);

/* Make to, a new node, a copy of from, of the same kind, but for its client.
 * The caller links it up. */
void texturing_node_copy(texturing_node_t *to, const texturing_node_t *from);

/* Non-zero if a node of kind can be muted: it has an input of its output's
 * type to pass through. */
int texturing_can_mute(int kind);

/* Set each node's used to whether an Output depends on it. Return how many
 * nodes none does. */
int texturing_mark_used(nodegraph_t *graph);

/* Empty graph and fill it with a generator of kind feeding a Tone feeding a
 * Colourise feeding the Output, a Seed node of seed feeding the generator
 * and the Tone, and a Colours node of scheme feeding the Colourise. */
result_t texturing_chain(nodegraph_t            *graph,
                         const texturing_ctx_t  *ctx,
                         uint32_t                seed,
                         int                     kind,
                         const int              *params,
                         const texturing_tone_t *tone,
                         int                     scheme);

/* Dirty every node, as after a parameter change. */
void texturing_dirty_all(nodegraph_t *graph);

/* The texture straight from a kind and a tone, without a graph, as before
 * the graph: kept as the reference the graph's output is tested against. */
result_t texturing_reference(uint32_t                seed,
                             int                     kind,
                             const int              *params,
                             const texturing_tone_t *tone,
                             unsigned char          *pixels);

#endif /* TASKS_TEXTURING_GEN_H */
