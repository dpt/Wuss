/* wuss/tasks/texturing/texturing-gen.c -- texture generation as a node graph */

#include <math.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>

#ifdef FORTIFY
#include "fortify/fortify.h"
#endif

#include "base/result.h"
#include "base/utils.h"
#include "datastruct/nodegraph.h"
#include "framebuf/bitmap.h"
#include "framebuf/tonemap.h"
#include "geom/size.h"
#include "utils/rng.h"

#include "texturing-gen.h"

/* Lattice cells across the tile in the coarsest octave of the noise behind
 * Stone and Weave's broad patches (log2). */
#define TEXTURING_LOG2_BASE 2

const char *texturing_node_names[TEXTURING_NNODES] =
{
  "Clouds", "Marble", "Wood", "Cells", "Stone", "Weave", "Veins", "Checks",
  "Gradient", "Stripes", "Dots", "Bricks", "Scatter", "Tiles", "Turbulence",
  "Water", "Scratches", "Tone", "Blend", "Fill", "Maths", "Curve", "Relief",
  "Warp", "Move", "Caustics", "Erosion", "Wind", "Seamless", "Normals",
  "Regions", "Output", "Colours", "Seed", "Colourise", "Effects", "Picture",
  "Ramp", "Expression"
};

/* Each node's parameters are ints in its params[], edited by the dialogue
 * for its kind. A "Scale" is the log2 of the lattice cells across the tile,
 * so higher is finer; every lattice is a power of two and every band count
 * a whole number, so the texture always tiles. Percentages are turned into
 * 8.8 multipliers once per evaluation, not divided per pixel. */
#define TEXTURING_PARAM(i) ((i) * sizeof(int))

/* Cells's modes, in TEXTURING_CELLS_* order */
static const char *const texturing_cells_names[TEXTURING_NCELLS] =
{
  "Distance", "Flat", "Flagstone", "Spots", "Vein", "Wires"
};

/* Scatter's shapes, in TEXTURING_SCATTER_* order */
static const char *const texturing_scatter_names[TEXTURING_NSCATTERS] =
{
  "Cone", "Dome", "Star", "Ring"
};

/* Scatter's overlaps, in TEXTURING_OVERLAP_* order */
static const char *const texturing_overlap_names[TEXTURING_NOVERLAPS] =
{
  "Highest", "Sum"
};

/* Tiles's shapes, in TEXTURING_TILES_* order */
static const char *const texturing_tiles_names[TEXTURING_NTILES] =
{
  "Hexagons", "Triangles", "Scales"
};

/* Maths's operations, in TEXTURING_MATHS_* order */
static const char *const texturing_maths_names[TEXTURING_NMATHS] =
{
  "Add", "Subtract", "Multiply", "Screen", "Difference", "Min", "Max",
  "Average", "Add wrap", "Overlay", "Hard light", "Dodge", "Burn"
};

/* Curve's shapes, in TEXTURING_CURVE_* order */
static const char *const texturing_curve_names[TEXTURING_NCURVES] =
{
  "Sawtooth", "Triangle", "Sine", "Bell", "Round", "Steps"
};

/* Warp's directions, in TEXTURING_WARP_* order */
static const char *const texturing_warp_names[TEXTURING_NWARPS] =
{
  "Both", "Across", "Down"
};

/* Move's modes, in TEXTURING_MOVE_* order, short enough to fit a node */
static const char *const texturing_move_names[TEXTURING_NMOVES] =
{
  "Mirror", "Turn", "Twirl", "Wave", "Kaleido"
};

/* Seamless's methods, in TEXTURING_SEAMLESS_* order */
static const char *const texturing_seamless_names[TEXTURING_NSEAMLESSES] =
{
  "Shift", "Stretch"
};

const confdlg_row_t texturing_rows[TEXTURING_NCONFS][TEXTURING_NPARAMS] =
{
  { /* Clouds */
    { "Scale",      1,   5, 0, TEXTURING_PARAM(0) },
    { "Contrast",  25, 400, 0, TEXTURING_PARAM(1) },
    { "Detail",     1,   7, 0, TEXTURING_PARAM(2) },
    /* pixels the coordinates are pushed about by a second noise */
    { "Warp",       0,  32, 0, TEXTURING_PARAM(3) }
  },
  { /* Marble */
    { "Scale",      1,   5, 0, TEXTURING_PARAM(0) },
    { "Veins",      1,  16, 0, TEXTURING_PARAM(1) },
    { "Turbulence", 0,  16, 0, TEXTURING_PARAM(2) },
    /* veins crossed per tile height, tilting them */
    { "Slant",     -8,   8, 0, TEXTURING_PARAM(3) }
  },
  { /* Wood */
    { "Scale",      1,   5, 0, TEXTURING_PARAM(0) },
    { "Rings",      2,  32, 0, TEXTURING_PARAM(1) },
    { "Roughness",  0,  16, 0, TEXTURING_PARAM(2) },
    { "Detail",     1,   7, 0, TEXTURING_PARAM(3) }
  },
  { /* Cells */
    { "Scale",      1,   5, 0, TEXTURING_PARAM(0) },
    { "Contrast",  25, 400, 0, TEXTURING_PARAM(1) },
    /* how far each point strays from its cell's centre, % */
    { "Jitter",     0, 100, 0, TEXTURING_PARAM(2) },
    /* blend toward dark cell edges, %, in the Distance and Flat modes */
    { "Edges",      0, 100, 0, TEXTURING_PARAM(3) },
    { "Mode",       0, TEXTURING_NCELLS - 1, 0, TEXTURING_PARAM(4),
      texturing_cells_names }
  },
  { /* Stone */
    { "Scale",      3,   6, 0, TEXTURING_PARAM(0) },
    { "Relief",     0, 400, 0, TEXTURING_PARAM(1) },
    { "Patches",    0, 100, 0, TEXTURING_PARAM(2) },
    /* degrees clockwise from the top that the light comes from */
    { "Light",      0, 315, 45, TEXTURING_PARAM(3) },
    /* strength of the lit slopes against the shaded ones, %: 0 leaves
     * only shadows, cut into a flat surface */
    { "Highlights", 0, 100, 0, TEXTURING_PARAM(4) }
  },
  { /* Weave: Thread is the log2 of the thread width in pixels */
    { "Thread",     2,   5, 0, TEXTURING_PARAM(0) },
    { "Relief",     0, 400, 0, TEXTURING_PARAM(1) },
    { "Wobble",     0,  16, 0, TEXTURING_PARAM(2) },
    /* plain, twill or basket */
    { "Pattern",    0,   2, 0, TEXTURING_PARAM(3) }
  },
  { /* Veins */
    { "Scale",      3,   6, 0, TEXTURING_PARAM(0) },
    /* how far from its middle the noise may be and still draw a vein */
    { "Width",      2,  40, 0, TEXTURING_PARAM(1) },
    /* log2 of how much finer the lattice is across the diagonal than
     * along it, 0 for veins that run every way */
    { "Stretch",    0,   3, 0, TEXTURING_PARAM(2) },
    /* fine dark mottling between the veins, % */
    { "Dark",       0, 100, 0, TEXTURING_PARAM(3) }
  },
  { /* Checks: log2 of the squares across, and the two squares' values */
    { "Scale",      1,   6, 0, TEXTURING_PARAM(0) },
    { "Low",        0, 255, 0, TEXTURING_PARAM(1) },
    { "High",       0, 255, 0, TEXTURING_PARAM(2) }
  },
  { /* Gradient: ramps up and back across and down the tile, so a nonzero
     * Down tilts them, and the values at either end of a ramp */
    { "Across",    -8,   8, 0, TEXTURING_PARAM(0) },
    { "Down",      -8,   8, 0, TEXTURING_PARAM(1) },
    { "Low",        0, 255, 0, TEXTURING_PARAM(2) },
    { "High",       0, 255, 0, TEXTURING_PARAM(3) }
  },
  { /* Stripes: stripes across and down the tile, as Gradient's ramps, the
     * High part of each, %, and the two values */
    { "Across",    -8,   8, 0, TEXTURING_PARAM(0) },
    { "Down",      -8,   8, 0, TEXTURING_PARAM(1) },
    { "Width",      5,  95, 0, TEXTURING_PARAM(2) },
    { "Low",        0, 255, 0, TEXTURING_PARAM(3) },
    { "High",       0, 255, 0, TEXTURING_PARAM(4) }
  },
  { /* Dots: log2 of the dots across, the radius against half the spacing,
     * %, the part of it that fades, %, and whether odd rows move on half a
     * dot */
    { "Scale",      1,   6, 0, TEXTURING_PARAM(0) },
    { "Size",      10, 100, 0, TEXTURING_PARAM(1) },
    { "Softness",   0, 100, 0, TEXTURING_PARAM(2) },
    { "Stagger",    0,   1, 0, TEXTURING_PARAM(3) }
  },
  { /* Bricks: log2 of the courses down and the bricks across, the mortar in
     * pixels, and how far each brick's shade varies, % */
    { "Courses",    1,   5, 0, TEXTURING_PARAM(0) },
    { "Bricks",     1,   5, 0, TEXTURING_PARAM(1) },
    { "Mortar",     0,   8, 0, TEXTURING_PARAM(2) },
    { "Shade",      0, 100, 0, TEXTURING_PARAM(3) }
  },
  { /* Scatter: log2 of the shapes across, the largest radius against their
     * average spacing, %, how far each one's size and height fall short of
     * the most, %, the shape, and what overlapping shapes give */
    { "Scale",      1,   6, 0, TEXTURING_PARAM(0) },
    { "Size",      10, 100, 0, TEXTURING_PARAM(1) },
    { "Variation",  0, 100, 0, TEXTURING_PARAM(2) },
    { "Shape",      0, TEXTURING_NSCATTERS - 1, 0, TEXTURING_PARAM(3),
      texturing_scatter_names },
    { "Overlap",    0, TEXTURING_NOVERLAPS - 1, 0, TEXTURING_PARAM(4),
      texturing_overlap_names }
  },
  { /* Tiles: shapes across, pairs of rows down, the line between shapes in
     * pixels, the part of the way to a shape's middle that fades, %, and the
     * shape */
    { "Across",     1,  32, 0, TEXTURING_PARAM(0) },
    { "Down",       1,  16, 0, TEXTURING_PARAM(1) },
    { "Line",       0,  16, 0, TEXTURING_PARAM(2) },
    { "Softness",   0, 100, 0, TEXTURING_PARAM(3) },
    { "Shape",      0, TEXTURING_NTILES - 1, 0, TEXTURING_PARAM(4),
      texturing_tiles_names }
  },
  { /* Turbulence: Bands is how many times the values rise and fall, and Warp
     * the furthest, in pixels, that the first octave pushes the next */
    { "Scale",      1,   5, 0, TEXTURING_PARAM(0) },
    { "Bands",      1,  16, 0, TEXTURING_PARAM(1) },
    { "Warp",       0, 128, 0, TEXTURING_PARAM(2) },
    { "Detail",     1,   7, 0, TEXTURING_PARAM(3) }
  },
  { /* Water: how many drops, how far their rings reach, % of half the tile,
     * the rings of each, their height, %, and how far out they have moved, in
     * 256ths of a ring */
    { "Drops",      1,  64, 0, TEXTURING_PARAM(0) },
    { "Size",      10, 100, 0, TEXTURING_PARAM(1) },
    { "Rings",      1,  16, 0, TEXTURING_PARAM(2) },
    { "Strength",   0, 400, 0, TEXTURING_PARAM(3) },
    { "Phase",      0, 255, 0, TEXTURING_PARAM(4) }
  },
  { /* Scratches: how many, the length of the longest, % of the tile, their
     * width in pixels, the way they run, degrees clockwise from upright, and
     * the most that each turns from it, degrees */
    { "Number",     1, 1000, 0, TEXTURING_PARAM(0) },
    { "Length",     1, 100, 0, TEXTURING_PARAM(1) },
    { "Width",      1,  16, 0, TEXTURING_PARAM(2) },
    { "Angle",      0, 180, 0, TEXTURING_PARAM(3) },
    { "Spread",     0,  90, 0, TEXTURING_PARAM(4) }
  },
  { /* Tone: the grain's amplitude, and a level added to every value, which
     * moves a stepped scheme's balance between its tones */
    { "Grain",      0, TEXTURING_GRAIN_MAX, 0,
      offsetof(texturing_tone_t, grain) },
    { "Level",    -64,  64, 0, offsetof(texturing_tone_t, level) }
  },
  { /* Blend: how much of B to mix into A, % */
    { "Amount",     0, 100, 0, TEXTURING_PARAM(0) }
  },
  { /* Fill: one value everywhere, so one colour of the scheme */
    { "Level",      0, 255, 0, TEXTURING_PARAM(0) }
  },
  { /* Maths: its label short enough to fit a node beside any of its names */
    { "Mode",       0, TEXTURING_NMATHS - 1, 0, TEXTURING_PARAM(0),
      texturing_maths_names }
  },
  { /* Curve: a shape, how many times it repeats over 0..255 and how far its
     * start moves, then a bias and a gain, %, 50 for no change */
    { "Shape",      0, TEXTURING_NCURVES - 1, 0, TEXTURING_PARAM(0),
      texturing_curve_names },
    { "Repeats",    1,  16, 0, TEXTURING_PARAM(1) },
    { "Shift",      0, 255, 0, TEXTURING_PARAM(2) },
    { "Bias",       0, 100, 0, TEXTURING_PARAM(3) },
    { "Gain",       0, 100, 0, TEXTURING_PARAM(4) }
  },
  { /* Relief: how strongly the slopes show, %, Stone's Light and Highlights,
     * and the pixels from each one to those its slope is taken between */
    { "Depth",      0, 400, 0, TEXTURING_PARAM(0) },
    { "Light",      0, 315, 45, TEXTURING_PARAM(1) },
    { "Highlights", 0, 100, 0, TEXTURING_PARAM(2) },
    { "Size",       1,   8, 0, TEXTURING_PARAM(3) }
  },
  { /* Warp: the furthest a pixel moves, the noise that moves it, unused once
     * the displacement input is linked, and which ways */
    { "Amount",     0,  64, 0, TEXTURING_PARAM(0) },
    { "Scale",      1,   5, 0, TEXTURING_PARAM(1) },
    { "Detail",     1,   7, 0, TEXTURING_PARAM(2) },
    { "Direction",  0, TEXTURING_NWARPS - 1, 0, TEXTURING_PARAM(3),
      texturing_warp_names }
  },
  { /* Move: the mode, how far Twirl turns, % of a full turn, and Wave pushes,
     * % of a quarter of the tile, the copies of the pattern across the tile or
     * Turn's quarter turns, and where Wave starts, in 256ths of a wave, or how
     * far into its input Mirror and Kaleidoscope read, in pixels */
    { "Mode",       0, TEXTURING_NMOVES - 1, 0, TEXTURING_PARAM(0),
      texturing_move_names },
    { "Amount",  -100, 100, 0, TEXTURING_PARAM(1) },
    { "Repeats",    1,  16, 0, TEXTURING_PARAM(2) },
    { "Phase",      0, 255, 0, TEXTURING_PARAM(3) }
  },
  { /* Caustics: how far the slopes bend the light, %, how bright it is, %,
     * and how many times it is blurred */
    { "Depth",      0, 400, 0, TEXTURING_PARAM(0) },
    { "Brightness", 25, 400, 0, TEXTURING_PARAM(1) },
    { "Softness",   0,  16, 0, TEXTURING_PARAM(2) }
  },
  { /* Erosion: how many drops of water run down the height, in thousands, the
     * most that each wears off a pixel, % of one value, the most steps that it
     * runs, and how much it strays from the way down, % */
    { "Drops",      0, 100, 0, TEXTURING_PARAM(0) },
    { "Depth",      0, 400, 0, TEXTURING_PARAM(1) },
    { "Distance",   1, 200, 0, TEXTURING_PARAM(2) },
    { "Wander",     0, 100, 0, TEXTURING_PARAM(3) }
  },
  { /* Wind: the longest streak in pixels, how bright they are, %, and the way
     * it blows, degrees clockwise from up the tile */
    { "Length",     0, 128, 0, TEXTURING_PARAM(0) },
    { "Strength",   0, 100, 0, TEXTURING_PARAM(1) },
    { "Angle",      0, 359, 0, TEXTURING_PARAM(2) }
  },
  { /* Seamless: the method, the strip along the edges that it mixes, as a
     * percentage of the side, and the part of the strip that fades, % */
    { "Method",     0, TEXTURING_NSEAMLESSES - 1, 0, TEXTURING_PARAM(0),
      texturing_seamless_names },
    { "Border",     1,  50, 0, TEXTURING_PARAM(1) },
    { "Softness",   0, 100, 0, TEXTURING_PARAM(2) }
  },
  { /* Normals: how steep the slopes are, %, and whether green is light where
     * the surface faces down the tile, not up it */
    { "Strength",   0, 400, 0, TEXTURING_PARAM(0) },
    { "Swap green", 0,   1, 0, TEXTURING_PARAM(1) }
  },
  { /* Regions: how far a pixel may differ from the first of its region, then
     * the most that a region's image moves, % of half the tile, its hue turns,
     * degrees, and its brightness changes, % */
    { "Tolerance",  0, 255, 0, TEXTURING_PARAM(0) },
    { "Shift",      0, 100, 0, TEXTURING_PARAM(1) },
    { "Turn",       0, 180, 0, TEXTURING_PARAM(2) },
    { "Light",      0, 100, 0, TEXTURING_PARAM(3) }
  }
};

const texturing_scheme_t texturing_schemes[TEXTURING_NSCHEMES] =
{
  /* stepped first, then smooth: the menu lists them by colour depth */
  /* the 16-colour desktop's greys */
  { "Desktop", 1, { 0x333333, 0x555555, 0x777777, 0x999999, 0xBBBBBB } },
  /* 4-bit greys, darker */
  { "Grey 16", 1, { 0x222222, 0x444444, 0x666666, 0x888888, 0xAAAAAA } },
  { "Linen",   1, { 0x6E6450, 0x8A806A, 0xA69C84, 0xC2B89E, 0xDDD4BA } },
  { "Denim",   1, { 0x1E2C44, 0x2E4060, 0x40567C, 0x566E96, 0x7088AE } },
  { "Sage",    1, { 0x3C4836, 0x52604A, 0x6A7A60, 0x849678, 0xA0B294 } },
  { "Clay",    1, { 0x5A2E1E, 0x74402C, 0x8E543C, 0xA86C50, 0xC28866 } },
  { "Lilac",   1, { 0x4A3C5E, 0x605078, 0x786892, 0x9282AC, 0xAEA0C6 } },
  { "Ochre",   1, { 0x6A4C10, 0x86621C, 0xA27C2C, 0xBC9640, 0xD6B25C } },
  { "Teal",    1, { 0x123C3C, 0x1C5252, 0x286A6A, 0x388484, 0x4CA0A0 } },
  { "Sky",     0, { 0x1E4FA0, 0x7FB0E8, 0xFFFFFF } },
  { "Slate",   0, { 0x202020, 0x808078, 0xE8E8E0 } },
  { "Wood",    0, { 0x3A1E0C, 0x8A5528, 0xD8A868 } },
  { "Lava",    0, { 0x000000, 0xC02000, 0xFFE040 } },
  { "Moss",    0, { 0x102008, 0x4A7A20, 0xC8E088 } },
  { "Ice",     0, { 0x002838, 0x40A0C0, 0xF0FFFF } },
  { "Sand",    0, { 0x5A4020, 0xC8A060, 0xFFF0C8 } },
  { "Rust",    0, { 0x200800, 0x8A3410, 0xE0A060 } },
  { "Copper",  0, { 0x281008, 0xB06030, 0xFFD0A0 } },
  { "Gold",    0, { 0x301800, 0xC09020, 0xFFF8B0 } },
  { "Rose",    0, { 0x400818, 0xC05070, 0xFFE0E8 } },
  { "Plum",    0, { 0x180818, 0x6A2A6A, 0xE0B0E0 } },
  { "Ocean",   0, { 0x000818, 0x084878, 0x60D0C8 } },
  { "Toxic",   0, { 0x000000, 0x308000, 0xE0FF40 } }
};

const int texturing_defaults[TEXTURING_NNODES][TEXTURING_NPARAMS] =
{
  { 2, 100,   7,   0      }, /* Clouds */
  { 2,   4,   4,   0      }, /* Marble */
  { 2,  16,   4,   7      }, /* Wood */
  { 3, 100, 100,   0, TEXTURING_CELLS_DISTANCE }, /* Cells */
  { 5, 100,  25, 315, 100 }, /* Stone */
  { 3, 100,   4,   0      }, /* Weave */
  { 6,  30,   0,  60      }, /* Veins */
  { 3,  64, 192           }, /* Checks */
  { 1,   0,   0, 255      }, /* Gradient */
  { 4,   0,  50,   0, 255 }, /* Stripes */
  { 3,  60,  20,   1      }, /* Dots */
  { 4,   2,   2,  25      }, /* Bricks */
  { 3,  80,  50, TEXTURING_SCATTER_DOME, TEXTURING_OVERLAP_HIGHEST },
                             /* Scatter */
  { 7,   4,   3,  20, TEXTURING_TILES_HEXAGONS }, /* Tiles */
  { 2,   4,  64,   4      }, /* Turbulence */
  { 8, 100,   6,  50,   0 }, /* Water */
  { 150, 30,  2,  60,  20 }, /* Scratches */
  { 48,  0                }, /* Tone: grain, level */
  { 50                    }, /* Blend: amount, % of B */
  { 128                   }, /* Fill: level */
  { TEXTURING_MATHS_ADD   }, /* Maths: operation */
  { TEXTURING_CURVE_SINE, 1, 0, 50, 50 }, /* Curve */
  { 100, 315, 100,   1      }, /* Relief */
  { 32,   2,   4, TEXTURING_WARP_BOTH }, /* Warp */
  { TEXTURING_MOVE_KALEIDOSCOPE, 25, 1, 0 }, /* Move */
  { 25, 150,   4           }, /* Caustics */
  { 60, 200,  90,  25      }, /* Erosion */
  { 40, 100,  90           }, /* Wind */
  { TEXTURING_SEAMLESS_STRETCH, 15, 100 }, /* Seamless */
  { 100,   0                }, /* Normals */
  { 16,   0,  10,  25      }, /* Regions */
  { 0                     }, /* Output */
  { TEXTURING_SCHEME_SKY  }, /* Colours: scheme */
  { 0                     }, /* Seed: seed, as an int */
  { 0                     }, /* Colourise */
  { 0                     }, /* Effects: the task's client holds them */
  { 0                     }, /* Picture: non-zero once loaded */
  { 0                     }, /* Ramp: the node's stops hold it */
  { 0                     }  /* Expression: the node's formula holds it */
};

/* Presets: a kind and its parameters, the tone and a scheme, sorted by name.
 * Granite, Pebbled, Plaster, Rough, Streaked and Veined follow the RISC OS
 * desktop textures, on stepped schemes. Reseeding keeps the look. The task's
 * menu holds at most 16. */
const texturing_preset_t texturing_presets[] =
{
  { "Canvas",   TEXTURING_KIND_WEAVE,  { 2,  80,  2,   0      }, { 24,  0 }, 2 },
  { "Gingham",  TEXTURING_KIND_CHECKS, { 4,  70, 190          }, { 12,  0 }, 19 },
  { "Granite",  TEXTURING_KIND_CLOUDS, { 5,  60,  3,   0      }, { 32,  0 }, 0 },
  { "Lava",     TEXTURING_KIND_CELLS,  { 3, 150, 80,  70      }, { 12,  0 }, 12 },
  { "Marble",   TEXTURING_KIND_MARBLE, { 2,   5,  6,   2      }, {  8,  0 }, 10 },
  { "Masonry",  TEXTURING_KIND_BRICKS, { 3,   2,  2,  40      }, { 24,  0 }, 16 },
  { "Oak",      TEXTURING_KIND_WOOD,   { 1,  24,  2,   3      }, { 16,  0 }, 11 },
  { "Pebbled",  TEXTURING_KIND_STONE,  { 6, 100,  0, 315, 100 }, { 20,  0 }, 0 },
  { "Plaster",  TEXTURING_KIND_VEINS,  { 6,  30,  0,  60      }, { 20,  0 }, 0 },
  { "Polka",    TEXTURING_KIND_DOTS,   { 3,  50, 15,   1      }, {  0,  0 }, 21 },
  { "Rough",    TEXTURING_KIND_STONE,  { 6, 250, 25, 315,   0 }, { 40, 16 }, 1 },
  { "Streaked", TEXTURING_KIND_VEINS,  { 4,  14,  2,  70      }, { 24, -4 }, 0 },
  { "Tweed",    TEXTURING_KIND_WEAVE,  { 3, 120,  4,   1      }, { 40,  0 }, 4 },
  { "Veined",   TEXTURING_KIND_VEINS,  { 4,   3,  0,   0      }, { 48, 30 }, 1 }
};

const int texturing_npresets = (int) NELEMS(texturing_presets);

/* Weave patterns: which thread lies on top in each thread-wide square. */
enum
{
  TEXTURING_PATTERN_PLAIN,  /* alternate every square: a checkerboard */
  TEXTURING_PATTERN_TWILL,  /* over two, under two, stepping each row */
  TEXTURING_PATTERN_BASKET  /* plain, but in pairs of threads */
};

/* Light directions, as Stone's Light / 45: the step toward the light. */
static const signed char texturing_light[8][2] =
{
  {  0, -1 }, {  1, -1 }, {  1,  0 }, {  1,  1 },
  {  0,  1 }, { -1,  1 }, { -1,  0 }, { -1, -1 }
};

/* ----------------------------------------------------------------------- */

/* Bilinear smooth value noise, 0..255, on a 2^log2n lattice across the
 * tile. */
static int texturing_noise(uint32_t seed, int x, int y, int log2n)
{
  return rng_noise2d(seed, x, y, TEXTURING_LOG2_SIZE, log2n, log2n);
}

/* Fractal sum of up to octaves noise octaves, 0..255, starting from a
 * 2^log2base lattice across the tile. */
static int texturing_fbm(uint32_t seed,
                         int      x,
                         int      y,
                         int      log2base,
                         int      octaves)
{
  return rng_fbm2d(seed, x, y, TEXTURING_LOG2_SIZE, log2base, octaves);
}

/* The broad light and dark patches under Stone and Weave, -128..127. */
static int texturing_patches(uint32_t seed, int x, int y)
{
  return texturing_fbm(seed ^ 0x5A5Au, x, y, TEXTURING_LOG2_BASE,
                       TEXTURING_LOG2_SIZE) - 128;
}

/* Scale v about 128 by an 8.8 multiplier. */
static int texturing_contrast(int v, int mul)
{
  return 128 + ((v - 128) * mul >> 8);
}

/* Fold a value into a 0..255 triangle wave of period 512. */
static int texturing_fold(int v)
{
  v &= 511;
  return v < 256 ? v : 511 - v;
}

/* The square root of v, rounded down and no more than 511. */
static int texturing_root(int v)
{
  int root, bit;

  root = 0;
  for (bit = 256; bit > 0; bit >>= 1)
    if ((root + bit) * (root + bit) <= v)
      root += bit;

  return root;
}

/* How much further the second nearest point of cell noise is than the nearest,
 * in 256ths of a cell. Stores the nearest cell's own value, 0..255, in *flat.
 * It searches two cells away, as a missed second point would break the lines
 * drawn from the gap. */
static int texturing_cells_gap(uint32_t seed,
                               int      x,
                               int      y,
                               int      log2n,
                               int      jitter,
                               int      manhattan,
                               int     *flat)
{
  int shift, d1, d2;

  shift = 8 - (TEXTURING_LOG2_SIZE - log2n); /* takes a cell's size to 256 */
  *flat = (int) (rng_cells2d_nearest(seed, x, y, TEXTURING_LOG2_SIZE, log2n,
                                     jitter, 2, manhattan, &d1, &d2) >> 24);
  if (manhattan)
    return (d2 - d1) << shift;

  return texturing_root(d2 << 2 * shift) - texturing_root(d1 << 2 * shift);
}

/* Cell noise, 0..255, on a wrapping 2^log2n grid across the tile. */
static int texturing_cells(uint32_t seed,
                           int      x,
                           int      y,
                           int      log2n,
                           int      jitter,
                           int      edges,
                           int      mode)
{
  int gap, flat, i;

  if (mode == TEXTURING_CELLS_DISTANCE)
    return rng_cells2d(seed, x, y, TEXTURING_LOG2_SIZE, log2n, jitter, edges);

  gap = texturing_cells_gap(seed, x, y, log2n, jitter,
                            mode == TEXTURING_CELLS_WIRES, &flat);
  switch (mode)
  {
  default:
  case TEXTURING_CELLS_FLAT:
    /* the edges darken over the gap that Vein draws in */
    return flat * (256 - (MAX(256 - 4 * gap, 0) * edges >> 8)) >> 8;
  case TEXTURING_CELLS_FLAGSTONE:
    return MIN(texturing_root(gap << 8), 255);
  case TEXTURING_CELLS_SPOTS:
    for (i = 1; i < 3; i++)
      gap = MIN(gap, texturing_cells_gap(seed + (uint32_t) i, x, y, log2n + i,
                                         jitter, 0, &flat));
    return MIN(gap, 255);
  case TEXTURING_CELLS_VEIN:
  case TEXTURING_CELLS_WIRES:
    return MAX(255 - 4 * gap, 0);
  }
}

/* Rough stone: an embossed noise height field on a 2^log2n lattice and the
 * two finer ones, the slope taken between the neighbours toward and away
 * from the light (wrapped so it still tiles) and scaled by an 8.8 relief
 * multiplier, over broad light and dark patches scaled by another. light
 * indexes texturing_light. Centred on 128. */
static int texturing_rough(uint32_t seed, int x, int y, int log2n)
{
  return (texturing_noise(seed,     x, y, log2n) * 2 +
          texturing_noise(seed + 1, x, y, log2n + 1) +
          texturing_noise(seed + 2, x, y, log2n + 2)) >> 2;
}

static int texturing_stone(uint32_t seed,
                           int      x,
                           int      y,
                           int      log2n,
                           int      relief,
                           int      patches,
                           int      light,
                           int      highlights)
{
  int m, dx, dy, slope;

  m     = TEXTURING_SIZE - 1;
  dx    = texturing_light[light][0];
  dy    = texturing_light[light][1];
  slope = texturing_rough(seed, (x + dx) & m, (y + dy) & m, log2n) -
          texturing_rough(seed, (x - dx) & m, (y - dy) & m, log2n);
  if (slope > 0)
    slope = slope * highlights >> 8;

  return 128 + (slope * relief >> 8) +
         (texturing_patches(seed, x, y) * patches >> 8);
}

/* Height of a weave of 2^log2t-pixel threads, crossing over and under in
 * the given TEXTURING_PATTERN_*. Each visible thread is highest along its
 * middle and drops toward its edges and toward the ends of each square,
 * where it may dive under its neighbour. The coordinates wobble with
 * noise, up to wobble pixels, so the threads wander like yarn; the wobble
 * repeats with the tile, so the weave still tiles. */
static int texturing_weave_height(uint32_t seed,
                                  int      x,
                                  int      y,
                                  int      log2t,
                                  int      wobble,
                                  int      pattern)
{
  int cx, cy, t, over, across, along, a, b;

  x += (texturing_noise(seed + 7, x, y, 4) - 128) * wobble >> 7;
  y += (texturing_noise(seed + 8, x, y, 4) - 128) * wobble >> 7;
  x &= TEXTURING_SIZE - 1;
  y &= TEXTURING_SIZE - 1;

  cx = x >> log2t;
  cy = y >> log2t;
  switch (pattern) /* over is nonzero where the weft is on top */
  {
  default:
  case TEXTURING_PATTERN_PLAIN:
    over = (cx + cy) & 1;
    break;
  case TEXTURING_PATTERN_TWILL:
    over = ((cx - cy) & 3) < 2;
    break;
  case TEXTURING_PATTERN_BASKET:
    over = ((cx >> 1) + (cy >> 1)) & 1;
    break;
  }

  t      = 1 << log2t;
  across = over ? (y & (t - 1)) : (x & (t - 1));
  along  = over ? (x & (t - 1)) : (y & (t - 1));
  a      = across < t / 2 ? across : t - 1 - across; /* 0 at an edge */
  b      = along  < t / 2 ? along  : t - 1 - along;  /* 0 where it dips */

  return a * 24 + b * 12 + (texturing_rough(seed, x, y, 5) >> 2);
}

/* Woven fabric, embossed from the top left as Stone is. Centred on 128. */
static int texturing_weave(uint32_t seed,
                           int      x,
                           int      y,
                           int      log2t,
                           int      relief,
                           int      wobble,
                           int      pattern)
{
  int m, slope;

  m     = TEXTURING_SIZE - 1;
  slope = texturing_weave_height(seed, (x - 1) & m, (y - 1) & m, log2t,
                                 wobble, pattern) -
          texturing_weave_height(seed, (x + 1) & m, (y + 1) & m, log2t,
                                 wobble, pattern);

  return 128 + (slope * relief >> 8) + texturing_patches(seed, x, y) / 4;
}

/* Thin light veins, a step brighter, where a noise on a 2^log2n lattice
 * comes within width of its middle, over a fine dark mottling scaled by an
 * 8.8 multiplier. A stretch turns the lattice to the diagonals and makes it
 * 2^stretch times finer across them than along, so the veins run that way;
 * (x+y, x-y) still wraps with the tile. Centred a little below 128, as the
 * veins brighten. */
static int texturing_veins(uint32_t seed,
                           int      x,
                           int      y,
                           int      log2n,
                           int      width,
                           int      stretch,
                           int      dark)
{
  int m, u, w, n;

  m = TEXTURING_SIZE - 1;
  u = stretch ? (x + y) & m : x;
  w = stretch ? (x - y) & m : y;
  n = rng_noise2d(seed, u, w, TEXTURING_LOG2_SIZE, log2n,
                  MIN(log2n + stretch, TEXTURING_LOG2_SIZE));

  return 112 + (abs(n - 128) < width ? 55 : 0) +
         ((texturing_fbm(seed ^ 0x77u, x, y, 5, 3) - 128) * dark >> 8);
}

/* Hard-edged stripes, across times across the tile and down times down it,
 * so whole stripes tile. width is the high part of each stripe, as an 8.8
 * fraction. */
static int texturing_stripes(int x,
                             int y,
                             int across,
                             int down,
                             int width,
                             int low,
                             int high)
{
  int phase;

  phase = ((x * across + y * down) * (256 / TEXTURING_SIZE)) & 255;
  return phase < width ? high : low;
}

/* Round dots, 255 inside and 0 outside, one in each square of a 2^log2n
 * grid. size is the dot's radius against half a square and soft the part of
 * the radius that fades out, both 8.8 fractions. A stagger moves odd rows on
 * by half a square; the rows are even in number, so the dots still tile.
 * Measured in half pixels so that a dot centres between pixels. */
static int texturing_dots(int x,
                          int y,
                          int log2n,
                          int size,
                          int soft,
                          int stagger)
{
  int shift, c, dx, dy, d2, r, ri;

  shift = TEXTURING_LOG2_SIZE - log2n;
  c     = 1 << shift;
  if (stagger && ((y >> shift) & 1))
    x += c / 2;
  dx = 2 * (x & (c - 1)) + 1 - c;
  dy = 2 * (y & (c - 1)) + 1 - c;
  d2 = dx * dx + dy * dy;
  r  = size * c >> 8;
  ri = r - (r * soft >> 8);
  if (d2 >= r * r)
    return 0;
  if (d2 <= ri * ri)
    return 255;

  return (r * r - d2) * 255 / (r * r - ri * ri);
}

/* Brickwork: 2^log2rows courses of 2^log2across bricks, each course moved
 * on by half a brick from the last, the courses even in number so that the
 * bond tiles. mortar pixels of dark mortar lie above and left of each
 * brick, and each brick's shade varies by up to an 8.8 fraction of 128. */
static int texturing_bricks(uint32_t seed,
                            int      x,
                            int      y,
                            int      log2rows,
                            int      log2across,
                            int      mortar,
                            int      shade)
{
  int hshift, wshift, row, col, vary;

  hshift = TEXTURING_LOG2_SIZE - log2rows;
  wshift = TEXTURING_LOG2_SIZE - log2across;
  row    = y >> hshift;
  if (row & 1)
    x = (x + (1 << (wshift - 1))) & (TEXTURING_SIZE - 1);
  col = x >> wshift;
  if ((x & ((1 << wshift) - 1)) < mortar ||
      (y & ((1 << hshift) - 1)) < mortar)
    return 48;

  vary = (int) (rng_hash32(seed, (row << TEXTURING_LOG2_SIZE) | col) & 255);
  return 176 + ((vary - 128) * shade >> 8);
}

/* The height, 0..256, of a Scatter shape of radius 256 at (dx, dy) from its
 * centre. It is 0 from the radius outward. */
static int texturing_scatter_shape(int shape, int dx, int dy)
{
  int d2, d;

  d2 = dx * dx + dy * dy;
  if (d2 >= 65536)
    return 0;

  switch (shape)
  {
  case TEXTURING_SCATTER_CONE:
    return 256 - texturing_root(d2);
  default:
  case TEXTURING_SCATTER_DOME:
    return texturing_root(65536 - d2);
  case TEXTURING_SCATTER_STAR:
    d = texturing_root(abs(dx) << 8) + texturing_root(abs(dy) << 8);
    return MAX(256 - d, 0);
  case TEXTURING_SCATTER_RING:
    /* highest at three quarters of the radius, down to 0 at half of it */
    d = abs(texturing_root(d2) - 192) * 4;
    return MAX(256 - d, 0);
  }
}

/* Shapes strewn over the tile, one at a random place in each cell of a
 * wrapping 2^log2n grid, 0 between them. size is the largest radius against a
 * cell and variation how far each shape's radius and height may fall short,
 * both 8.8 fractions. Where shapes overlap, the result is the highest or,
 * unclamped, the sum. No radius exceeds a cell, so the 3 x 3 cells around the
 * pixel hold every shape that reaches it. Measured in 1/16ths of a pixel, so
 * that small shapes still vary. */
static int texturing_scatter(uint32_t seed,
                             int      x,
                             int      y,
                             int      log2n,
                             int      size,
                             int      variation,
                             int      shape,
                             int      overlap)
{
  int      log2c, c, mask, cx, cy, out, i, j;
  int      k;
  uint32_t h;
  int      r, dx, dy, v;

  log2c = TEXTURING_LOG2_SIZE + 4 - log2n;
  c     = 1 << log2c;
  mask  = (1 << log2n) - 1;
  x     = x * 16 + 8;
  y     = y * 16 + 8;
  cx    = x >> log2c;
  cy    = y >> log2c;
  out   = 0;
  for (j = -1; j <= 1; j++)
    for (i = -1; i <= 1; i++)
    {
      /* an unwrapped place, hashed from the wrapped cell */
      k  = (((cy + j) & mask) << log2n) | ((cx + i) & mask);
      h  = rng_hash32(seed, k);
      r  = size * c >> 8;
      r -= (r * variation >> 8) * (int) (h >> 24) >> 8;
      dx = x - (cx + i) * c - (int) (h & (unsigned) (c - 1));
      dy = y - (cy + j) * c - (int) ((h >> 12) & (unsigned) (c - 1));
      if (abs(dx) >= r || abs(dy) >= r)
        continue;

      v  = texturing_scatter_shape(shape, dx * 256 / r, dy * 256 / r);
      v  = v * (255 - (variation *
                       (int) (rng_hash32(~seed, k) & 255) >> 8)) >> 8;
      if (overlap == TEXTURING_OVERLAP_SUM)
        out += v;
      else
        out = MAX(out, v);
    }

  return out;
}

/* The distance from a point to the edge of a hexagon whose corners are at its
 * top and bottom, in 1/256ths of a pixel, negative outside it. The point is
 * (dx, dy) from the centre, neither negative, in 512ths of a cell's width and
 * of a row. slope is the root of across^2 + 9 down^2, as 8.8. */
static int texturing_hexagon(int dx, int dy, int across, int slope)
{
  int side, slant;

  side  = (256 - dx) * 128 / across;
  slant = (1024 - 2 * dx - 3 * dy) * 16384 / slope;
  return MIN(side, slant);
}

/* The distance from a point to the lower edge of the scale it is on, in
 * 1/256ths of a pixel. A scale is half an ellipse that hangs from the top of
 * its row to the bottom, over the row below. The point is dx from the middle
 * of the scale in its row, in 256ths of half its width, and dy down the row,
 * in 256ths of it. */
static int texturing_scale(int dx, int dy, int across, int down)
{
  int dx2, dy2, d2, reach;

  dx2 = dx * dx;
  dy2 = dy * dy;
  d2  = dx2 + dy2;
  if (d2 >= 65536)
    /* the straight side of a scale in the row below, reaching up behind */
    return dx * 128 / across;
  if (d2 == 0)
    return 32768 / across;

  /* the ellipse's radius this way, near enough, in 1/16ths of a pixel */
  reach = (2048 / across * dx2 + 2048 / down * dy2) / d2;
  return (256 - texturing_root(d2)) * reach >> 4;
}

/* Fill out[] with hexagons, triangles or scales, 255 inside and 0 on the lines
 * between them. Whole shapes across and pairs of rows down tile, as odd rows
 * move on by half a shape, so the shapes stretch to fit. param is as Tiles's
 * rows. */
static void texturing_tiles(const int *param, int *out)
{
  int across, down, shape;
  int line, slope, middle, fade;
  int x, y;
  int px, py, row, dx, dy, d;

  across = param[0];
  down   = param[1];
  shape  = param[4];

  /* distances are in 1/256ths of a pixel; middle is the furthest that a
   * shape's inside gets from its edge */
  line = param[2] * 128; /* half on either side */
  switch (shape)
  {
  default:
  case TEXTURING_TILES_HEXAGONS:
    slope  = (int) (sqrt(across * across + 9 * down * down) * 256.0);
    middle = texturing_hexagon(0, 0, across, slope);
    break;
  case TEXTURING_TILES_TRIANGLES:
    slope  = (int) (sqrt(across * across + down * down) * 256.0);
    middle = 32768 * 256 / (down * 256 + slope);
    break;
  case TEXTURING_TILES_SCALES:
    slope  = 0;
    middle = 32768 / MAX(across, down);
    line  *= 2; /* all on the scale in front */
    break;
  }
  fade = MAX(middle - line, 0) * param[3] / 100;

  for (y = 0; y < TEXTURING_SIZE; y++)
    for (x = 0; x < TEXTURING_SIZE; x++)
    {
      /* the pixel's centre, in 512ths of a shape's width and of a row */
      px  = (2 * x + 1) * across;
      py  = (2 * y + 1) * down * 2;
      row = py >> 9;
      dx  = abs(((px + (row & 1) * 256) & 511) - 256);
      dy  = py & 511;
      switch (shape)
      {
      default:
      case TEXTURING_TILES_HEXAGONS:
        /* inside one centred on this row's top or on the next's */
        d = MAX(texturing_hexagon(dx, dy, across, slope),
                texturing_hexagon(256 - dx, 512 - dy, across, slope));
        break;

      case TEXTURING_TILES_TRIANGLES:
        /* the nearest of three sets of parallel lines */
        dx = 256 - abs(((px + py / 2) & 511) - 256);
        d  = 256 - abs(((px - py / 2) & 511) - 256);
        dy = 256 - abs(dy - 256);
        d  = MIN(MIN(dx, d) * 32768 / slope, dy * 64 / down);
        break;

      case TEXTURING_TILES_SCALES:
        d = texturing_scale(dx, dy / 2, across, down);
        break;
      }

      d -= line;
      if (d < 0)
        *out++ = 0;
      else if (d >= fade)
        *out++ = 255;
      else
        *out++ = d * 255 / fade;
    }
}

/* A smooth wave, 0..255, near enough a sine, at p, 0..255, through it. It is
 * 0 at either end. */
static int texturing_wave(int p)
{
  int t;

  t = texturing_fold(p * 2);
  return t * t * (3 * 255 - 2 * t) / (255 * 255);
}

/* Turbulence: noise that pushes the lookup of its own next octave, by up to
 * warp pixels at first and half as far each time. The result is bands of the
 * squared length of all the pushes. Lookups are in 1/256ths of a pixel, as a
 * tile that many times larger, so that finer octaves stay smooth. */
static int texturing_turbulence(uint32_t seed,
                                int      x,
                                int      y,
                                int      log2base,
                                int      bands,
                                int      warp,
                                int      octaves)
{
  const int log2size = TEXTURING_LOG2_SIZE + 8;

  int m, last, dx, dy, weight, log2n, px, py;

  m      = (1 << log2size) - 1;
  last   = MIN(log2base + octaves - 1, TEXTURING_LOG2_SIZE);
  dx     = 0;
  dy     = 0;
  weight = 256;
  for (log2n = log2base; log2n <= last; log2n++)
  {
    px = (x * 256 + (dx * warp >> 7)) & m;
    py = (y * 256 + (dy * warp >> 7)) & m;
    dx += (rng_noise2d((seed ^ 0x3C3Cu) + (uint32_t) log2n, px, py, log2size,
                       log2n, log2n) - 128) * weight;
    dy += (rng_noise2d((seed ^ 0xA5C3u) + (uint32_t) log2n, px, py, log2size,
                       log2n, log2n) - 128) * weight;
    weight >>= 1;
  }

  /* the pushes sum to less than 65536 each way */
  dx >>= 4;
  dy >>= 4;
  return texturing_wave((((dx * dx + dy * dy) >> 8) * bands >> 7) + 64 & 255);
}

/* Water: rings about drops at random places, each fading to nothing at its
 * edge, summed about 128 and folded into 0..255. params are Water's. */
static void texturing_water(uint32_t seed, const int *params, int *out)
{
  const double turn = 6.283185307179586; /* radians */

  int      m, r, i;
  int      wave[256]; /* 8.8 */
  uint32_t h;
  int      dx, dy, u, v, d, p, at;

  m = TEXTURING_SIZE - 1;
  r = params[1] * (TEXTURING_SIZE / 2) / 100;
  for (i = 0; i < 256; i++)
    wave[i] = (int) lrint(params[3] / 100.0 * 128 * 256 * sin(turn * i / 256));

  memset(out, 0, TEXTURING_NPIXELS * sizeof(*out));
  for (i = 0; i < params[0]; i++)
  {
    h = rng_hash32(seed, i);
    for (dy = -r; dy < r; dy++)
      for (dx = -r; dx < r; dx++)
      {
        u = dx * 512 / r;
        v = dy * 512 / r;
        if (u * u + v * v >= 512 * 512)
          continue;

        d  = texturing_root(u * u + v * v);
        p  = (d * params[2] / 2 - params[4]) & 255;
        at = (((int) (h >> 24) + dy) & m) * TEXTURING_SIZE +
             (((int) (h >> 16) + dx) & m);
        out[at] += wave[p] * (512 - d) >> 9;
      }
  }

  for (i = 0; i < TEXTURING_NPIXELS; i++)
    out[i] = texturing_fold(128 + (out[i] >> 8));
}

/* Scratches: light lines at random places on black, the brightest on top. Each
 * has its own length, brightness and turn, and fades over its outer halves.
 * params are Scratches's. */
static void texturing_scratches(uint32_t seed, const int *params, int *out)
{
  const double degree = 6.283185307179586 / 360; /* radians */

  int      m, i;
  uint32_t h, g;
  double   angle;
  int      ux, uy, length, width, rx, ry; /* 8.8, but for rx and ry */
  int      dx, dy, along, across, v, at;

  m = TEXTURING_SIZE - 1;
  memset(out, 0, TEXTURING_NPIXELS * sizeof(*out));
  for (i = 0; i < params[0]; i++)
  {
    h = rng_hash32(seed, i);
    g = rng_hash32(~seed, i);

    /* from its middle, so half the length and width */
    angle  = params[3] + ((int) (g & 1023) - 512) / 512.0 * params[4];
    ux     = (int) lrint(256 * sin(angle * degree));
    uy     = (int) lrint(-256 * cos(angle * degree));
    length = params[1] * (TEXTURING_SIZE / 2) * 256 / 100;
    length = length - (length >> 9) * (int) (g >> 10 & 255);
    width  = params[2] * 128;
    rx     = (abs(ux) * (length >> 8) + abs(uy) * params[2]) / 256 + 2;
    ry     = (abs(uy) * (length >> 8) + abs(ux) * params[2]) / 256 + 2;
    for (dy = -ry; dy <= ry; dy++)
      for (dx = -rx; dx <= rx; dx++)
      {
        along  = abs(dx * ux + dy * uy);
        across = abs(dx * uy - dy * ux);
        if (along >= length || across >= width + 128)
          continue;

        v      = MIN(width + 128 - across, 256) * (64 + (int) (h & 191)) >> 8;
        v      = v * MIN((length - along) * 2 / (length >> 8), 256) >> 8;
        at     = (((int) (h >> 24) + dy) & m) * TEXTURING_SIZE +
                 (((int) (h >> 16) + dx) & m);
        out[at] = MAX(out[at], v);
      }
  }
}

/* Fill out[] with a generator kind's unclamped values. */
static void texturing_fill(uint32_t   seed,
                           int        kind,
                           const int *param,
                           int       *out)
{
  int mul, mul2, mul3;
  int light;
  int x, y, v;

  if (kind == TEXTURING_KIND_TILES)
  {
    texturing_tiles(param, out); /* the seed goes unused */
    return;
  }
  if (kind == TEXTURING_KIND_WATER)
  {
    texturing_water(seed, param, out);
    return;
  }
  if (kind == TEXTURING_KIND_SCRATCHES)
  {
    texturing_scratches(seed, param, out);
    return;
  }

  mul   = param[1] * 256 / 100; /* percentages as 8.8 multipliers */
  mul2  = param[2] * 256 / 100;
  mul3  = param[3] * 256 / 100;
  light = CLAMP(param[3] / 45, 0, 7); /* Stone's Light row */
  for (y = 0; y < TEXTURING_SIZE; y++)
    for (x = 0; x < TEXTURING_SIZE; x++)
    {
      switch (kind)
      {
      default:
      case TEXTURING_KIND_CLOUDS:
      {
        int wx, wy;

        /* warp: push the lookup about by a coarse noise */
        wx = (x + ((texturing_noise(seed + 11, x, y, 3) - 128) *
                   param[3] >> 7)) & (TEXTURING_SIZE - 1);
        wy = (y + ((texturing_noise(seed + 12, x, y, 3) - 128) *
                   param[3] >> 7)) & (TEXTURING_SIZE - 1);
        v  = texturing_contrast(texturing_fbm(seed, wx, wy, param[0],
                                              param[2]), mul);
        break;
      }

      case TEXTURING_KIND_MARBLE:
        /* veins across the tile, slanted, bent by turbulence */
        v = texturing_fold((x * param[1] + y * param[3]) *
                           (512 / TEXTURING_SIZE) +
                           texturing_fbm(seed, x, y, param[0],
                                         TEXTURING_LOG2_SIZE) * param[2]);
        break;

      case TEXTURING_KIND_WOOD:
        /* noise sliced into rings, roughened by a fine grain */
        v = texturing_fold(texturing_fbm(seed, x, y, param[0], param[3]) *
                           param[1] +
                           (texturing_noise(seed ^ 0x55u, x, y, 6) *
                            param[2] >> 4));
        break;

      case TEXTURING_KIND_CELLS:
        v = texturing_contrast(texturing_cells(seed, x, y, param[0], mul2,
                                               mul3, param[4]), mul);
        break;

      case TEXTURING_KIND_STONE:
        v = texturing_stone(seed, x, y, param[0], mul, mul2, light,
                            param[4] * 256 / 100);
        break;

      case TEXTURING_KIND_WEAVE:
        v = texturing_weave(seed, x, y, param[0], mul, param[2], param[3]);
        break;

      case TEXTURING_KIND_VEINS:
        v = texturing_veins(seed, x, y, param[0], param[1], param[2], mul3);
        break;

      case TEXTURING_KIND_CHECKS:
        /* 2^param[0] squares across, so the tile always ends on a whole
         * pair and tiles; the seed goes unused */
        v = (((x >> (TEXTURING_LOG2_SIZE - param[0])) +
              (y >> (TEXTURING_LOG2_SIZE - param[0]))) & 1) ? param[2]
                                                            : param[1];
        break;

      case TEXTURING_KIND_GRADIENT:
        /* a ramp from Low up to High and back, param[0] times across and
         * param[1] times down, so whole ramps tile; the seed goes unused */
        v = param[2] + ((param[3] - param[2]) *
                        texturing_fold((x * param[0] + y * param[1]) *
                                       (512 / TEXTURING_SIZE)) / 255);
        break;

      case TEXTURING_KIND_STRIPES:
        /* the seed goes unused */
        v = texturing_stripes(x, y, param[0], param[1], mul2, param[3],
                              param[4]);
        break;

      case TEXTURING_KIND_DOTS:
        /* the seed goes unused */
        v = texturing_dots(x, y, param[0], mul, mul2, param[3]);
        break;

      case TEXTURING_KIND_BRICKS:
        v = texturing_bricks(seed, x, y, param[0], param[1], param[2], mul3);
        break;

      case TEXTURING_KIND_SCATTER:
        v = texturing_scatter(seed, x, y, param[0], mul, mul2, param[3],
                              param[4]);
        break;

      case TEXTURING_KIND_TURBULENCE:
        v = texturing_turbulence(seed, x, y, param[0], param[1], param[2],
                                 param[3]);
        break;
      }

      *out++ = v;
    }
}

/* Add the tone to in[] (NULL for a flat 128) into out[]: the level, then
 * per-pixel grain keyed by position so it tiles too. */
static void texturing_tone(uint32_t                seed,
                           const texturing_tone_t *tone,
                           const int              *in,
                           int                    *out)
{
  int i, v;

  for (i = 0; i < TEXTURING_NPIXELS; i++)
  {
    v = (in ? in[i] : 128) + tone->level;
    if (tone->grain)
      v += ((int) (rng_hash32(seed ^ 0xC3A5u, (uint32_t) i) & 255) - 128) *
           tone->grain >> 7;
    out[i] = v;
  }
}

static void texturing_clamp(const int *in, unsigned char *pixels)
{
  int i;

  for (i = 0; i < TEXTURING_NPIXELS; i++)
    pixels[i] = (unsigned char) CLAMP(in ? in[i] : 128, 0, 255);
}

/* Fill stops[] with scheme's colours, a smooth scheme's three at 0, 128 and
 * 255, and return how many. */
static int texturing_scheme_stops(int scheme, colour_stop_t stops[5])
{
  const unsigned int *rgb;
  int                 nstops;
  int                 i;

  rgb    = texturing_schemes[scheme].stops;
  nstops = texturing_schemes[scheme].stepped ? 5 : 3;
  for (i = 0; i < nstops; i++)
  {
    stops[i].pos    = (unsigned int) MIN(i * 128, 255);
    stops[i].colour = colour_hex(rgb[i]);
  }

  return nstops;
}

void texturing_palette(int scheme, colour_t palette[256])
{
  colour_stop_t stops[5];
  int           i;

  scheme = CLAMP(scheme, 0, TEXTURING_NSCHEMES - 1);
  if (!texturing_schemes[scheme].stepped)
  {
    colour_ramp(stops, texturing_scheme_stops(scheme, stops), palette, 256);
    return;
  }

  (void) texturing_scheme_stops(scheme, stops);
  for (i = 0; i < 256; i++)
    palette[i] = stops[i * 5 >> 8].colour;
}

/* Colour in[] (NULL for a flat 128), clamped, by palette (NULL for the
 * first scheme) into out[]. */
static void texturing_colourise(const colour_t      *palette,
                                const int           *in,
                                pixelfmt_rgba8888_t *out)
{
  colour_t first[256];
  int      i;

  if (palette == NULL)
  {
    texturing_palette(0, first);
    palette = first;
  }
  for (i = 0; i < TEXTURING_NPIXELS; i++)
    out[i] = palette[CLAMP(in ? in[i] : 128, 0, 255)].primary;
}

result_t texturing_reference(uint32_t                seed,
                             int                     kind,
                             const int              *params,
                             const texturing_tone_t *tone,
                             unsigned char          *pixels)
{
  int *values;

  values = malloc(TEXTURING_NPIXELS * sizeof(*values));
  if (values == NULL)
    return result_OOM;

  texturing_fill(seed, kind, params, values);
  texturing_tone(seed, tone, values, values);
  texturing_clamp(values, pixels);
  free(values);

  return result_OK;
}

/* ----------------------------------------------------------------------- */

/* The seed on a seed input: a Seed node's params, or NULL for zero. */
static uint32_t texturing_seed_of(const void *input)
{
  return input ? (uint32_t) *(const int *) input : 0;
}

/* Copy image in, or flat grey if NULL, into out. */
static void texturing_copy_image(const pixelfmt_rgba8888_t *in,
                                 pixelfmt_rgba8888_t       *out)
{
  pixelfmt_rgba8888_t grey;
  int                 i;

  if (in != NULL)
  {
    memcpy(out, in, TEXTURING_NPIXELS * sizeof(*out));
    return;
  }

  grey = colour_rgb(128, 128, 128).primary;
  for (i = 0; i < TEXTURING_NPIXELS; i++)
    out[i] = grey;
}

/* An Effects node: its effects over its input image, through the task's
 * hook, or the image unchanged without one. */
static result_t texturing_effects(texturing_node_t          *n,
                                  const pixelfmt_rgba8888_t *in)
{
  if (in == NULL)
  {
    /* effect reads in before it writes out, so the grey may sit there */
    texturing_copy_image(NULL, n->out.image);
    in = n->out.image;
  }

  if (n->ctx->effect == NULL || n->client == NULL)
  {
    if (in != n->out.image)
      texturing_copy_image(in, n->out.image);
    return result_OK;
  }

  return n->ctx->effect(n->client, in, n->out.image);
}

/* Multiply b by a base that is dark, or screen it by one that is light, at
 * twice the strength. Both are clamped. */
static int texturing_overlay(int base, int b)
{
  base = CLAMP(base, 0, 255);
  b    = CLAMP(b, 0, 255);
  if (base < 128)
    return (2 * base * b * 257 + 32768) >> 16;
  return 255 - ((2 * (255 - base) * (255 - b) * 257 + 32768) >> 16);
}

/* Brighten a by b, all the way at 255 unless a is 0. Both are clamped. */
static int texturing_dodge(int a, int b)
{
  a = CLAMP(a, 0, 255);
  b = CLAMP(b, 0, 255);
  if (a == 0)
    return 0;
  return a + b >= 255 ? 255 : a * 255 / (255 - b);
}

/* Combine a and b by op into out. An unlinked input reads as 128, as
 * Blend's do. Products are scaled by 257/65536, near enough /255 without a
 * divide per pixel. */
static void texturing_maths(int op, const int *a, const int *b, int *out)
{
  int i, va, vb, v;

  for (i = 0; i < TEXTURING_NPIXELS; i++)
  {
    va = a ? a[i] : 128;
    vb = b ? b[i] : 128;
    switch (op)
    {
    case TEXTURING_MATHS_SUBTRACT:
      v = va - vb;
      break;
    case TEXTURING_MATHS_MULTIPLY:
      v = (va * vb * 257 + 32768) >> 16;
      break;
    case TEXTURING_MATHS_SCREEN:
      v = 255 - (((255 - va) * (255 - vb) * 257 + 32768) >> 16);
      break;
    case TEXTURING_MATHS_DIFFERENCE:
      v = abs(va - vb);
      break;
    case TEXTURING_MATHS_MIN:
      v = MIN(va, vb);
      break;
    case TEXTURING_MATHS_MAX:
      v = MAX(va, vb);
      break;
    case TEXTURING_MATHS_AVERAGE:
      v = (va + vb) >> 1;
      break;
    case TEXTURING_MATHS_ADD_WRAP:
      v = (va + vb) & 255;
      break;
    case TEXTURING_MATHS_OVERLAY:
      v = texturing_overlay(va, vb);
      break;
    case TEXTURING_MATHS_HARD_LIGHT:
      v = texturing_overlay(vb, va);
      break;
    case TEXTURING_MATHS_DODGE:
      v = texturing_dodge(va, vb);
      break;
    case TEXTURING_MATHS_BURN:
      v = 255 - texturing_dodge(255 - va, 255 - vb);
      break;
    default:
      v = va + vb;
      break;
    }
    out[i] = v;
  }
}

/* A Curve shape's value, 0..255, at p, 0..255, through its period. */
static int texturing_shape(int shape, int p)
{
  int t, s, d;

  t = texturing_fold(p * 2);
  s = texturing_wave(p);
  d = (2 * p - 255) * (2 * p - 255) / 255; /* squared from the middle */
  switch (shape)
  {
  default:
  case TEXTURING_CURVE_SAWTOOTH:
    return p;
  case TEXTURING_CURVE_TRIANGLE:
    return t;
  case TEXTURING_CURVE_SINE:
    return s;
  case TEXTURING_CURVE_BELL:
    return s * s / 255;
  case TEXTURING_CURVE_ROUND:
    return 255 - d * d / 255;
  case TEXTURING_CURVE_STEPS:
    return (p >> 6) * 85;
  }
}

/* Put in[] (NULL for a flat 128), clamped, through a table of a shape
 * repeated over 0..255 and moved on by a shift, then bent by a bias and a
 * gain, into out[]. params are Curve's. */
static result_t texturing_curve(const int *params, const int *in, int *out)
{
  tonemap_spec_t         spec;
  tonemap_t             *map;
  const tonemap_table_t *bend;
  int                    table[256];
  int                    i, p;

  spec.flags      = 0;
  spec.gamma      = 100;
  spec.brightness = 100;
  spec.contrast   = 100;
  spec.midd       = 50;
  spec.bias       = params[3];
  spec.gain       = params[4];

  map = tonemap_create(NULL);
  if (map == NULL)
    return result_OOM;

  tonemap_set(map, tonemap_CHANNEL_RGB, &spec);
  tonemap_get_tables(map, &bend, NULL, NULL, NULL);
  for (i = 0; i < 256; i++)
  {
    p        = (i * params[1] + params[2]) & 255;
    table[i] = bend->level[texturing_shape(params[0], p)];
  }
  tonemap_destroy(map);

  for (i = 0; i < TEXTURING_NPIXELS; i++)
    out[i] = table[CLAMP(in ? in[i] : 128, 0, 255)];

  return result_OK;
}

/* How much higher the pixel (dx, dy) on from (x, y) is than the one as far
 * the other way, wrapped. */
static int texturing_slope(const int *height, int x, int y, int dx, int dy)
{
  int m;

  m = TEXTURING_SIZE - 1;
  return height[((y + dy) & m) * TEXTURING_SIZE + ((x + dx) & m)] -
         height[((y - dy) & m) * TEXTURING_SIZE + ((x - dx) & m)];
}

/* Light height, as Stone lights its own, and add the result to base into
 * out[]. The slope is taken between the pixels size toward and away from the
 * light, wrapped so that it still tiles. An unlinked input reads as 128.
 * params are Relief's. */
static void texturing_relief(const int *params,
                             const int *height,
                             const int *base,
                             int       *out)
{
  int depth, light, highlights;
  int dx, dy;
  int x, y, slope;

  depth      = params[0] * 256 / 100;
  light      = CLAMP(params[1] / 45, 0, 7);
  highlights = params[2] * 256 / 100;
  dx         = texturing_light[light][0] * params[3];
  dy         = texturing_light[light][1] * params[3];
  for (y = 0; y < TEXTURING_SIZE; y++)
    for (x = 0; x < TEXTURING_SIZE; x++)
    {
      slope = height ? texturing_slope(height, x, y, dx, dy) : 0;
      if (slope > 0)
        slope = slope * highlights >> 8;
      *out++ = (base ? *base++ : 128) + (slope * depth >> 8);
    }
}

/* Turn height (NULL for flat) into a normal map in out[]: the way that each
 * pixel's surface faces, as a unit vector whose components, -1..1, are stored
 * as 128 + 127 times each. Red is to the right, green up the tile and blue out
 * of it. At 100% strength 0..255 stands 16 pixels high. params are
 * Normals's. */
static void texturing_normals(const int           *params,
                              const int           *height,
                              pixelfmt_rgba8888_t *out)
{
  double k;
  int    x, y;
  double nx, ny, scale;

  k = params[0] / 3200.0; /* 16 / 256, halved as slopes span two pixels */
  for (y = 0; y < TEXTURING_SIZE; y++)
    for (x = 0; x < TEXTURING_SIZE; x++)
    {
      /* the surface faces away from the higher side */
      nx = height ? texturing_slope(height, x, y, -1, 0) * k : 0.0;
      ny = height ? texturing_slope(height, x, y, 0, 1) * k : 0.0;
      if (params[1])
        ny = -ny;
      scale  = 127.0 / sqrt(nx * nx + ny * ny + 1.0);
      *out++ = colour_rgb((int) (128.5 + nx * scale),
                          (int) (128.5 + ny * scale),
                          (int) (128.5 + scale)).primary;
    }
}

/* The value of in[] at (x, y), in 1/256ths of a pixel, wrapped and blended
 * between the four pixels around it. */
static int texturing_sample(const int *in, int x, int y)
{
  int        m, x0, x1, fx, fy;
  const int *row0, *row1;
  int        top, bottom;

  m      = TEXTURING_SIZE - 1;
  x0     = (x >> 8) & m;
  x1     = (x0 + 1) & m;
  fx     = x & 255;
  fy     = y & 255;
  row0   = in + ((y >> 8) & m) * TEXTURING_SIZE;
  row1   = in + (((y >> 8) + 1) & m) * TEXTURING_SIZE;
  top    = row0[x0] + ((row0[x1] - row0[x0]) * fx >> 8);
  bottom = row1[x0] + ((row1[x1] - row1[x0]) * fx >> 8);
  return top + ((bottom - top) * fy >> 8);
}

/* Push in[] (NULL for a flat 128) about into out[], by up to an amount of
 * pixels each way: by by[], clamped, or by noise from seed if NULL. Values
 * either side of 128 push opposite ways. params are Warp's. */
static void texturing_warp(uint32_t   seed,
                           const int *params,
                           const int *in,
                           const int *by,
                           int       *out)
{
  int m, across, down;
  int x, y, v, dx, dy;

  m      = TEXTURING_SIZE - 1;
  across = params[3] != TEXTURING_WARP_DOWN;
  down   = params[3] != TEXTURING_WARP_ACROSS;
  for (y = 0; y < TEXTURING_SIZE; y++)
    for (x = 0; x < TEXTURING_SIZE; x++)
    {
      if (in == NULL)
      {
        *out++ = 128;
        continue;
      }

      dx = 0;
      dy = 0;
      if (across)
      {
        v  = by ? by[y * TEXTURING_SIZE + x]
                : texturing_fbm(seed ^ 0x3C3Cu, x, y, params[1], params[2]);
        dx = (CLAMP(v, 0, 255) - 128) * params[0] * 2;
      }
      if (down)
      {
        /* read by[] far from the first place, else every pixel would move
         * along the same diagonal */
        v  = by ? by[((y + 149) & m) * TEXTURING_SIZE + ((x + 89) & m)]
                : texturing_fbm(seed ^ 0xA5C3u, x, y, params[1], params[2]);
        dy = (CLAMP(v, 0, 255) - 128) * params[0] * 2;
      }
      *out++ = texturing_sample(in, x * 256 + dx, y * 256 + dy);
    }
}

/* Blur values[] in place, wrapped, by averaging 2 x 2 pixels a number of
 * times. Odd passes lean the other way, so that an even number moves
 * nothing. */
static void texturing_soften(int *values, int passes)
{
  int  pass, axis, line, step, i;
  int *p;
  int  first;

  for (pass = 0; pass < passes; pass++)
    for (axis = 0; axis < 2; axis++)
      for (line = 0; line < TEXTURING_SIZE; line++)
      {
        step = axis ? TEXTURING_SIZE : 1;
        p    = values + line * (TEXTURING_SIZE / step);
        if (pass & 1)
        {
          p   += (TEXTURING_SIZE - 1) * step;
          step = -step;
        }

        first = p[0];
        for (i = 0; i < TEXTURING_SIZE - 1; i++)
          p[i * step] = (p[i * step] + p[(i + 1) * step]) >> 1;
        p[i * step] = (p[i * step] + first) >> 1;
      }
}

/* The light on the floor under a surface of in[] (NULL for flat), clamped,
 * into out[]. Two rays each way fall on each pixel. The slope there bends
 * them uphill, so crests gather light and hollows lose it. At 100% depth and
 * a slope of 1 a pixel they move by a pixel. Even light is 64 at 100%
 * brightness. params are Caustics's. */
static result_t texturing_caustics(const int *params,
                                   const int *in,
                                   int       *out)
{
  int  m, depth, brightness;
  int *height; /* 8.8 */
  int  i, x, y, j, x0, y0;
  int  dx, dy, fx, fy, x1, y1;

  height = malloc(TEXTURING_NPIXELS * sizeof(*height));
  if (height == NULL)
    return result_OOM;

  /* smooth out the steps between whole values, else they show as lines */
  for (i = 0; i < TEXTURING_NPIXELS; i++)
    height[i] = CLAMP(in ? in[i] : 128, 0, 255) * 256;
  texturing_soften(height, 4);

  m          = TEXTURING_SIZE - 1;
  depth      = params[0] * 256 / 100;
  brightness = params[1] * 256 / 100;
  memset(out, 0, TEXTURING_NPIXELS * sizeof(*out));
  for (y = 0; y < TEXTURING_SIZE * 2; y++)
    for (x = 0; x < TEXTURING_SIZE * 2; x++)
    {
      /* a ray between pixels takes the mean of their slopes */
      dx = 0;
      dy = 0;
      for (j = 0; j < 4; j++)
      {
        x0  = (x + (j & 1)) >> 1;
        y0  = (y + (j >> 1)) >> 1;
        dx += texturing_slope(height, x0, y0, 1, 0);
        dy += texturing_slope(height, x0, y0, 0, 1);
      }

      /* four slopes over two pixels each; the place is in 1/16ths */
      dx = x * 8 + ((dx >> 3) * depth >> 12);
      dy = y * 8 + ((dy >> 3) * depth >> 12);
      fx = dx & 15;
      fy = dy & 15;
      x0 = (dx >> 4) & m;
      y0 = ((dy >> 4) & m) * TEXTURING_SIZE;
      x1 = (x0 + 1) & m;
      y1 = (y0 + TEXTURING_SIZE) & (TEXTURING_NPIXELS - 1);

      out[y0 + x0] += (16 - fx) * (16 - fy);
      out[y0 + x1] += fx * (16 - fy);
      out[y1 + x0] += (16 - fx) * fy;
      out[y1 + x1] += fx * fy;
    }
  free(height);

  /* even light is 1024 here */
  texturing_soften(out, params[2]);
  for (i = 0; i < TEXTURING_NPIXELS; i++)
    out[i] = MIN(out[i], 1 << 20) * brightness >> 12;

  return result_OK;
}

/* Wear in[] (NULL for a flat 128), clamped, away into out[]. Drops land at
 * random places, gather speed downhill and lower each pixel they fall from, so
 * that later drops follow the same way. A drop reads what the ones before it
 * left, so their order matters. params are Erosion's. */
static void texturing_erosion(uint32_t   seed,
                              const int *params,
                              const int *in,
                              int       *out)
{
  int   i;
  int   depth, stray;
  rng_t rng;
  int   x, y, vx, vy; /* 8.8 */
  int   at, still, step, now;

  /* out[] holds 1/4096ths of a value until the end */
  for (i = 0; i < TEXTURING_NPIXELS; i++)
    out[i] = CLAMP(in ? in[i] : 128, 0, 255) * 4096;

  depth = params[1] * 4096 / 100;
  stray = params[3] * 256 / 100;
  for (i = 0; i < params[0] * 1000; i++)
  {
    rng_seed(&rng, rng_hash32(seed, i));
    x     = rng_range(&rng, TEXTURING_SIZE * 256);
    y     = rng_range(&rng, TEXTURING_SIZE * 256);
    vx    = 0;
    vy    = 0;
    at    = -1;
    still = 0;
    for (step = 0; step < params[2] && still < 5; step++)
    {
      now = (y >> 8) * TEXTURING_SIZE + (x >> 8);
      still++;
      if (now != at)
      {
        /* never below where it goes, else drops in hollows dig pits */
        if (at >= 0 && out[at] > out[now])
          out[at] -= MIN(depth, out[at] - out[now]);
        at    = now;
        still = 0;
      }

      /* a slope of 1 a pixel adds a quarter of a pixel a step */
      vx = vx * 7 / 8 - texturing_slope(out, x >> 8, y >> 8, 1, 0) / 128;
      vy = vy * 7 / 8 - texturing_slope(out, x >> 8, y >> 8, 0, 1) / 128;
      if (stray > 0)
      {
        vx += rng_range(&rng, stray * 2 + 1) - stray;
        vy += rng_range(&rng, stray * 2 + 1) - stray;
      }
      vx = CLAMP(vx, -256, 256);
      vy = CLAMP(vy, -256, 256);
      x  = (x + vx) & (TEXTURING_SIZE * 256 - 1);
      y  = (y + vy) & (TEXTURING_SIZE * 256 - 1);
    }
  }

  for (i = 0; i < TEXTURING_NPIXELS; i++)
    out[i] = (out[i] + 2048) >> 12;
}

/* Blow in[] (NULL for a flat 128) into streaks in out[]. Each pixel trails a
 * streak of its own random length, mostly short, over the darker pixels
 * downwind of it, and the brightest streak shows. params are Wind's. */
static void texturing_wind(uint32_t   seed,
                           const int *params,
                           const int *in,
                           int       *out)
{
  const double degree = 6.283185307179586 / 360; /* radians */

  int m, d;
  int across[128 + 1], down[128 + 1];
  int fade[256]; /* 8.8 */
  int i, x, y, v, from, h, length;

  m = TEXTURING_SIZE - 1;
  for (d = 0; d <= params[0]; d++)
  {
    across[d] = (int) lrint(d * sin(params[2] * degree));
    down[d]   = (int) lrint(-d * cos(params[2] * degree));
  }
  for (i = 0; i < 256; i++)
    fade[i] = (int) lrint(params[1] / 100.0 * 256 * exp(-4.0 * i / 255));

  for (i = 0; i < TEXTURING_NPIXELS; i++)
  {
    x = i & m;
    y = i >> TEXTURING_LOG2_SIZE;
    v = in ? in[i] : 128;
    out[i] = v;
    if (in == NULL)
      continue;

    for (d = 1; d <= params[0]; d++)
    {
      from = ((y - down[d]) & m) * TEXTURING_SIZE + ((x - across[d]) & m);
      if (in[from] <= v)
        continue;

      h      = (int) (rng_hash32(seed ^ 0x3A7Du, from) & 255);
      length = (h * h * params[0] >> 16) + 1;
      if (d <= length)
        out[i] = MAX(out[i],
                     v + ((in[from] - v) * fade[d * 255 / length] >> 8));
    }
  }
}

/* Move in[] (NULL for a flat 128) about into out[], in a pattern that repeats
 * a whole number of times across the tile. params are Move's. */
static void texturing_move(const int *params, const int *in, int *out)
{
  const double turn = 6.283185307179586; /* radians */

  int    m, repeats, phase;
  double amount;
  int    i, x, y;
  int    wave[TEXTURING_SIZE];
  int    fx, fy, sx, sy;
  double cx, cy, r, a;

  m       = TEXTURING_SIZE - 1;
  amount  = params[1] / 100.0;
  repeats = params[2];
  phase   = params[3];

  for (i = 0; i < TEXTURING_SIZE; i++)
    wave[i] = (int) lrint(amount * (TEXTURING_SIZE / 4) * 256 *
                          sin(turn * i / TEXTURING_SIZE));

  for (y = 0; y < TEXTURING_SIZE; y++)
    for (x = 0; x < TEXTURING_SIZE; x++)
    {
      if (in == NULL)
      {
        *out++ = 128;
        continue;
      }

      /* the place in this copy of the pattern, in 256ths of its side */
      fx = x * repeats & m;
      fy = y * repeats & m;
      sx = x * 256;
      sy = y * 256;
      switch (params[0])
      {
      case TEXTURING_MOVE_MIRROR:
      case TEXTURING_MOVE_KALEIDOSCOPE:
        fx = MIN(fx, TEXTURING_SIZE - fx);
        fy = MIN(fy, TEXTURING_SIZE - fy);
        sx = fx;
        sy = fy;
        if (params[0] == TEXTURING_MOVE_KALEIDOSCOPE)
        {
          sx = MAX(fx, fy);
          sy = MIN(fx, fy);
        }
        sx = sx * 256 / repeats + phase * 256;
        sy = sy * 256 / repeats + phase * 256;
        break;

      case TEXTURING_MOVE_TURN:
        for (i = repeats & 3; i > 0; i--)
        {
          fx = sx;
          sx = sy;
          sy = -fx;
        }
        break;

      case TEXTURING_MOVE_TWIRL:
        cx = fx - TEXTURING_SIZE / 2;
        cy = fy - TEXTURING_SIZE / 2;
        r  = sqrt(cx * cx + cy * cy) / (TEXTURING_SIZE / 2 - 1);
        if (r < 1.0)
        {
          a   = turn * amount * (1.0 - r) * (1.0 - r);
          sx += (int) lrint((cx * cos(a) + cy * sin(a) - cx) * 256 / repeats);
          sy += (int) lrint((cy * cos(a) - cx * sin(a) - cy) * 256 / repeats);
        }
        break;

      case TEXTURING_MOVE_WAVE:
        sx += wave[(fy + phase) & m];
        sy += wave[(fx + phase) & m];
        break;
      }
      *out++ = texturing_sample(in, sx, sy);
    }
}

/* One pixel of a line that Seamless makes: a weighted sum of four pixels of
 * the line it reads. The weights add up to 256. */
typedef struct texturing_tap
{
  unsigned char  at[4];
  unsigned short weight[4];
}
texturing_tap_t;

/* Work out where each pixel along a line comes from. params are Seamless's.
 * Each is a mix of the line and a copy of it moved on, the copy taking over
 * towards the edges, where it carries on from the line's other end. */
static void texturing_seamless_taps(const int      *params,
                                    texturing_tap_t taps[TEXTURING_SIZE])
{
  int              border, period;
  int              x;
  texturing_tap_t *tap;
  int              pos, copy, t, f, w;

  border = params[1] * TEXTURING_SIZE / 100; /* at least 2 */
  period = TEXTURING_SIZE - border;
  for (x = 0; x < TEXTURING_SIZE; x++)
  {
    /* t runs over 0..256 from the strip's first pixel to its last, so that
     * no trace of the copy's own seam shows in the middle */
    if (params[0] == TEXTURING_SEAMLESS_SHIFT)
    {
      pos  = x * 256;
      copy = x + TEXTURING_SIZE / 2;
      t    = MIN(x, TEXTURING_SIZE - 1 - x) * 256 / (border - 1);
    }
    else
    {
      /* the strip stops a pixel short, so that the copy ends on the last */
      pos  = x * period * 256 / TEXTURING_SIZE;
      copy = (pos >> 8) + period;
      t    = pos / (border - 1);
    }

    /* squeeze the fade into the middle of the strip, then smooth it */
    if (params[2] > 0)
      t = CLAMP((t - 128) * 100 / params[2] + 128, 0, 256);
    else
      t = t < 128 ? 0 : 256;
    w = 256 - (t * t * (3 * 256 - 2 * t) >> 16);

    f              = pos & 255;
    tap            = &taps[x];
    tap->at[0]     = (unsigned char) (pos >> 8);
    tap->at[1]     = (unsigned char) ((pos >> 8) + 1);
    tap->at[2]     = (unsigned char) copy;
    tap->at[3]     = (unsigned char) (copy + 1);
    tap->weight[1] = (unsigned short) ((256 - w) * f >> 8);
    tap->weight[0] = (unsigned short) (256 - w - tap->weight[1]);
    tap->weight[3] = (unsigned short) (w * f >> 8);
    tap->weight[2] = (unsigned short) (w - tap->weight[3]);
  }
}

/* Make image tile, in place: its rows, then its columns. params are
 * Seamless's. */
static void texturing_seamless(const int *params, pixelfmt_rgba8888_t *image)
{
  texturing_tap_t        taps[TEXTURING_SIZE];
  int                    pass, step, line, i, j;
  pixelfmt_rgba8888_t   *p;
  pixelfmt_rgba8888_t    was[TEXTURING_SIZE];
  const texturing_tap_t *tap;
  uint32_t               even, odd; /* two channels each, 8.8 */

  texturing_seamless_taps(params, taps);
  for (pass = 0; pass < 2; pass++)
  {
    step = pass ? TEXTURING_SIZE : 1;
    for (line = 0; line < TEXTURING_SIZE; line++)
    {
      p = image + line * (TEXTURING_SIZE / step);
      for (i = 0; i < TEXTURING_SIZE; i++)
        was[i] = p[i * step];

      for (i = 0; i < TEXTURING_SIZE; i++)
      {
        tap  = &taps[i];
        even = 0x00800080; /* to round */
        odd  = 0x00800080;
        for (j = 0; j < 4; j++)
        {
          even += (was[tap->at[j]] & 0x00FF00FF) * tap->weight[j];
          odd  += ((was[tap->at[j]] >> 8) & 0x00FF00FF) * tap->weight[j];
        }
        p[i * step] = ((even >> 8) & 0x00FF00FF) | (odd & 0xFF00FF00);
      }
    }
  }
}

/* Non-zero if pixels i and j are within tolerance of each other in values, or
 * in every channel of image if values is NULL. */
static int texturing_similar(const int                 *values,
                             const pixelfmt_rgba8888_t *image,
                             int                        tolerance,
                             int                        i,
                             int                        j)
{
  int shift;

  if (values != NULL)
    return abs(values[i] - values[j]) <= tolerance;

  for (shift = 0; shift < 24; shift += 8)
    if (abs((int) (image[i] >> shift & 255) -
            (int) (image[j] >> shift & 255)) > tolerance)
      return 0;
  return 1;
}

/* Turn the hue of a pixel by a number of degrees, at least -360, and scale its
 * brightness, keeping its alpha. */
static pixelfmt_rgba8888_t texturing_tint(pixelfmt_rgba8888_t pixel,
                                          double              turn,
                                          double              light)
{
  colour_t          c;
  colourspace_rgb_t rgb;
  colourspace_hsv_t hsv;

  c.primary = pixel;
  colourspace_from_colour(c, &rgb);
  colourspace_rgb_to_hsv(&rgb, &hsv);
  hsv.h += turn + 360.0;
  hsv.v  = MIN(hsv.v * light, 1.0);
  colourspace_hsv_to_rgb(&hsv, &rgb);

  return (colourspace_to_colour(&rgb).primary & 0x00FFFFFFu) |
         (pixel & 0xFF000000u);
}

/* Copy image in (NULL for flat grey) into out, changing each region of it by
 * its own random amounts. A region is the pixels joined to its first, in
 * reading order and wrapped, that are similar to that one, by values or by in
 * if NULL. params are Regions's. */
static result_t texturing_regions(uint32_t                   seed,
                                  const int                 *params,
                                  const pixelfmt_rgba8888_t *in,
                                  const int                 *values,
                                  pixelfmt_rgba8888_t       *out)
{
  int                 m;
  unsigned char      *seen;
  int                *stack; /* each pixel goes on it once at most */
  int                 first, n;
  uint32_t            h;
  int                 dx, dy;
  double              turn, light;
  int                 i, x, y, j, k;
  int                 next[4];
  pixelfmt_rgba8888_t pixel;

  if (in == NULL && values == NULL)
  {
    texturing_copy_image(NULL, out);
    return result_OK;
  }

  m     = TEXTURING_SIZE - 1;
  seen  = calloc(TEXTURING_NPIXELS, sizeof(*seen));
  stack = malloc(TEXTURING_NPIXELS * sizeof(*stack));
  if (seen == NULL || stack == NULL)
  {
    free(stack);
    free(seen);
    return result_OOM;
  }

  for (first = 0; first < TEXTURING_NPIXELS; first++)
  {
    if (seen[first])
      continue;

    h     = rng_hash32(seed ^ 0x69C3u, first);
    dx    = ((int) (h & 255) - 128) * params[1] / 100;
    dy    = ((int) (h >> 8 & 255) - 128) * params[1] / 100;
    turn  = ((int) (h >> 16 & 255) - 128) / 128.0 * params[2];
    light = 1.0 + ((int) (h >> 24) - 128) / 128.0 * params[3] / 100;

    seen[first] = 1;
    stack[0]    = first;
    n           = 1;
    while (n > 0)
    {
      i     = stack[--n];
      x     = i & m;
      y     = i >> TEXTURING_LOG2_SIZE;
      j     = ((y + dy) & m) * TEXTURING_SIZE + ((x + dx) & m);
      pixel = in ? in[j] : colour_rgb(128, 128, 128).primary;
      if (params[2] > 0 || params[3] > 0)
        pixel = texturing_tint(pixel, turn, light);
      out[i] = pixel;

      next[0] = y * TEXTURING_SIZE + ((x + 1) & m);
      next[1] = y * TEXTURING_SIZE + ((x - 1) & m);
      next[2] = ((y + 1) & m) * TEXTURING_SIZE + x;
      next[3] = ((y - 1) & m) * TEXTURING_SIZE + x;
      for (k = 0; k < 4; k++)
        if (!seen[next[k]] &&
            texturing_similar(values, in, params[0], first, next[k]))
        {
          seen[next[k]] = 1;
          stack[n++]    = next[k];
        }
    }
  }

  free(stack);
  free(seen);

  return result_OK;
}

static void *texturing_passed(int kind, void *const inputs[]);

/* nodegraph_evaluate_t for every kind */
static result_t texturing_evaluate(void       *state,
                                   void *const inputs[],
                                   void      **output)
{
  result_t          rc;
  texturing_node_t *n;
  const int        *a, *b;
  int               mul, i, va;
  texturing_expr_t  expr;

  rc = result_OK;
  n  = state;
  a  = inputs[0];
  b  = inputs[1];

  if (n->muted)
  {
    /* the source's own output, so no copy; NULL reads as unlinked */
    *output = texturing_passed(n->kind, inputs);
    return result_OK;
  }

  switch (n->kind)
  {
  case TEXTURING_NODE_TONE:
    texturing_tone(texturing_seed_of(inputs[TEXTURING_TONE_SEED]),
                   (const texturing_tone_t *) n->params, a, n->out.values);
    break;

  case TEXTURING_NODE_BLEND:
    mul = n->params[0] * 256 / 100;
    for (i = 0; i < TEXTURING_NPIXELS; i++)
    {
      va               = a ? a[i] : 128;
      n->out.values[i] = va + (((b ? b[i] : 128) - va) * mul >> 8);
    }
    break;

  case TEXTURING_NODE_FILL:
    for (i = 0; i < TEXTURING_NPIXELS; i++)
      n->out.values[i] = n->params[0];
    break;

  case TEXTURING_NODE_MATHS:
    texturing_maths(n->params[0], a, b, n->out.values);
    break;

  case TEXTURING_NODE_CURVE:
    rc = texturing_curve(n->params, a, n->out.values);
    break;

  case TEXTURING_NODE_RELIEF:
    texturing_relief(n->params, a, b, n->out.values);
    break;

  case TEXTURING_NODE_WARP:
    texturing_warp(texturing_seed_of(inputs[TEXTURING_WARP_SEED]), n->params,
                   a, inputs[TEXTURING_WARP_DISPLACEMENT], n->out.values);
    break;

  case TEXTURING_NODE_MOVE:
    texturing_move(n->params, a, n->out.values);
    break;

  case TEXTURING_NODE_CAUSTICS:
    rc = texturing_caustics(n->params, a, n->out.values);
    break;

  case TEXTURING_NODE_EROSION:
    texturing_erosion(texturing_seed_of(inputs[TEXTURING_WEAR_SEED]),
                      n->params, a, n->out.values);
    break;

  case TEXTURING_NODE_WIND:
    texturing_wind(texturing_seed_of(inputs[TEXTURING_WEAR_SEED]), n->params,
                   a, n->out.values);
    break;

  case TEXTURING_NODE_SEAMLESS:
    texturing_copy_image(inputs[0], n->out.image);
    texturing_seamless(n->params, n->out.image);
    break;

  case TEXTURING_NODE_NORMALS:
    texturing_normals(n->params, a, n->out.image);
    break;

  case TEXTURING_NODE_REGIONS:
    rc = texturing_regions(texturing_seed_of(inputs[TEXTURING_REGIONS_SEED]),
                           n->params, inputs[0],
                           inputs[TEXTURING_REGIONS_VALUES], n->out.image);
    break;

  case TEXTURING_NODE_OUTPUT:
    texturing_copy_image(inputs[0], n->ctx->pixels);
    break;

  case TEXTURING_NODE_SEED:
    *output = n->params;
    return result_OK;

  case TEXTURING_NODE_COLOURS:
    texturing_palette(n->params[0], n->out.palette);
    break;

  case TEXTURING_NODE_RAMP:
    colourspace_ramp(n->stops, n->nstops, n->out.palette, 256, n->blend);
    break;

  case TEXTURING_NODE_COLOURISE:
    texturing_colourise(inputs[TEXTURING_COLOURISE_SCHEME], a,
                        n->out.image);
    break;

  case TEXTURING_NODE_EFFECTS:
    rc = texturing_effects(n, inputs[0]);
    break;

  case TEXTURING_NODE_PICTURE:
    /* a loaded picture already sits in out.image */
    if (!n->params[0])
      texturing_copy_image(NULL, n->out.image);
    break;

  case TEXTURING_NODE_EXPRESSION:
    rc = texturing_expr_compile(n->formula, &expr, NULL);
    if (rc == result_OK)
      texturing_expr_run(&expr,
                         texturing_seed_of(inputs[TEXTURING_EXPRESSION_SEED]),
                         a, b, n->out.values);
    break;

  default:
    texturing_fill(texturing_seed_of(inputs[TEXTURING_GENERATOR_SEED]),
                   n->kind, n->params, n->out.values);
    break;
  }

  *output = &n->out;
  return rc;
}

static void texturing_destroy(void *state)
{
  texturing_node_t *n;

  n = state;
  if (n->client != NULL && n->ctx->forget != NULL)
    n->ctx->forget(n->client);
  free(n);
}

#define TEXTURING_GENERATOR(name) \
  { name, 1, { TEXTURING_TYPE_SEED }, TEXTURING_TYPE_VALUES, \
    texturing_evaluate, texturing_destroy }

static const nodegraph_class_t texturing_classes[TEXTURING_NNODES] =
{
  TEXTURING_GENERATOR("Clouds"),
  TEXTURING_GENERATOR("Marble"),
  TEXTURING_GENERATOR("Wood"),
  TEXTURING_GENERATOR("Cells"),
  TEXTURING_GENERATOR("Stone"),
  TEXTURING_GENERATOR("Weave"),
  TEXTURING_GENERATOR("Veins"),
  TEXTURING_GENERATOR("Checks"),
  TEXTURING_GENERATOR("Gradient"),
  TEXTURING_GENERATOR("Stripes"),
  TEXTURING_GENERATOR("Dots"),
  TEXTURING_GENERATOR("Bricks"),
  TEXTURING_GENERATOR("Scatter"),
  TEXTURING_GENERATOR("Tiles"),
  TEXTURING_GENERATOR("Turbulence"),
  TEXTURING_GENERATOR("Water"),
  TEXTURING_GENERATOR("Scratches"),
  { "Tone", 2, { TEXTURING_TYPE_VALUES, TEXTURING_TYPE_SEED },
    TEXTURING_TYPE_VALUES, texturing_evaluate, texturing_destroy },
  { "Blend", 2, { TEXTURING_TYPE_VALUES, TEXTURING_TYPE_VALUES },
    TEXTURING_TYPE_VALUES, texturing_evaluate, texturing_destroy },
  { "Fill", 0, { 0 }, TEXTURING_TYPE_VALUES, texturing_evaluate,
    texturing_destroy },
  { "Maths", 2, { TEXTURING_TYPE_VALUES, TEXTURING_TYPE_VALUES },
    TEXTURING_TYPE_VALUES, texturing_evaluate, texturing_destroy },
  { "Curve", 1, { TEXTURING_TYPE_VALUES }, TEXTURING_TYPE_VALUES,
    texturing_evaluate, texturing_destroy },
  { "Relief", 2, { TEXTURING_TYPE_VALUES, TEXTURING_TYPE_VALUES },
    TEXTURING_TYPE_VALUES, texturing_evaluate, texturing_destroy },
  { "Warp", 3, { TEXTURING_TYPE_VALUES, TEXTURING_TYPE_SEED,
                 TEXTURING_TYPE_VALUES },
    TEXTURING_TYPE_VALUES, texturing_evaluate, texturing_destroy },
  { "Move", 1, { TEXTURING_TYPE_VALUES }, TEXTURING_TYPE_VALUES,
    texturing_evaluate, texturing_destroy },
  { "Caustics", 1, { TEXTURING_TYPE_VALUES }, TEXTURING_TYPE_VALUES,
    texturing_evaluate, texturing_destroy },
  { "Erosion", 2, { TEXTURING_TYPE_VALUES, TEXTURING_TYPE_SEED },
    TEXTURING_TYPE_VALUES, texturing_evaluate, texturing_destroy },
  { "Wind", 2, { TEXTURING_TYPE_VALUES, TEXTURING_TYPE_SEED },
    TEXTURING_TYPE_VALUES, texturing_evaluate, texturing_destroy },
  { "Seamless", 1, { TEXTURING_TYPE_IMAGE }, TEXTURING_TYPE_IMAGE,
    texturing_evaluate, texturing_destroy },
  { "Normals", 1, { TEXTURING_TYPE_VALUES }, TEXTURING_TYPE_IMAGE,
    texturing_evaluate, texturing_destroy },
  { "Regions", 3, { TEXTURING_TYPE_IMAGE, TEXTURING_TYPE_VALUES,
                    TEXTURING_TYPE_SEED },
    TEXTURING_TYPE_IMAGE, texturing_evaluate, texturing_destroy },
  { "Output", 1, { TEXTURING_TYPE_IMAGE }, nodegraph_NO_OUTPUT,
    texturing_evaluate, texturing_destroy },
  { "Colours", 0, { 0 }, TEXTURING_TYPE_SCHEME, texturing_evaluate,
    texturing_destroy },
  { "Seed", 0, { 0 }, TEXTURING_TYPE_SEED, texturing_evaluate,
    texturing_destroy },
  { "Colourise", 2, { TEXTURING_TYPE_VALUES, TEXTURING_TYPE_SCHEME },
    TEXTURING_TYPE_IMAGE, texturing_evaluate, texturing_destroy },
  { "Effects", 1, { TEXTURING_TYPE_IMAGE }, TEXTURING_TYPE_IMAGE,
    texturing_evaluate, texturing_destroy },
  { "Picture", 0, { 0 }, TEXTURING_TYPE_IMAGE, texturing_evaluate,
    texturing_destroy },
  { "Ramp", 0, { 0 }, TEXTURING_TYPE_SCHEME, texturing_evaluate,
    texturing_destroy },
  { "Expression", 3, { TEXTURING_TYPE_VALUES, TEXTURING_TYPE_VALUES,
                       TEXTURING_TYPE_SEED },
    TEXTURING_TYPE_VALUES, texturing_evaluate, texturing_destroy }
};

int texturing_can_mute(int kind)
{
  const nodegraph_class_t *cls;
  int                      i;

  cls = &texturing_classes[kind];
  for (i = 0; i < cls->ninputs; i++)
    if (cls->input_types[i] == cls->output_type)
      return 1;
  return 0;
}

/* What a muted node of kind gives: its first linked input of its output's
 * type, or NULL. A Relief prefers its base, as that is what no relief at all
 * leaves. */
static void *texturing_passed(int kind, void *const inputs[])
{
  const nodegraph_class_t *cls;
  int                      i;

  if (kind == TEXTURING_NODE_RELIEF && inputs[1] != NULL)
    return inputs[1];

  cls = &texturing_classes[kind];
  for (i = 0; i < cls->ninputs; i++)
    if (cls->input_types[i] == cls->output_type && inputs[i] != NULL)
      return inputs[i];
  return NULL;
}

result_t texturing_node_add(nodegraph_t           *graph,
                            const texturing_ctx_t *ctx,
                            int                    kind,
                            const int             *params,
                            int                    x,
                            int                    y,
                            nodegraph_node_t      *node)
{
  result_t          rc;
  texturing_node_t *n;

  n = malloc(sizeof(*n));
  if (n == NULL)
    return result_OOM;

  n->ctx    = ctx;
  n->kind   = kind;
  n->muted  = 0;
  n->used   = 0;
  n->client = NULL;
  memcpy(n->params, params ? params : texturing_defaults[kind],
         sizeof(n->params));

  /* a Ramp starts as Sky */
  n->nstops = texturing_scheme_stops(TEXTURING_SCHEME_SKY, n->stops);
  n->blend  = colourspace_BLEND_RGB;

  /* an Expression starts as an egg box, whose whole waves tile */
  strcpy(n->formula, "0.5 + 0.5 * sin(4 * x) * sin(4 * y)");

  rc = nodegraph_add(graph, &texturing_classes[kind], n, x, y, node);
  if (rc != result_OK)
    free(n);

  return rc;
}

result_t texturing_picture_load(texturing_node_t *n, const char *path)
{
  result_t                   rc;
  bitmap_t                   source;
  bitmap_t                  *sized;
  const pixelfmt_rgba8888_t *row;
  int                        x, y;

  rc = bitmap_load_deep(NULL, &source, path, pixelfmt_rgba8888);
  if (rc != result_OK)
    return rc;

  /* ponytail: stretched to the square tile, not cropped; a Seamless node
   * after it makes the edges meet */
  rc = bitmap_resize(NULL, &source, SIZE2D(TEXTURING_SIZE, TEXTURING_SIZE),
                     bitmap_resample_LANCZOS3, 0, &sized);
  free(source.base);
  if (rc != result_OK)
    return rc;

  for (y = 0; y < TEXTURING_SIZE; y++)
  {
    row = (const pixelfmt_rgba8888_t *)
          ((const unsigned char *) sized->base + y * sized->rowbytes);
    for (x = 0; x < TEXTURING_SIZE; x++)
      n->out.image[y * TEXTURING_SIZE + x] =
        row[x] | (pixelfmt_rgba8888_t) PIXELFMT_MAKE_RGBA8888(0, 0, 0, 255);
  }
  bitmap_destroy(NULL, sized);

  n->params[0] = 1;
  return result_OK;
}

result_t texturing_formula_set(texturing_node_t *n,
                               const char       *formula,
                               const char      **bad)
{
  result_t         rc;
  texturing_expr_t expr;

  rc = texturing_expr_compile(formula, &expr, bad);
  if (rc == result_OK)
    strcpy(n->formula, formula); /* any longer would not compile */
  return rc;
}

texturing_node_t *texturing_node(nodegraph_t *graph, nodegraph_node_t node)
{
  return nodegraph_state(graph, node);
}

void texturing_node_copy(texturing_node_t *to, const texturing_node_t *from)
{
  void *client;

  /* a Picture's image is in its out, so that goes too */
  client     = to->client;
  *to        = *from;
  to->client = client;
}

/* Mark node and all it depends on. */
static void texturing_mark(nodegraph_t *graph, nodegraph_node_t node)
{
  texturing_node_t *n;
  int               i;

  n = texturing_node(graph, node);
  if (n == NULL || n->used)
    return;

  n->used = 1;
  for (i = 0; i < nodegraph_class(graph, node)->ninputs; i++)
    texturing_mark(graph, nodegraph_source(graph, node, i));
}

int texturing_mark_used(nodegraph_t *graph)
{
  nodegraph_node_t n;
  int              nunused;

  for (n = nodegraph_next(graph, nodegraph_NONE); n != nodegraph_NONE;
       n = nodegraph_next(graph, n))
    texturing_node(graph, n)->used = 0;

  for (n = nodegraph_next(graph, nodegraph_NONE); n != nodegraph_NONE;
       n = nodegraph_next(graph, n))
    if (texturing_node(graph, n)->kind == TEXTURING_NODE_OUTPUT)
      texturing_mark(graph, n);

  nunused = 0;
  for (n = nodegraph_next(graph, nodegraph_NONE); n != nodegraph_NONE;
       n = nodegraph_next(graph, n))
    nunused += !texturing_node(graph, n)->used;
  return nunused;
}

result_t texturing_chain(nodegraph_t            *graph,
                         const texturing_ctx_t  *ctx,
                         uint32_t                seed,
                         int                     kind,
                         const int              *params,
                         const texturing_tone_t *tone,
                         int                     scheme)
{
  result_t         rc;
  nodegraph_node_t n, gen, tn, cz, out, col, sd;
  int              tparams[TEXTURING_NPARAMS];
  int              cparams[TEXTURING_NPARAMS];
  int              sparams[TEXTURING_NPARAMS];

  while ((n = nodegraph_next(graph, nodegraph_NONE)) != nodegraph_NONE)
    (void) nodegraph_remove(graph, n);

  memset(tparams, 0, sizeof(tparams));
  memcpy(tparams, tone, sizeof(*tone));
  memset(cparams, 0, sizeof(cparams));
  cparams[0] = scheme;
  memset(sparams, 0, sizeof(sparams));
  sparams[0] = (int) seed;

  /* a row with room between nodes for the links to show, the Seed, Colours
   * and Output below, all on the node view's 16-pixel grid */
  rc = texturing_node_add(graph, ctx, kind, params, 16, 32, &gen);
  if (rc == result_OK)
    rc = texturing_node_add(graph, ctx, TEXTURING_NODE_TONE, tparams, 176,
                            32, &tn);
  if (rc == result_OK)
    rc = texturing_node_add(graph, ctx, TEXTURING_NODE_COLOURISE, NULL, 336,
                            32, &cz);
  if (rc == result_OK)
    rc = texturing_node_add(graph, ctx, TEXTURING_NODE_OUTPUT, NULL, 336,
                            128, &out);
  if (rc == result_OK)
    rc = texturing_node_add(graph, ctx, TEXTURING_NODE_COLOURS, cparams, 176,
                            128, &col);
  if (rc == result_OK)
    rc = texturing_node_add(graph, ctx, TEXTURING_NODE_SEED, sparams, 16,
                            128, &sd);
  if (rc == result_OK)
    rc = nodegraph_link(graph, sd, gen, TEXTURING_GENERATOR_SEED);
  if (rc == result_OK)
    rc = nodegraph_link(graph, sd, tn, TEXTURING_TONE_SEED);
  if (rc == result_OK)
    rc = nodegraph_link(graph, gen, tn, 0);
  if (rc == result_OK)
    rc = nodegraph_link(graph, tn, cz, 0);
  if (rc == result_OK)
    rc = nodegraph_link(graph, col, cz, TEXTURING_COLOURISE_SCHEME);
  if (rc == result_OK)
    rc = nodegraph_link(graph, cz, out, 0);

  return rc;
}

void texturing_dirty_all(nodegraph_t *graph)
{
  nodegraph_node_t n;

  for (n = nodegraph_next(graph, nodegraph_NONE); n != nodegraph_NONE;
       n = nodegraph_next(graph, n))
    nodegraph_dirty(graph, n);
}
