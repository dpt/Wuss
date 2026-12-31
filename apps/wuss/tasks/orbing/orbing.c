/* wuss/tasks/orbing/orbing.c -- KPT Spheroid Designer-style lit sphere */

#ifdef WUSS_APP

#include <math.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef FORTIFY
#include "fortify/fortify.h"
#endif

#include "base/debug.h"
#include "base/utils.h"
#include "framebuf/bitmap.h"
#include "framebuf/colour.h"
#include "framebuf/pixelfmt.h"
#include "framebuf/screen.h"
#include "geom/box.h"
#include "geom/stack.h"
#include "utils/array.h"
#include "utils/rng.h"
#include "wuss/component/colourpicker.h"
#include "wuss/gadget/colourset.h"
#include "wuss/icon-spec.h"
#include "wuss/icon.h"
#include "wuss/menu.h"
#include "wuss/task.h"
#include "wuss/window.h"

#include "../apps.h"
#include "../common/displaymenu.h"
#include "../common/taskapp.h"
#include "../common/common.h"
#include "../texturing/texturing-gen.h"

#define ORBING_NLIGHTS   4
#define ORBING_NROWS     7 /* control strip slider rows */
#define ORBING_NCOLOURS  3 /* control strip colour sets */
#define ORBING_NPRESETS  7 /* rows in orbing_presets */
#define ORBING_NTEXTURES 8 /* rows in orbing_textures */

/* icons in the strip: the three frames, label / slider / value per row,
 * then the On option */
enum
{
  SI_BACKDROP,
  SI_SPHERE,
  SI_LIGHT,
  SI_ROW,
  SI_ON_LABEL = SI_ROW + 3 * ORBING_NROWS,
  SI_ON,
  SI__LIMIT
};

/* one of the fixed lights: a unit direction from the sphere's centre (x
 * right, y up, z towards the viewer; negative z is behind the sphere), a
 * colour, an intensity in percent (100 = the colour as-is) and the size and
 * sharpness of the highlight it makes */
typedef struct orbing_light
{
  int      on;
  double   x, y, z;
  colour_t colour;
  int      intensity;
  int      size;      /* 0..100: highlight size */
  int      sharpness; /* 0..100: highlight edge hardness */
}
orbing_light_t;

/* window task: a single sphere, shaded per pixel by up to four coloured lights,
 * in the spirit of Kai's Power Tools' Spheroid Designer. The sphere fills the
 * window beside a left hand pane, a control strip framed in three groups:
 * Background (its colour set), Sphere (ambient, glow, its colour set and the
 * depth and scale of the bump texture that Menu > Texture picks) and the
 * current light's (its highlight size and sharpness, its level, an On option
 * and its colour set); the sphere scales with the window. Each lit
 * light shows as a ring marker (dotted when behind the sphere, filled when current). A
 * SELECT click on a marker makes that light current; anywhere else it moves the
 * current light there (turning it on), and dragging keeps moving it. The arrow
 * keys move it too, a pixel at a time (eight with Shift). Inside the disc the
 * light faces the surface under the pointer; the band just outside wraps it
 * round to the back. Menu > Light (or keys 1-4) picks the current light; O
 * switches it on or off, as its On option does. Each colour set's button
 * opens a true-colour picker on its colour; Light colour... (C) opens it on
 * the current light's. Dithering picks how the preview is blitted to a paletted screen.
 * Mutate (M) nudges the sliders, the lit lights' directions and the colours'
 * hues; Randomise (^R) picks every setting afresh, keeping at least one light
 * on; Presets sets every setting to a stored look; Reset (R) restores the
 * defaults; Save (F3) opens a Save As dialogue
 * that writes the sphere alone, transparent outside its edge. */
typedef struct orbing_task
{
  taskapp_instance_t base;
  wuss_window_t     *pane;          /* holds the control strip */
  wuss_menu_item_t   menu_items[9]; /* per-instance, not a shared static */
  /* "Light" submenu: one row per light */
  wuss_menu_item_t   light_items[ORBING_NLIGHTS];
  wuss_menu_t        light_menu;
  /* "Texture" submenu: one row per texture */
  wuss_menu_item_t   texture_items[ORBING_NTEXTURES];
  wuss_menu_t        texture_menu;
  /* "Presets" submenu: one row per preset */
  wuss_menu_item_t   preset_items[ORBING_NPRESETS];
  wuss_menu_t        preset_menu;
  displaymenu_t       display;    /* "Display" submenu */
  screen_dither_t    dithering;  /* how the preview is blitted */
  int                current;    /* index of the light a drag moves */
  int                dragging;   /* non-zero while a SELECT drag is live */
  orbing_light_t   lights[ORBING_NLIGHTS];
  colour_t           sphere;     /* surface colour */
  colour_t           background; /* colour outside the sphere */
  int                ambient;    /* 0..100 */
  int                glow;       /* 0..100: rim light in the surface colour */
  int                texture;    /* ORBING_TEXTURE_* */
  int                bump;       /* 0..100: depth of the texture's relief */
  int                scale;      /* 0..100: size of the texture's features */
  uint32_t           seed;       /* the texture's */
  float            (*slopes)[2]; /* the texture's slope along x and y at each
                                  * texel, or NULL until one is used */
  int                slopes_texture; /* what slopes was made from */
  int                slopes_blur;
  uint32_t           slopes_seed;
  wuss_slider_row_t  rows[ORBING_NROWS];
  wuss_icon_t       *light_frame; /* captioned with the current light */
  wuss_icon_t       *on_icon;     /* the current light's On option */
  wuss_icon_t       *strip_icons[SI__LIMIT]; /* moved on relayout */
  wuss_colourset_t  *colour_sets[ORBING_NCOLOURS]; /* sphere, background,
                                                     * current light */
  rng_t              rng;        /* for Mutate and Randomise */
  wuss_colourpicker_t *picker;      /* any 24-bit colour */
  int                  picker_which; /* ORBING_COLOUR_* it edits */
  int                  picker_light; /* index of the light it edits */
  unsigned int        *pixels;       /* preview paint buffer; only ever grows */
  int                  allocated;    /* elements in pixels */
}
orbing_task_t;

/* After Kai's Power Tools 3's Spheroid Designer (MetaTools, 1995): one big
 * sphere lit by up to four coloured lights, with knobs for the highlight's
 * size and sharpness, a rim glow and an ambient floor.
 *
 * Each pixel inside the sphere's disc takes its surface normal N straight
 * from its position (the sphere is viewed orthographically, so the viewer
 * direction V is always +z). Per light L:
 *
 *   diffuse  = max(0, N.L) * light colour * sphere colour
 *   specular = smoothstep(max(0, N.H) ^ e) * light colour, H = |L + V|
 *
 * where the highlight size picks the exponent e and its sharpness narrows
 * the smoothstep around 0.5. Glow adds (1 - N.V)^3 of the sphere colour at
 * the rim and ambient a flat share of it. The sum is clamped, then blended
 * over the background by the pixel's disc coverage so the edge is
 * anti-aliased.
 *
 * A texture is a height map from Texturing's generators. It bends N against
 * the slope of the heights before the shading above (Blinn's bump mapping),
 * so the outline stays round. The Lambert azimuthal equal-area projection
 * centred on V wraps it on: that has no seam or pole on the visible side.
 *
 * A light is placed by pointing at the sphere: inside the disc it takes the
 * surface normal under the pointer. A band ORBING_WRAP radii wide just
 * outside the disc wraps round to the back hemisphere, z falling from 0 at
 * the rim to -1 at the band's outer edge, so rim and back lighting stay in
 * reach. Markers use the inverse, so a back light's marker sits in the band
 * where the pointer that placed it was. */

#define ORBING_STRIP  176  /* control strip pane's least width, px */
#define ORBING_MARGIN 8    /* px between the wrap band and the window edge */
#define ORBING_WRAP   0.25 /* wrap band width, in sphere radii */
#define ORBING_MARKER 4    /* marker ring radius, px */
#define ORBING_GRAB   6    /* px from a marker a click selects it */
#define ORBING_NUDGE  1    /* px an arrow key moves the current light */
#define ORBING_SHOVE  8    /* px a Shift-arrow moves it */

#define ORBING_DITHER_TILE 64 /* px; the blue-noise map's size */

#define ORBING_MAX_BLUR 8 /* texels; only a tiny sphere wants more */

#define ORBING_SPEC_STEPS 128 /* highlight table's; it is lerped between */

#define ORBING_MUTATE_SLIDER 15   /* max slider nudge, % of its range */
#define ORBING_MUTATE_LIGHT  0.35 /* max direction nudge, ~sin(20 deg) */
#define ORBING_MUTATE_HUE    0.2  /* max hue turn, radians */

enum
{
  ORBING_MENU_SAVE = 0,
  ORBING_MENU_DISPLAY,
  ORBING_MENU_LIGHT,
  ORBING_MENU_TEXTURE,
  ORBING_MENU_PRESETS,
  ORBING_MENU_LIGHT_COLOUR,
  ORBING_MENU_MUTATE,
  ORBING_MENU_RANDOMISE,
  ORBING_MENU_RESET
};

/* the strip's colour sets */
enum
{
  ORBING_COLOUR_SPHERE,
  ORBING_COLOUR_BACKGROUND,
  ORBING_COLOUR_LIGHT /* the current light's */
};

/* control strip rows, top to bottom */
enum
{
  ORBING_ROW_AMBIENT,
  ORBING_ROW_GLOW,
  ORBING_ROW_BUMP,      /* this and the next do nothing with no texture */
  ORBING_ROW_SCALE,
  ORBING_ROW_SIZE,      /* this and the rest are the current light's */
  ORBING_ROW_SHARPNESS,
  ORBING_ROW_INTENSITY /* the current light's */
};

static const struct
{
  const char *label;
  int         max;
  const char *fmt;
}
orbing_rows[ORBING_NROWS] =
{
  { "Ambient", 100, NULL   },
  { "Glow",    100, NULL   },
  { "Bump",    100, NULL   },
  { "Scale",   100, NULL   },
  { "Size",    100, NULL   },
  { "Sharp",   100, NULL   },
  { "Level",   200, "%d%%" }
};

/* rows of orbing_textures */
enum
{
  ORBING_TEXTURE_NONE,
  ORBING_TEXTURE_BRICKED,
  ORBING_TEXTURE_COBBLED,
  ORBING_TEXTURE_DIMPLED,
  ORBING_TEXTURE_HAMMERED,
  ORBING_TEXTURE_RIPPLED,
  ORBING_TEXTURE_ROCKY,
  ORBING_TEXTURE_WRINKLED
};

/* the bump textures: a Texturing generator whose values are read as heights.
 * None comes first; the rest are sorted by name */
static const struct
{
  const char *name;
  int         sunken; /* non-zero if high values are low ground */
  int         kind;
  int         params[TEXTURING_NPARAMS];
}
orbing_textures[ORBING_NTEXTURES] =
{
  { "None",     0, 0,                     { 0                } },
  { "Bricked",  0, TEXTURING_KIND_BRICKS, { 3,   2,   6,  30 } },
  { "Cobbled",  0, TEXTURING_KIND_CELLS,  { 3, 100,  80, 100 } },
  { "Dimpled",  1, TEXTURING_KIND_DOTS,   { 3,  90, 100,   1 } },
  { "Hammered", 0, TEXTURING_KIND_CELLS,  { 3, 100, 100,   0 } },
  { "Rippled",  0, TEXTURING_KIND_MARBLE, { 2,   4,   4,   0 } },
  { "Rocky",    0, TEXTURING_KIND_CLOUDS, { 2, 100,   6,   0 } },
  { "Wrinkled", 0, TEXTURING_KIND_WOOD,   { 2,  12,   0,   4 } }
};

/* the Light frame's caption and the Light submenu's rows */
static const char *const orbing_light_names[ORBING_NLIGHTS] =
{
  "Light 1", "Light 2", "Light 3", "Light 4"
};

/* stack items for the control strip: a VBOX of three frames, the
 * background's colour set above the sphere's settings above the current
 * light's, the latter two a VBOX of label / slider / value rows; the Sphere
 * frame starts with its colour set, the Light frame with an On option and the
 * light's colour set, each on its own line. A box lays out its children in
 * index order, so these lines come before the rows */
enum
{
  SS_ROOT,
  SS_BACKDROP, /* frame round the background's colour set */
  SS_SPHERE,   /* frame round the global rows */
  SS_LIGHT,    /* frame round the per-light rows */
  SS_ON_LINE,  /* the On label and option, then a spacer taking the rest */
  SS_ON_LABEL,
  SS_ON,
  SS_ON_SPACER,
  SS_COLOUR,   /* the colour sets, in ORBING_COLOUR_* order */
  SS_ROW = SS_COLOUR + ORBING_NCOLOURS, /* first row; each row is SS_ROW +
                                           * 4 * n, then its three leaves */
  SS__LIMIT = SS_ROW + 4 * ORBING_NROWS
};

#define SS_G_LABEL      1 /* size groups, see stack_item_t::group */
#define SS_G_VALUE      2
#define SS_SLIDER_MIN_W (64)

/* heights and frame pads are zero here: orbing_strip_items sets them from the
 * desktop font */
#define SS_FRAME(parent_) \
  { .kind = stack_KIND_VBOX, .parent = (parent_), .axis_size = STACK_HUG, \
    .gap = wuss_STD_GAP, .align = stack_ALIGN_FILL }

/* a full-width line: a colour set */
#define SS_LINE(frame) \
  STACK_LEAF(frame, 0, 0, stack_ALIGN_FILL)

#define SS_ROW_ITEMS(n, frame) \
  [SS_ROW + 4 * (n)]     = STACK_HBOX(frame, 0, wuss_STD_GAP, stack_ALIGN_START), \
  [SS_ROW + 4 * (n) + 1] = STACK_LEAF_GROUP(SS_ROW + 4 * (n), 0, 0, stack_ALIGN_CENTRE, SS_G_LABEL), \
  [SS_ROW + 4 * (n) + 2] = STACK_LEAF_EX(SS_ROW + 4 * (n), 0, 0, stack_ALIGN_CENTRE, 1, SS_SLIDER_MIN_W, 0), \
  [SS_ROW + 4 * (n) + 3] = STACK_LEAF_GROUP(SS_ROW + 4 * (n), 0, 0, stack_ALIGN_CENTRE, SS_G_VALUE)

static const stack_item_t orbing_strip[SS__LIMIT] =
{
  [SS_ROOT]     = { .kind = stack_KIND_VBOX, .parent = -1,
                    .gap = wuss_STD_GAP, .pad = wuss_STD_INSETS },
  [SS_BACKDROP] = SS_FRAME(SS_ROOT),
  [SS_SPHERE]   = SS_FRAME(SS_ROOT),
  [SS_LIGHT]    = SS_FRAME(SS_ROOT),
  SS_ROW_ITEMS(ORBING_ROW_AMBIENT,   SS_SPHERE),
  SS_ROW_ITEMS(ORBING_ROW_GLOW,      SS_SPHERE),
  SS_ROW_ITEMS(ORBING_ROW_BUMP,      SS_SPHERE),
  SS_ROW_ITEMS(ORBING_ROW_SCALE,     SS_SPHERE),
  SS_ROW_ITEMS(ORBING_ROW_SIZE,      SS_LIGHT),
  SS_ROW_ITEMS(ORBING_ROW_SHARPNESS, SS_LIGHT),
  SS_ROW_ITEMS(ORBING_ROW_INTENSITY, SS_LIGHT),
  [SS_ON_LINE]   = STACK_HBOX(SS_LIGHT, 0, wuss_STD_GAP, stack_ALIGN_FILL),
  [SS_ON_LABEL]  = STACK_LEAF_GROUP(SS_ON_LINE, 0, 0, stack_ALIGN_CENTRE, SS_G_LABEL),
  [SS_ON]        = STACK_LEAF(SS_ON_LINE, wuss_STD_GLYPH_SIZE, 0, stack_ALIGN_FILL),
  [SS_ON_SPACER] = STACK_SPACER(SS_ON_LINE, 1),
  [SS_COLOUR + ORBING_COLOUR_SPHERE]     = SS_LINE(SS_SPHERE),
  [SS_COLOUR + ORBING_COLOUR_BACKGROUND] = SS_LINE(SS_BACKDROP),
  [SS_COLOUR + ORBING_COLOUR_LIGHT]      = SS_LINE(SS_LIGHT)
};

/* Copies orbing_strip into items, sizing the heights and frame pads from the
 * desktop font and giving each label and value its natural width; the size
 * groups widen the rest to match. */
static void orbing_strip_items(const wuss_t *wuss, stack_item_t *items)
{
  inset_t frame_pad;
  int     label_h;
  int     slider_h;
  int     which;
  int     item;
  int     row;

  memcpy(items, orbing_strip, sizeof(orbing_strip));

  frame_pad = wuss_std_frame_insets(wuss);
  label_h   = wuss_std_height(wuss, wuss_STD_LABEL);
  slider_h  = wuss_std_height(wuss, wuss_STD_SLIDER);

  items[SS_BACKDROP].pad = frame_pad;
  items[SS_SPHERE].pad   = frame_pad;
  items[SS_LIGHT].pad    = frame_pad;

  for (which = 0; which < ORBING_NCOLOURS; which++)
    items[SS_COLOUR + which].axis_size =
      wuss_std_height(wuss, wuss_STD_SECONDARY_BUTTON);

  for (row = 0; row < ORBING_NROWS; row++)
  {
    item = SS_ROW + 4 * row;

    items[item].axis_size      = slider_h;
    items[item + 1].cross_size = label_h;
    items[item + 2].cross_size = slider_h;
    items[item + 3].cross_size = label_h;

    items[item + 1].axis_size = task_text_width(wuss, orbing_rows[row].label);

    items[item + 3].axis_size =
      wuss_slider_row_value_width(wuss, orbing_rows[row].fmt, 0,
                                  orbing_rows[row].max);
  }

  items[SS_ON_LINE].axis_size   = MAX(wuss_std_height(wuss, wuss_STD_FIELD),
                                      wuss_STD_GLYPH_SIZE);
  items[SS_ON_LABEL].cross_size = label_h;
  items[SS_ON_LABEL].axis_size  = task_text_width(wuss, "On");
}

/* lay the strip out for the current desktop font: at least ORBING_STRIP
 * wide, and wider if the font needs it */
static result_t orbing_strip_solve(const wuss_t *wuss,
                                   size2d_t     *size,
                                   box_t         boxes[SS__LIMIT])
{
  result_t     rc;
  stack_item_t items[SS__LIMIT];
  box_t        root;

  orbing_strip_items(wuss, items);

  rc = stack_smallest(items, NELEMS(items), size);
  if (rc != result_OK)
    return rc;

  size->w = MAX(size->w, ORBING_STRIP);

  root = (box_t) BOX_POS_SIZE(0, 0, size->w, size->h);
  return stack_solve(items, NELEMS(items), &root, boxes);
}

/* where colour set which goes: its field ends where the sliders end, its
 * button sits in the value column */
static box_t orbing_colour_line(const wuss_t *wuss,
                                const box_t   boxes[SS__LIMIT],
                                int           which)
{
  box_t line;

  line     = boxes[SS_COLOUR + which];
  line.x1  = boxes[SS_ROW + 2].x1 + wuss_STD_GAP;
  line.x1 += wuss_colourset_button_width(wuss, line.y1 - line.y0);

  return line;
}

/* per-redraw constants, worked out once rather than per pixel */
typedef struct orbing_frame
{
  double r;             /* sphere's radius, pixels */
  double inv_r;
  double inner2;        /* square of the radius the disc wholly covers */
  double outer2;        /* square of the radius the disc stops touching */
  double sphere[3];     /* surface colour, 0..1 */
  double background[3]; /* 0..1 */
  int    nlights;       /* only the lights that are on */
  double l[ORBING_NLIGHTS][3]; /* light direction */
  double h[ORBING_NLIGHTS][3]; /* Blinn half-vector, |L + V| */
  double c[ORBING_NLIGHTS][3]; /* colour * intensity, 0..2 */
  double d[ORBING_NLIGHTS][3]; /* c * surface colour */
  double spec_min[ORBING_NLIGHTS];   /* N.H where the highlight starts */
  double spec_scale[ORBING_NLIGHTS]; /* from N.H past there to table steps */
  float  spec[ORBING_NLIGHTS][ORBING_SPEC_STEPS + 1]; /* highlight, 0..1 */
  double ambient;
  double glow;
  double bump;   /* multiplies slopes; 0 for a smooth sphere */
  double texels; /* per unit of the projected texture plane */
  const float (*slopes)[2]; /* only set when bump is non-zero */
}
orbing_frame_t;

/* ----------------------------------------------------------------------- */

static void orbing_rgb(colour_t c, double scale, double out[3])
{
  unsigned int r, g, b;

  colour_get_rgb(&c, &r, &g, &b);
  out[0] = r / 255.0 * scale;
  out[1] = g / 255.0 * scale;
  out[2] = b / 255.0 * scale;
}

/* alpha and rgb, 0..1, as a bgra8888 pixel: 0xAARRGGBB, straight alpha */
static unsigned int orbing_pack(double a, const double rgb[3])
{
  return ((unsigned int) (a      * 255.0 + 0.5) << 24) |
         ((unsigned int) (rgb[0] * 255.0 + 0.5) << 16) |
         ((unsigned int) (rgb[1] * 255.0 + 0.5) << 8)  |
         ((unsigned int) (rgb[2] * 255.0 + 0.5));
}

static void orbing_set_light(orbing_light_t *light,
                             int             on,
                             double          x,
                             double          y,
                             double          z,
                             colour_t        colour,
                             int             intensity)
{
  double len;

  len = sqrt(x * x + y * y + z * z);

  light->on        = on;
  light->x         = x / len;
  light->y         = y / len;
  light->z         = z / len;
  light->colour    = colour;
  light->intensity = intensity;
}

/* Presets: the sphere, background and every light. The first is the
 * defaults that Reset restores; the rest are sorted by name. Directions
 * need not be unit length. */
static const struct
{
  const char  *name;
  unsigned int sphere, background; /* 0xRRGGBB */
  int          ambient, glow;
  int          texture, bump, scale;
  struct
  {
    int          on;
    double       x, y, z;
    unsigned int colour; /* 0xRRGGBB */
    int          intensity, size, sharpness;
  }
  lights[ORBING_NLIGHTS];
}
orbing_presets[ORBING_NPRESETS] =
{
  { "Default", 0x808080, 0x000000, 10, 15, ORBING_TEXTURE_NONE, 50, 50,
    { { 1, -0.5,  0.6,  0.6,  0xFFFFFF, 100, 40, 30 },
      { 1,  0.7, -0.6, -0.3,  0x4060FF,  60, 40, 30 },
      { 0,  0.6,  0.6,  0.5,  0xFF8040, 100, 40, 30 },
      { 0, -0.6, -0.6,  0.5,  0x40FF80, 100, 40, 30 } } },
  { "Chrome",  0x303438, 0x202830,  5, 60, ORBING_TEXTURE_NONE, 50, 50,
    { { 1, -0.4,  0.5,  0.8,  0xFFFFFF, 160, 15, 90 },
      { 1,  0.6, -0.7,  0.4,  0xC0D0FF,  80, 25, 80 },
      { 0,  0.6,  0.6,  0.5,  0xFF8040, 100, 40, 30 },
      { 0, -0.6, -0.6,  0.5,  0x40FF80, 100, 40, 30 } } },
  { "Eclipse", 0x181818, 0x000000,  0, 100, ORBING_TEXTURE_NONE, 50, 50,
    { { 1,  0.0,  0.3, -0.95, 0xFFE0A0, 200,  0,  0 },
      { 0,  0.7, -0.6, -0.3,  0x4060FF,  60, 40, 30 },
      { 0,  0.6,  0.6,  0.5,  0xFF8040, 100, 40, 30 },
      { 0, -0.6, -0.6,  0.5,  0x40FF80, 100, 40, 30 } } },
  { "Golf ball", 0xE0E0D8, 0x206028, 15, 10, ORBING_TEXTURE_DIMPLED, 50, 45,
    { { 1, -0.5,  0.6,  0.6,  0xFFFFFF,  80, 25, 10 },
      { 0,  0.7, -0.6, -0.3,  0x4060FF,  60, 40, 30 },
      { 0,  0.6,  0.6,  0.5,  0xFF8040, 100, 40, 30 },
      { 0, -0.6, -0.6,  0.5,  0x40FF80, 100, 40, 30 } } },
  { "Pearl",   0xE8E0F0, 0x404050, 30, 40, ORBING_TEXTURE_NONE, 50, 50,
    { { 1, -0.5,  0.6,  0.6,  0xFFE0F0,  80, 80,  0 },
      { 1,  0.7, -0.5,  0.3,  0xA0C0FF,  60, 70,  0 },
      { 0,  0.6,  0.6,  0.5,  0xFF8040, 100, 40, 30 },
      { 0, -0.6, -0.6,  0.5,  0x40FF80, 100, 40, 30 } } },
  { "Planet",  0x3060A0, 0x000000,  0, 50, ORBING_TEXTURE_NONE, 50, 50,
    { { 1,  1.0,  0.2,  0.2,  0xFFF8E0, 130, 10,  0 },
      { 0, -0.7, -0.6, -0.3,  0x4060FF,  60, 40, 30 },
      { 0,  0.6,  0.6,  0.5,  0xFF8040, 100, 40, 30 },
      { 0, -0.6, -0.6,  0.5,  0x40FF80, 100, 40, 30 } } },
  { "Plastic", 0xC02020, 0x303030, 15, 10, ORBING_TEXTURE_NONE, 50, 50,
    { { 1, -0.5,  0.6,  0.6,  0xFFFFFF, 100, 50, 70 },
      { 1,  0.6, -0.4,  0.7,  0xFFE0C0,  40, 30, 60 },
      { 0,  0.6,  0.6,  0.5,  0xFF8040, 100, 40, 30 },
      { 0, -0.6, -0.6,  0.5,  0x40FF80, 100, 40, 30 } } }
};

/* take on every setting of the given preset */
static void orbing_preset(orbing_task_t *task, int preset)
{
  int i;

  for (i = 0; i < ORBING_NLIGHTS; i++)
  {
    orbing_set_light(&task->lights[i],
                     orbing_presets[preset].lights[i].on,
                     orbing_presets[preset].lights[i].x,
                     orbing_presets[preset].lights[i].y,
                     orbing_presets[preset].lights[i].z,
                     colour_hex(orbing_presets[preset].lights[i].colour),
                     orbing_presets[preset].lights[i].intensity);
    task->lights[i].size      = orbing_presets[preset].lights[i].size;
    task->lights[i].sharpness = orbing_presets[preset].lights[i].sharpness;
  }

  task->sphere     = colour_hex(orbing_presets[preset].sphere);
  task->background = colour_hex(orbing_presets[preset].background);
  task->ambient    = orbing_presets[preset].ambient;
  task->glow       = orbing_presets[preset].glow;
  task->texture    = orbing_presets[preset].texture;
  task->bump       = orbing_presets[preset].bump;
  task->scale      = orbing_presets[preset].scale;
  task->seed       = 0;
}

/* box blur each row of a texture-sized tile, wrapping, into a column of out:
 * a second call blurs the other way and turns the tile back upright */
static void orbing_blur(const float *in, float *out, int radius)
{
  int   x, y, i;
  float sum;

  for (y = 0; y < TEXTURING_SIZE; y++)
    for (x = 0; x < TEXTURING_SIZE; x++)
    {
      sum = 0.0f;
      for (i = -radius; i <= radius; i++)
        sum += in[y * TEXTURING_SIZE + ((x + i) & (TEXTURING_SIZE - 1))];
      out[x * TEXTURING_SIZE + y] = sum / (2 * radius + 1);
    }
}

/* make the task's slopes for its texture, unless it already has them. The
 * heights are blurred twice by a box of the given radius first: that smooths
 * out their 8-bit steps and keeps detail finer than a pixel from aliasing.
 * The slopes are scaled to an RMS of 1, so each texture is as deep as the
 * next */
static result_t orbing_make_slopes(orbing_task_t *task, int blur)
{
  static const texturing_tone_t tone = { 0, 0 };

  result_t       rc;
  unsigned char *pixels;
  float         *heights, *spare;
  int            i, x, y, m;
  double         gx, gy, sum, scale;

  if (task->slopes != NULL &&
      task->slopes_texture == task->texture &&
      task->slopes_blur == blur &&
      task->slopes_seed == task->seed)
    return result_OK;

  if (task->slopes == NULL)
  {
    task->slopes = malloc(TEXTURING_NPIXELS * sizeof(*task->slopes));
    if (task->slopes == NULL)
      return result_OOM;
  }
  task->slopes_texture = ORBING_TEXTURE_NONE; /* until they are made */

  pixels  = malloc(TEXTURING_NPIXELS);
  heights = malloc(TEXTURING_NPIXELS * sizeof(*heights));
  spare   = malloc(TEXTURING_NPIXELS * sizeof(*spare));
  if (pixels == NULL || heights == NULL || spare == NULL)
  {
    rc = result_OOM;
    goto cleanup;
  }

  rc = texturing_reference(task->seed, orbing_textures[task->texture].kind,
                           orbing_textures[task->texture].params, &tone,
                           pixels);
  if (rc != result_OK)
    goto cleanup;

  for (i = 0; i < TEXTURING_NPIXELS; i++)
    heights[i] = pixels[i];
  for (i = 0; i < 2; i++)
  {
    orbing_blur(heights, spare, blur);
    orbing_blur(spare, heights, blur);
  }

  m   = TEXTURING_SIZE - 1;
  sum = 0.0;
  for (y = 0; y < TEXTURING_SIZE; y++)
    for (x = 0; x < TEXTURING_SIZE; x++)
    {
      i  = y * TEXTURING_SIZE;
      gx = heights[i + ((x + 1) & m)] - heights[i + ((x - 1) & m)];
      gy = heights[((y + 1) & m) * TEXTURING_SIZE + x] -
           heights[((y - 1) & m) * TEXTURING_SIZE + x];

      task->slopes[i + x][0] = (float) gx;
      task->slopes[i + x][1] = (float) gy;
      sum += gx * gx + gy * gy;
    }

  scale = 1.0 / sqrt(MAX(sum / TEXTURING_NPIXELS, 1e-6));
  if (orbing_textures[task->texture].sunken)
    scale = -scale;
  for (i = 0; i < TEXTURING_NPIXELS; i++)
  {
    task->slopes[i][0] *= (float) scale;
    task->slopes[i][1] *= (float) scale;
  }

  task->slopes_texture = task->texture;
  task->slopes_blur    = blur;
  task->slopes_seed    = task->seed;

cleanup:
  free(spare);
  free(heights);
  free(pixels);

  return rc;
}

/* tabulate light n's highlight, smoothstep(N.H ^ e), over the span of N.H in
 * which it rises from (invisibly near) 0 to 1, so that no pixel needs a pow */
static void orbing_make_spec(orbing_frame_t *f,
                             int             n,
                             int             size,
                             int             sharpness)
{
  double e, w, lo, start, end, t;
  int    i;

  e  = 2.0 * pow(100.0, (100 - size) / 100.0); /* 200..2 */
  w  = 1.0 - sharpness * 0.0098;               /* 1..0.02 */
  lo = 0.5 - w / 2.0;

  start = pow(lo + 0.01 * w, 1.0 / e);
  end   = pow(lo + w, 1.0 / e);

  f->spec_min[n]   = start;
  f->spec_scale[n] = ORBING_SPEC_STEPS / (end - start);

  for (i = 0; i <= ORBING_SPEC_STEPS; i++)
  {
    t = pow(start + (end - start) * i / ORBING_SPEC_STEPS, e);
    t = CLAMP((t - lo) / w, 0.0, 1.0);
    f->spec[n][i] = (float) (t * t * (3.0 - 2.0 * t));
  }
}

/* work out the constants for a sphere of radius r pixels */
static result_t orbing_prepare(orbing_task_t  *task,
                               double          r,
                               orbing_frame_t *f)
{
  result_t              rc;
  int                   blur;
  const orbing_light_t *light;
  double                len;
  int                   i, k, n;

  /* a window too small for a sphere can make r zero or less */
  f->r      = r;
  f->inv_r  = r > 0.0 ? 1.0 / r : 0.0;
  f->inner2 = r > 0.5 ? (r - 0.5) * (r - 0.5) : -1.0;
  f->outer2 = r > -0.5 ? (r + 0.5) * (r + 0.5) : 0.0;

  orbing_rgb(task->sphere, 1.0, f->sphere);
  orbing_rgb(task->background, 1.0, f->background);

  n = 0;
  for (i = 0; i < ORBING_NLIGHTS; i++)
  {
    light = &task->lights[i];
    if (!light->on)
      continue;

    f->l[n][0] = light->x;
    f->l[n][1] = light->y;
    f->l[n][2] = light->z;

    /* L + V with V = (0,0,1); only degenerate for a light dead behind */
    len = sqrt(light->x * light->x + light->y * light->y +
               (light->z + 1.0) * (light->z + 1.0));
    len = MAX(len, 1e-6);
    f->h[n][0] = light->x / len;
    f->h[n][1] = light->y / len;
    f->h[n][2] = (light->z + 1.0) / len;

    orbing_rgb(light->colour, light->intensity / 100.0, f->c[n]);
    for (k = 0; k < 3; k++)
      f->d[n][k] = f->c[n][k] * f->sphere[k];

    orbing_make_spec(f, n, light->size, light->sharpness);
    n++;
  }
  f->nlights = n;

  f->ambient = task->ambient / 100.0;
  f->glow    = task->glow / 50.0;

  f->bump = 0.0;
  if (task->texture == ORBING_TEXTURE_NONE || task->bump == 0 || r < 1.0)
    return result_OK;

  /* 512..64: the tile repeats every half to every four radii */
  f->texels = 512.0 * pow(2.0, task->scale * -3.0 / 100.0);

  blur = (int) ceil(f->texels / r / 2.0);
  rc   = orbing_make_slopes(task, CLAMP(blur, 1, ORBING_MAX_BLUR));
  if (rc != result_OK)
    return rc;

  f->bump   = task->bump / 100.0;
  f->slopes = (const float (*)[2]) task->slopes;

  return result_OK;
}

/* the sphere's centre and radius for a content area of the given size, in
 * content-local coordinates: centred */
static void orbing_layout(size2d_t size, double *cx, double *cy, double *r)
{
  *cx = size.w / 2.0;
  *cy = size.h / 2.0;
  *r  = (MIN(size.w, size.h) / 2.0 - ORBING_MARGIN) / (1.0 + ORBING_WRAP);
}

/* the task field a strip row edits, taking a per-light row's from the given
 * light */
static int *orbing_field(orbing_task_t *task, int row, int light)
{
  switch (row)
  {
  case ORBING_ROW_AMBIENT:   return &task->ambient;
  case ORBING_ROW_GLOW:      return &task->glow;
  case ORBING_ROW_BUMP:      return &task->bump;
  case ORBING_ROW_SCALE:     return &task->scale;
  case ORBING_ROW_SIZE:      return &task->lights[light].size;
  case ORBING_ROW_SHARPNESS: return &task->lights[light].sharpness;
  default:                     return &task->lights[light].intensity;
  }
}

/* the task field a strip row edits now */
static int *orbing_row_field(orbing_task_t *task, int row)
{
  return orbing_field(task, row, task->current);
}

/* repaint the preview; the strip's icons are in the pane, so stay alone */
static void orbing_invalidate_preview(orbing_task_t *task)
{
  if (task->base.window == NULL)
    return;

  wuss_window_invalidate_visible(task->base.window);
}

/* point the light at content-local (px, py) */
static void orbing_aim(orbing_light_t *light,
                       double          cx,
                       double          cy,
                       double          r,
                       double          px,
                       double          py)
{
  double dx, dy, d, z, s;

  dx = (px - cx) / r;
  dy = (cy - py) / r;
  d  = sqrt(dx * dx + dy * dy);

  if (d <= 1.0)
  {
    light->x = dx;
    light->y = dy;
    light->z = sqrt(1.0 - d * d);
    return;
  }

  z = -MIN((d - 1.0) / ORBING_WRAP, 1.0);
  s = sqrt(1.0 - z * z);
  light->x = dx / d * s;
  light->y = dy / d * s;
  light->z = z;
}

/* the inverse of orbing_aim: where the light's marker sits */
static void orbing_marker_pos(const orbing_light_t *light,
                              double                cx,
                              double                cy,
                              double                r,
                              double               *mx,
                              double               *my)
{
  double s, d;

  if (light->z >= 0.0)
  {
    *mx = cx + light->x * r;
    *my = cy - light->y * r;
    return;
  }

  s = sqrt(light->x * light->x + light->y * light->y);
  d = (1.0 - light->z * ORBING_WRAP) * r;
  if (s < 1e-6)
  {
    /* dead behind: every direction round the band is equally right */
    *mx = cx;
    *my = cy - d;
    return;
  }

  *mx = cx + light->x / s * d;
  *my = cy - light->y / s * d;
}

/* a lit light's marker: a ring in its colour with a black outline for
 * contrast, dotted when behind the sphere, centre filled when current */
static void orbing_draw_marker(screen_t             *scr,
                               const orbing_light_t *light,
                               int                   x,
                               int                   y,
                               int                   current)
{
  colour_t black;
  int      i;

  black = colour_rgb(0x00, 0x00, 0x00);

  if (light->z >= 0.0)
  {
    screen_draw_circle(scr, x, y, ORBING_MARKER + 1, black);
    screen_draw_circle(scr, x, y, ORBING_MARKER, light->colour);
  }
  else
  {
    for (i = 0; i < 12; i++)
      screen_set_pixel(scr,
                       x + (int) floor(ORBING_MARKER * cos(i * M_PI / 6.0) + 0.5),
                       y + (int) floor(ORBING_MARKER * sin(i * M_PI / 6.0) + 0.5),
                       light->colour);
  }

  if (current)
    screen_fill_circle(scr, x, y, ORBING_MARKER - 2, light->colour);
}

/* bend the sphere's normal n (n[2] >= 0) by the texture's slope there */
static void orbing_bend(const orbing_frame_t *f, double n[3])
{
  double       k2, k, u, v, c, dot, len;
  int          x, y, m, i;
  const float *a, *b, *p, *q;
  double       s[2], g[3];

  /* the texture plane point (u, v) = k * (n[0], n[1]) */
  k2 = 2.0 / (1.0 + n[2]);
  k  = sqrt(k2);
  u = k * n[0] * f->texels;
  v = k * n[1] * f->texels;

  /* the slope there, bilinearly */
  x  = (int) floor(u);
  y  = (int) floor(v);
  u -= x;
  v -= y;
  m  = TEXTURING_SIZE - 1;
  a  = f->slopes[(y & m)       * TEXTURING_SIZE + (x & m)];
  b  = f->slopes[(y & m)       * TEXTURING_SIZE + ((x + 1) & m)];
  p  = f->slopes[((y + 1) & m) * TEXTURING_SIZE + (x & m)];
  q  = f->slopes[((y + 1) & m) * TEXTURING_SIZE + ((x + 1) & m)];
  for (i = 0; i < 2; i++)
    s[i] = (a[i] * (1.0 - u) + b[i] * u) * (1.0 - v) +
           (p[i] * (1.0 - u) + q[i] * u) * v;

  /* the height's gradient in space, by the chain rule through u and v, less
   * its part along n: the gradient on the surface */
  c    = k * k2 * -0.25; /* dk/dn[2] */
  g[0] = k * s[0];
  g[1] = k * s[1];
  g[2] = c * (n[0] * s[0] + n[1] * s[1]);
  dot  = g[0] * n[0] + g[1] * n[1] + g[2] * n[2];

  for (i = 0; i < 3; i++)
    n[i] -= f->bump * (g[i] - dot * n[i]);

  /* n has only gained a part at right angles to it, so is no shorter than 1 */
  len = 1.0 / sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
  for (i = 0; i < 3; i++)
    n[i] *= len;
}

/* shade the surface point with normal n into rgb (0..1, clamped). A texture
 * bends n first */
static void orbing_shade(const orbing_frame_t *f, double n[3], double rgb[3])
{
  double       rim, ndl, t, spec;
  int          i, k, step;
  const float *table;

  if (f->bump > 0.0)
    orbing_bend(f, n);

  /* a bent normal can face away from the viewer */
  rim = 1.0 - MAX(n[2], 0.0);
  rim = rim * rim * rim * f->glow;
  for (k = 0; k < 3; k++)
    rgb[k] = f->sphere[k] * (f->ambient + rim);

  for (i = 0; i < f->nlights; i++)
  {
    ndl = n[0] * f->l[i][0] + n[1] * f->l[i][1] + n[2] * f->l[i][2];
    if (ndl <= 0.0)
      continue;

    for (k = 0; k < 3; k++)
      rgb[k] += f->d[i][k] * ndl;

    t = n[0] * f->h[i][0] + n[1] * f->h[i][1] + n[2] * f->h[i][2];
    t = (t - f->spec_min[i]) * f->spec_scale[i];
    if (t <= 0.0)
      continue; /* outside the highlight */

    spec = 1.0;
    if (t < ORBING_SPEC_STEPS)
    {
      step  = (int) t;
      table = &f->spec[i][step];
      spec  = table[0] + (table[1] - table[0]) * (t - step);
    }

    for (k = 0; k < 3; k++)
      rgb[k] += f->c[i][k] * spec;
  }

  for (k = 0; k < 3; k++)
    rgb[k] = CLAMP(rgb[k], 0.0, 1.0);
}

/* the disc coverage and surface normal of the pixel whose centre is (dx, dy)
 * from the sphere's centre; the normal is only set when the coverage is
 * non-zero */
static double orbing_normal(const orbing_frame_t *f,
                            double                dx,
                            double                dy,
                            double                n[3])
{
  double d2, cov, n2, len;

  d2 = dx * dx + dy * dy;
  if (d2 >= f->outer2)
    return 0.0;

  /* only an edge pixel needs its distance */
  cov = 1.0;
  if (d2 > f->inner2)
    cov = CLAMP(f->r - sqrt(d2) + 0.5, 0.0, 1.0);

  /* screen y runs down, the model's runs up; an edge pixel whose centre lies
   * just outside the disc is pulled back onto the rim */
  n[0] =  dx * f->inv_r;
  n[1] = -dy * f->inv_r;
  n2   = n[0] * n[0] + n[1] * n[1];
  if (n2 > 1.0)
  {
    len   = sqrt(n2);
    n[0] /= len;
    n[1] /= len;
    n2    = 1.0;
  }
  n[2] = sqrt(1.0 - n2);

  return cov;
}

/* ----------------------------------------------------------------------- */

/* the field colour set "which" shows and sets */
static colour_t *orbing_colour_field(orbing_task_t *task, int which)
{
  switch (which)
  {
  case ORBING_COLOUR_SPHERE:     return &task->sphere;
  case ORBING_COLOUR_BACKGROUND: return &task->background;
  default:                         return &task->lights[task->current].colour;
  }
}

/* show each colour set's field as its exact colour */
static void orbing_sync_colours(orbing_task_t *task)
{
  int which;

  for (which = 0; which < ORBING_NCOLOURS; which++)
    wuss_colourset_set_rgb(task->colour_sets[which],
                           *orbing_colour_field(task, which));
}

/* open the picker on colour set "which"'s field. A light's stays on that
 * light even if another is made current meanwhile */
static result_t orbing_pick(orbing_task_t *task, int which)
{
  task->picker_which = which;
  task->picker_light = task->current;
  return wuss_colourpicker_open(task->picker,
                                *orbing_colour_field(task, which));
}

/* wuss_colourpicker_changed_fn_t: the picked field takes any 24-bit colour,
 * its colour set showing it exactly */
static result_t orbing_picker_changed(colour_t colour, void *opaque)
{
  orbing_task_t *task;

  task = opaque;

  if (task->base.window == NULL)
    return result_OK; /* closing: the QUIT that frees the picker is on its
                       * way */

  if (task->picker_which == ORBING_COLOUR_LIGHT)
    task->lights[task->picker_light].colour = colour;
  else
    *orbing_colour_field(task, task->picker_which) = colour;
  orbing_sync_colours(task);
  orbing_invalidate_preview(task);

  return result_OK;
}

/* the stack item laying out each strip icon */
static int orbing_strip_item(int icon)
{
  if (icon >= SI_ROW && icon < SI_ON_LABEL)
    return SS_ROW + 4 * ((icon - SI_ROW) / 3) + 1 + (icon - SI_ROW) % 3;

  switch (icon)
  {
  case SI_BACKDROP: return SS_BACKDROP;
  case SI_SPHERE:   return SS_SPHERE;
  case SI_LIGHT:    return SS_LIGHT;
  case SI_ON_LABEL: return SS_ON_LABEL;
  default:          return SS_ON;
  }
}

/* wuss_EVENT_RELAYOUT: lay the strip out again for the new font, widening
 * the pane and raising the window's minimum height to suit */
static result_t orbing_strip_relayout(orbing_task_t *task)
{
  result_t rc;
  size2d_t strip_sz;
  box_t    boxes[SS__LIMIT];
  int      icon;
  int      which;
  box_t    line;

  rc = orbing_strip_solve(task->base.wuss, &strip_sz, boxes);
  if (rc != result_OK)
    return rc;

  rc = wuss_window_set_doc(task->pane, SIZE2D(strip_sz.w, 1024));
  if (rc != result_OK)
    return rc;

  rc = wuss_window_resize(task->pane, strip_sz);
  if (rc != result_OK)
    return rc;

  rc = wuss_window_set_min_size(task->base.window,
                                SIZE2D(wuss_KEEP, strip_sz.h));
  if (rc != result_OK)
    return rc;

  for (icon = 0; icon < SI__LIMIT; icon++)
    wuss_icon_set_bbox(task->pane, task->strip_icons[icon],
                       &boxes[orbing_strip_item(icon)]);

  for (which = 0; which < ORBING_NCOLOURS; which++)
  {
    line = orbing_colour_line(task->base.wuss, boxes, which);
    rc   = wuss_colourset_set_bbox(task->colour_sets[which], &line);
    if (rc != result_OK)
      return rc;
  }

  return result_OK;
}

/* build the control strip's icons in the pane, as laid out by
 * orbing_strip_solve */
static result_t orbing_strip_create(orbing_task_t *task,
                                    const box_t    boxes[SS__LIMIT])
{
  result_t         rc;
  wuss_icon_spec_t specs[SI__LIMIT];
  char             bufs[ORBING_NROWS][WUSS_SLIDER_ROW_BUF];
  wuss_icon_t    **made;
  int              row, item, icon, which;

  wuss_icon_spec_frame(&specs[SI_BACKDROP], boxes[SS_BACKDROP], "Background");
  wuss_icon_spec_frame(&specs[SI_SPHERE], boxes[SS_SPHERE], "Sphere");
  wuss_icon_spec_frame(&specs[SI_LIGHT], boxes[SS_LIGHT],
                       orbing_light_names[task->current]);

  for (row = 0; row < ORBING_NROWS; row++)
  {
    item = SS_ROW + 4 * row;
    icon = SI_ROW + 3 * row;
    wuss_icon_spec_label(&specs[icon], boxes[item + 1],
                         orbing_rows[row].label,
                         wuss_ICON_FLAGS_JUSTIFY_RIGHT);
    wuss_icon_spec_slider_row(&specs[icon + 1], &specs[icon + 2],
                              boxes[item + 2], boxes[item + 3],
                              wuss_SLIDER_HORIZONTAL,
                              0, orbing_rows[row].max,
                              *orbing_row_field(task, row),
                              orbing_rows[row].fmt, 0,
                              bufs[row], sizeof(bufs[row]));
  }

  /* On is a label and a bare glyph so each sits in its column */
  wuss_icon_spec_label(&specs[SI_ON_LABEL], boxes[SS_ON_LABEL], "On",
                       wuss_ICON_FLAGS_JUSTIFY_RIGHT);
  wuss_icon_spec_option(&specs[SI_ON], boxes[SS_ON], "");

  made = task->strip_icons;
  rc   = wuss_icon_create_array(task->pane, specs, NELEMS(specs), made);
  if (rc != result_OK)
    return rc;

  task->light_frame = made[SI_LIGHT];
  task->on_icon     = made[SI_ON];
  wuss_icon_set_selected(task->pane, task->on_icon,
                         task->lights[task->current].on);

  for (which = 0; which < ORBING_NCOLOURS; which++)
  {
    rc = wuss_colourset_create(task->pane,
                               orbing_colour_line(task->base.wuss, boxes,
                                                  which),
                               "Colour",
                               boxes[SS_ROW + 1].x1 - boxes[SS_ROW + 1].x0,
                               /* line up with the sliders */
                               0, NULL, NULL, /* its button opens the
                                               * picker instead */
                               &task->colour_sets[which]);
    if (rc != result_OK)
      return rc;
  }
  orbing_sync_colours(task);

  for (row = 0; row < ORBING_NROWS; row++)
  {
    icon = SI_ROW + 3 * row;
    wuss_slider_row_bind(&task->rows[row], made[icon + 1], made[icon + 2],
                         orbing_rows[row].fmt,
                         0, orbing_rows[row].max, 0);
  }

  return result_OK;
}

static result_t orbing_init(orbing_task_t *task)
{
  result_t rc;
  wuss_t  *wuss;
  size2d_t strip_sz;
  box_t    boxes[SS__LIMIT];
  int      i;

  wuss = task->base.wuss;

  /* the strip sets the pane's width and the window's minimum height */
  rc = orbing_strip_solve(wuss, &strip_sz, boxes);
  if (rc != result_OK)
    return rc;

  task->dithering = screen_DITHER_BLUE_NOISE;
  orbing_preset(task, 0);
  rng_seed(&task->rng, (uint32_t) rand());

  /* no scrollbars: the sphere is laid out across the visible content, so a
   * resize must redraw all of it and doc is only the growth ceiling. The
   * redraw paints every pixel, so wuss need fill no background under it. The
   * width includes the room the pane and its one pixel divider will take */
  rc = wuss_window_create_at(task->base.delegate,
                             &task_place,
                             SIZE2D(strip_sz.w + 1 + 240,
                                    MAX(240, strip_sz.h)),
                             "Orbing",
                             wuss_WINDOW_CLOSE | wuss_WINDOW_BACK |
                             wuss_WINDOW_TOGGLE_SIZE | wuss_WINDOW_RESIZE |
                             wuss_WINDOW_NO_RESIZE_BLIT |
                             wuss_WINDOW_FOCUSABLE,
                             wuss_NO_BACKDROP,
                             SIZE2D(1024, 1024),
                             SIZE2D(64, strip_sz.h),
                             &task->base.window);
  if (rc != result_OK)
    return rc;

  rc = wuss_window_create_at(task->base.delegate,
                             &task_place,
                             strip_sz,
                             NULL,
                             wuss_WINDOW_NO_TITLEBAR |
                             wuss_WINDOW_NO_OUTLINE  |
                             wuss_WINDOW_NO_REDRAW,
                             wuss_BACKDROP_COLOUR(wuss_COLOUR_WINDOW),
                             SIZE2D(strip_sz.w, 1024),
                             SIZE2D(0, 0),
                             &task->pane);
  if (rc != result_OK)
    return rc;

  rc = wuss_window_attach_pane(task->pane, task->base.window, wuss_EDGE_LEFT);
  if (rc != result_OK)
    return rc;

  rc = orbing_strip_create(task, boxes);
  if (rc != result_OK)
    return rc;

  rc = wuss_colourpicker_create(wuss, NULL, orbing_picker_changed, task,
                                &task->picker);
  if (rc != result_OK)
    return rc;

  displaymenu_init(&task->display, task->dithering);

  WUSS_MENU_ITEM_MENU(task->menu_items, ORBING_MENU_DISPLAY, "Display",
                      wuss_MENU_ITEM_NONE, &task->display.menu);

  taskapp_save_row(&task->base, task->menu_items, ORBING_MENU_SAVE,
                   wuss_MENU_ITEM_NONE);

  for (i = 0; i < ORBING_NLIGHTS; i++)
  {
    static const char *const keys[ORBING_NLIGHTS] =
    {
      "1", "2", "3", "4"
    };

    WUSS_MENU_ITEM_SHORTCUT(task->light_items, i, orbing_light_names[i],
                            wuss_MENU_ITEM_NONE, keys[i]);
  }

  WUSS_MENU_TITLE(task->light_menu, "Light", task->light_items,
                  NELEMS(task->light_items));

  WUSS_MENU_ITEM_MENU(task->menu_items, ORBING_MENU_LIGHT, "Light",
                      wuss_MENU_ITEM_NONE, &task->light_menu);

  for (i = 0; i < ORBING_NTEXTURES; i++)
    WUSS_MENU_ITEM(task->texture_items, i, orbing_textures[i].name,
                   wuss_MENU_ITEM_NONE);
  WUSS_MENU_TITLE(task->texture_menu, "Texture", task->texture_items,
                  ORBING_NTEXTURES);
  WUSS_MENU_ITEM_MENU(task->menu_items, ORBING_MENU_TEXTURE, "Texture",
                      wuss_MENU_ITEM_NONE, &task->texture_menu);

  for (i = 0; i < ORBING_NPRESETS; i++)
    WUSS_MENU_ITEM(task->preset_items, i, orbing_presets[i].name,
                   wuss_MENU_ITEM_NONE);
  WUSS_MENU_TITLE(task->preset_menu, "Presets", task->preset_items,
                  ORBING_NPRESETS);
  WUSS_MENU_ITEM_MENU(task->menu_items, ORBING_MENU_PRESETS, "Presets",
                      wuss_MENU_ITEM_NONE, &task->preset_menu);

  WUSS_MENU_ITEM_SHORTCUT(task->menu_items, ORBING_MENU_LIGHT_COLOUR,
                          "Light colour...", wuss_MENU_ITEM_DASHED, "C");

  WUSS_MENU_ITEM_SHORTCUT(task->menu_items, ORBING_MENU_MUTATE, "Mutate",
                          wuss_MENU_ITEM_NONE, "M");

  WUSS_MENU_ITEM_SHORTCUT(task->menu_items, ORBING_MENU_RANDOMISE,
                          "Randomise", wuss_MENU_ITEM_NONE, "^R");

  WUSS_MENU_ITEM_SHORTCUT(task->menu_items, ORBING_MENU_RESET, "Reset",
                          wuss_MENU_ITEM_NONE, "R");

  WUSS_MENU_TITLE(task->base.menu, "Orbing", task->menu_items,
                  NELEMS(task->menu_items));

  return result_OK;
}

static void orbing_quit(orbing_task_t *task)
{
  int which;

  for (which = 0; which < ORBING_NCOLOURS; which++)
    wuss_colourset_destroy(task->colour_sets[which]);
  wuss_colourpicker_destroy(task->picker);
  free(task->pixels);
  free(task->slopes);
}

/* shade the dirty part of the preview into the task's bgra8888 buffer and
 * blit it dithered. The bitmap's top-left is pulled back to a whole number of
 * dither tiles from the content's corner, so the dither stays locked to the
 * content across partial redraws; the clip is narrowed to the dirty box so the
 * unshaded margin that adds, which holds stale pixels, is never drawn */
static result_t orbing_paint(orbing_task_t        *task,
                             screen_t             *scr,
                             const box_t          *content,
                             const box_t          *bounds,
                             const orbing_frame_t *f,
                             double                cx,
                             double                cy)
{
  result_t      rc;
  int           ox, oy, w, h;
  unsigned int *pixels;
  unsigned int  background;
  int           y, x, k;
  unsigned int *row;
  double        cov;
  double        n[3], rgb[3];
  bitmap_t      bm;
  box_t         saved;

  if (content->x0 >= content->x1 || content->y0 >= content->y1)
    return result_OK;

  ox = content->x0 - (content->x0 - bounds->x0) % ORBING_DITHER_TILE;
  oy = content->y0 - (content->y0 - bounds->y0) % ORBING_DITHER_TILE;
  w  = content->x1 - ox;
  h  = content->y1 - oy;

  if (array_grow((void **) &task->pixels, sizeof(*task->pixels), 0,
                 &task->allocated, w * h, 1))
    return result_OOM;
  pixels = task->pixels;

  background = orbing_pack(1.0, f->background);

  for (y = content->y0; y < content->y1; y++)
  {
    row = pixels + (y - oy) * w;
    for (x = content->x0; x < content->x1; x++)
    {
      cov = orbing_normal(f, x + 0.5 - cx, y + 0.5 - cy, n);
      if (cov == 0.0)
      {
        row[x - ox] = background;
        continue;
      }

      orbing_shade(f, n, rgb);

      if (cov < 1.0)
        for (k = 0; k < 3; k++)
          rgb[k] = rgb[k] * cov + f->background[k] * (1.0 - cov);

      row[x - ox] = orbing_pack(1.0, rgb);
    }
  }

  rc = bitmap_init(NULL, &bm, SIZE2D(w, h), pixelfmt_bgra8888,
                   w * (int) sizeof(*pixels), NULL, pixels);
  if (rc == result_OK)
  {
    saved = scr->clip;
    if (box_intersection(&saved, content, &scr->clip))
      rc = result_OK; /* nothing visible to draw */
    else
      rc = screen_copy_bitmap_dithered(scr, ox, oy, &bm, task->dithering);
    scr->clip = saved;
  }

  return rc;
}

static result_t orbing_redraw(const wuss_event_t *event,
                                orbing_task_t    *task)
{
  result_t       rc;
  screen_t      *scr;
  const box_t   *content, *bounds;
  orbing_frame_t f;
  double         cx, cy, r;
  int            i;
  double         mx, my;

  scr     = event->data.redraw.scr;
  content = event->data.redraw.content;
  bounds  = event->data.redraw.bounds;

  orbing_layout(box_size(bounds), &cx, &cy, &r);
  cx += bounds->x0;
  cy += bounds->y0;

  rc = orbing_prepare(task, r, &f);
  if (rc != result_OK)
    return rc;

  rc = orbing_paint(task, scr, content, bounds, &f, cx, cy);
  if (rc != result_OK)
    return rc;

  for (i = 0; i < ORBING_NLIGHTS; i++)
  {
    if (!task->lights[i].on)
      continue;

    orbing_marker_pos(&task->lights[i], cx, cy, r, &mx, &my);
    orbing_draw_marker(scr, &task->lights[i],
                         (int) floor(mx), (int) floor(my),
                         i == task->current);
  }

  return result_OK;
}

/* tick the current choices, in the menu's data and in the menu if open */
static void orbing_menu_update(orbing_task_t *task)
{
  wuss_menu_tick_exclusive_live(task->base.menu_handle, &task->light_menu,
                                task->current);
  wuss_menu_tick_exclusive_live(task->base.menu_handle, &task->texture_menu,
                                task->texture);
  wuss_menu_tick_exclusive_live(task->base.menu_handle,
                                &task->display.dithering,
                                (int) task->dithering);
}

/* point the Light frame at the current light: its caption, its sliders, its
 * On option and its colour set (resyncing the other two with it) */
static void orbing_sync_light(orbing_task_t *task)
{
  int row;

  if (task->base.window == NULL)
    return;

  /* ponytail: an OOM here only leaves the caption or a value label stale */
  (void) wuss_icon_set_text(task->pane, task->light_frame,
                            orbing_light_names[task->current]);
  for (row = ORBING_ROW_SIZE; row < ORBING_NROWS; row++)
    (void) wuss_slider_row_set(task->pane, &task->rows[row],
                               *orbing_row_field(task, row));
  wuss_icon_set_selected(task->pane, task->on_icon,
                         task->lights[task->current].on);
  orbing_sync_colours(task);
  orbing_menu_update(task);
}

/* turn the current light on, as moving it does, ticking its On option */
static void orbing_light_on(orbing_task_t *task)
{
  task->lights[task->current].on = 1;
  wuss_icon_set_selected(task->pane, task->on_icon, 1);
}

/* put every strip control back in step with its field */
static void orbing_sync_rows(orbing_task_t *task)
{
  int row;

  if (task->base.window == NULL)
    return;

  /* ponytail: an OOM here only leaves a value label stale */
  for (row = 0; row < ORBING_ROW_SIZE; row++)
    (void) wuss_slider_row_set(task->pane, &task->rows[row],
                               *orbing_row_field(task, row));
  orbing_sync_light(task);
}

/* a random value in [-1, 1] */
static double orbing_jitter(rng_t *rng)
{
  return rng_range(rng, 2001) / 1000.0 - 1.0;
}

/* turn the colour's hue by up to ORBING_MUTATE_HUE radians: a rotation
 * about the grey axis, which keeps its lightness roughly as it was */
static void orbing_turn_hue(colour_t *c, rng_t *rng)
{
  double       a, cs, sn, k, rgb[3], out[3];
  unsigned int v[3];
  int          i;

  a  = orbing_jitter(rng) * ORBING_MUTATE_HUE;
  cs = cos(a);
  sn = sin(a);
  k  = (1.0 - cs) / 3.0;

  orbing_rgb(*c, 1.0, rgb);

  /* Rodrigues' rotation about (1,1,1)/sqrt(3), multiplied out */
  for (i = 0; i < 3; i++)
    out[i] = rgb[i] * (cs + k) +
             rgb[(i + 1) % 3] * (k - sn / sqrt(3.0)) +
             rgb[(i + 2) % 3] * (k + sn / sqrt(3.0));

  for (i = 0; i < 3; i++)
    v[i] = (unsigned int) (CLAMP(out[i], 0.0, 1.0) * 255.0 + 0.5);

  *c = colour_rgb(v[0], v[1], v[2]);
}

/* nudge a strip row's field by up to ORBING_MUTATE_SLIDER percent of its
 * range, taking a per-light row's from the given light */
static void orbing_nudge(orbing_task_t *task, int row, int light)
{
  int d, *field, nv;

  d      = orbing_rows[row].max * ORBING_MUTATE_SLIDER / 100;
  field  = orbing_field(task, row, light);
  /* draw once: CLAMP evaluates its first argument more than once */
  nv     = *field + rng_range(&task->rng, 2 * d + 1) - d;
  *field = CLAMP(nv, 0, orbing_rows[row].max);
}

/* nudge the global sliders, each lit light's sliders and direction, and the
 * colours' hues; which lights are on is left alone */
static void orbing_mutate(orbing_task_t *task)
{
  int             row, i;
  orbing_light_t *light;
  double          x, y, z;

  for (row = 0; row < ORBING_ROW_SIZE; row++)
    orbing_nudge(task, row, 0);

  for (i = 0; i < ORBING_NLIGHTS; i++)
  {
    light = &task->lights[i];
    if (!light->on)
      continue;

    for (row = ORBING_ROW_SIZE; row < ORBING_NROWS; row++)
      orbing_nudge(task, row, i);

    /* ponytail: an offset then renormalise, not a true bounded rotation;
     * turns are up to ~20 degrees, a little more along the diagonals */
    x = light->x + orbing_jitter(&task->rng) * ORBING_MUTATE_LIGHT;
    y = light->y + orbing_jitter(&task->rng) * ORBING_MUTATE_LIGHT;
    z = light->z + orbing_jitter(&task->rng) * ORBING_MUTATE_LIGHT;
    orbing_set_light(light, 1, x, y, z, light->colour, light->intensity);
    orbing_turn_hue(&light->colour, &task->rng);
  }

  orbing_turn_hue(&task->sphere, &task->rng);
}

/* pick every setting afresh: sliders across their full ranges, the texture,
 * which lights are on (at least one), their directions and every colour */
static void orbing_randomise(orbing_task_t *task)
{
  int             row, i, lit;
  orbing_light_t *light;
  double          x, y, z;

  for (row = 0; row < ORBING_ROW_SIZE; row++)
    *orbing_field(task, row, 0) = rng_range(&task->rng,
                                              orbing_rows[row].max + 1);

  task->texture = rng_range(&task->rng, ORBING_NTEXTURES);
  task->seed    = rng_xorshift32(&task->rng);

  lit = 0;
  for (i = 0; i < ORBING_NLIGHTS; i++)
  {
    light = &task->lights[i];

    for (row = ORBING_ROW_SIZE; row < ORBING_NROWS; row++)
      *orbing_field(task, row, i) = rng_range(&task->rng,
                                                orbing_rows[row].max + 1);

    /* a point in the unit ball, away from the centre, gives a direction
     * spread evenly over the sphere */
    do
    {
      x = orbing_jitter(&task->rng);
      y = orbing_jitter(&task->rng);
      z = orbing_jitter(&task->rng);
    }
    while (x * x + y * y + z * z > 1.0 || x * x + y * y + z * z < 0.01);

    orbing_set_light(light, rng_range(&task->rng, 2), x, y, z,
                       colour_random(&task->rng), light->intensity);
    lit |= light->on;
  }

  if (!lit)
    task->lights[rng_range(&task->rng, ORBING_NLIGHTS)].on = 1;

  task->background = colour_random(&task->rng);
  task->sphere     = colour_random_contrast(&task->rng, task->background);
}

/* draw the sphere alone, sized to its current diameter, into a fresh
 * bgra8888 bitmap: alpha is the disc coverage, so the edge stays
 * anti-aliased and everything outside it is transparent. bm->base is NULL
 * when there is no sphere to draw; the caller frees it */
static result_t orbing_render(orbing_task_t *task, bitmap_t *bm)
{
  result_t       rc;
  box_t          content;
  orbing_frame_t f;
  double         cx, cy, r;
  int            d;
  unsigned int  *pixels;
  int            x, y;
  double         cov;
  double         n[3], rgb[3];

  bm->base = NULL;
  if (task->base.window == NULL)
    return result_OK;

  wuss_window_get_content_bounds(task->base.window, &content);
  orbing_layout(box_size(&content), &cx, &cy, &r);
  if (r < 1.0)
    return result_OK; /* window too small to show a sphere */

  rc = orbing_prepare(task, r, &f);
  if (rc != result_OK)
    return rc;

  d  = (int) ceil(2.0 * r);
  rc = bitmap_create(NULL, bm, SIZE2D(d, d), pixelfmt_bgra8888, NULL);
  if (rc != result_OK)
    return rc;

  pixels = bm->base;
  for (y = 0; y < d; y++)
  {
    for (x = 0; x < d; x++)
    {
      cov = orbing_normal(&f, x + 0.5 - d / 2.0, y + 0.5 - d / 2.0, n);
      if (cov == 0.0)
        continue; /* bitmap_create left it transparent */

      orbing_shade(&f, n, rgb);

      pixels[y * d + x] = orbing_pack(cov, rgb);
    }
  }

  return result_OK;
}

/* write the sphere alone as an RGBA PNG; see orbing_render */
static result_t orbing_save(orbing_task_t *task, const char *path)
{
  result_t rc;
  bitmap_t bm;

  rc = orbing_render(task, &bm);
  if (rc == result_OK && bm.base != NULL)
  {
    rc = bitmap_save_png(NULL, &bm, path);
    if (rc != result_OK)
      logf_warning("orbing: saving \"%s\" failed (rc=0x%X)", path, rc);
    else
      logf_info("orbing: saved \"%s\"", path);
  }

  free(bm.base);

  return rc;
}

/* wuss_saveas_save_fn_t: opaque is the orbing_task_t */
static result_t orbing_saveas_save(const char *path, void *opaque)
{
  return orbing_save(opaque, path);
}

/* wuss_saveas_bitmap_fn_t: opaque is the orbing_task_t */
static result_t orbing_saveas_bitmap(bitmap_t **out, void *opaque)
{
  result_t rc;
  bitmap_t bm;

  rc = orbing_render(opaque, &bm);
  if (rc == result_OK && bm.base == NULL)
    rc = result_BAD_ARG; /* no sphere to send */
  if (rc == result_OK)
    rc = bitmap_convert(NULL, &bm, pixelfmt_rgba8888, out);

  free(bm.base);

  return rc;
}

/* the lit light whose marker is within ORBING_GRAB px of (px, py), or -1 */
static int orbing_hit_marker(const orbing_task_t *task,
                             double               cx,
                             double               cy,
                             double               r,
                             int                  px,
                             int                  py)
{
  int    i;
  double mx, my;

  for (i = 0; i < ORBING_NLIGHTS; i++)
  {
    if (!task->lights[i].on)
      continue;

    orbing_marker_pos(&task->lights[i], cx, cy, r, &mx, &my);
    if ((px - mx) * (px - mx) + (py - my) * (py - my) <=
        ORBING_GRAB * ORBING_GRAB)
      return i;
  }

  return -1;
}

static result_t orbing_mouse(orbing_task_t      *task,
                             wuss_mouse_action_t action,
                             point_t             p,
                             wuss_button_t       button,
                             wuss_window_t      *window)
{

  box_t  content;
  double cx, cy, r;
  int    hit;

  if (action == wuss_MOUSE_UP)
    task->dragging = 0;

  if (action == wuss_MOUSE_DOWN && (button & wuss_BUTTON_MENU))
  {
    orbing_menu_update(task);

    return wuss_menu_open_at_pointer(task->base.delegate, &task->base.menu,
                                     &task->base.menu_handle);
  }

  if (window != task->base.window)
    return result_OK; /* strip clicks land on its sliders, or nowhere */

  if (action == wuss_MOUSE_DOWN && !(button & wuss_BUTTON_SELECT))
    return result_OK;

  wuss_window_get_content_bounds(window, &content);
  orbing_layout(box_size(&content), &cx, &cy, &r);

  if (action != wuss_MOUSE_DOWN && !task->dragging)
  {
    /* a grab over a marker */
    hit = orbing_hit_marker(task, cx, cy, r, p.x, p.y);
    wuss_window_set_pointer(window, hit >= 0 ? wuss_POINTER_SHAPE_GRAB
                                             : wuss_POINTER_SHAPE_ARROW);
    return result_OK;
  }

  if (action == wuss_MOUSE_DOWN)
  {
    task->dragging = 1;
    wuss_window_set_pointer(window, wuss_POINTER_SHAPE_GRAB);

    hit = orbing_hit_marker(task, cx, cy, r, p.x, p.y);
    if (hit >= 0)
    {
      task->current = hit; /* grab it where it is; a move then drags it */
      orbing_sync_light(task);
      orbing_invalidate_preview(task);
      return result_OK;
    }
  }

  orbing_light_on(task);
  orbing_aim(&task->lights[task->current], cx, cy, r, p.x, p.y);
  orbing_invalidate_preview(task);

  return result_OK;
}

/* O switches the current light, as its On option does; an arrow key moves
 * its marker, turning the light on, as a drag would */
static result_t orbing_key(orbing_task_t    *task,
                             const wuss_event_t *event)
{
  box_t  content;
  double cx, cy, r;
  double step;
  double mx, my;
  double dx, dy, d, limit;

  if (event->data.key.modifiers & (wuss_KEY_MOD_CTRL | wuss_KEY_MOD_ALT))
    return result_WUSS_KEY_UNCLAIMED;

  if (event->data.key.code == 'O' || event->data.key.code == 'o')
  {
    task->lights[task->current].on = !task->lights[task->current].on;
    wuss_icon_set_selected(task->pane, task->on_icon,
                           task->lights[task->current].on);
    orbing_invalidate_preview(task);
    return result_OK;
  }

  wuss_window_get_content_bounds(task->base.window, &content);
  orbing_layout(box_size(&content), &cx, &cy, &r);

  step = (event->data.key.modifiers & wuss_KEY_MOD_SHIFT) ? ORBING_SHOVE
                                                          : ORBING_NUDGE;

  orbing_marker_pos(&task->lights[task->current], cx, cy, r, &mx, &my);

  switch (event->data.key.code)
  {
  case wuss_KEY_LEFT:  mx -= step; break;
  case wuss_KEY_RIGHT: mx += step; break;
  case wuss_KEY_UP:    my -= step; break;
  case wuss_KEY_DOWN:  my += step; break;
  default:             return result_WUSS_KEY_UNCLAIMED;
  }

  /* stop just short of the wrap band's outer edge: there the light is dead
   * behind and its marker would jump to the top of the band */
  dx    = mx - cx;
  dy    = my - cy;
  d     = sqrt(dx * dx + dy * dy);
  limit = (1.0 + ORBING_WRAP) * r - 0.5;
  if (d > limit)
  {
    mx = cx + dx / d * limit;
    my = cy + dy / d * limit;
  }

  orbing_light_on(task);
  orbing_aim(&task->lights[task->current], cx, cy, r, mx, my);
  orbing_invalidate_preview(task);

  return result_OK;
}

static result_t orbing_menu_select(orbing_task_t      *task,
                                   const wuss_event_t *event)
{
  int index;

  if (event->data.menu_select.menu == &task->base.menu)
  {
    switch (event->data.menu_select.index)
    {
    case ORBING_MENU_LIGHT_COLOUR:
      return orbing_pick(task, ORBING_COLOUR_LIGHT);

    case ORBING_MENU_MUTATE:
      orbing_mutate(task);
      break;

    case ORBING_MENU_RANDOMISE:
      orbing_randomise(task);
      break;

    case ORBING_MENU_RESET:
      orbing_preset(task, 0);
      break;

    default:
      return result_OK; /* a pick on a submenu row itself */
    }

    orbing_sync_rows(task);
    orbing_invalidate_preview(task);
    return result_OK;
  }

  index = event->data.menu_select.index;

  if (event->data.menu_select.menu == &task->display.dithering)
  {
    task->dithering = displaymenu_select(&task->display,
                                         task->base.menu_handle, index);
    orbing_invalidate_preview(task);
    return result_OK;
  }

  if (event->data.menu_select.menu == &task->preset_menu)
  {
    orbing_preset(task, index);
    orbing_sync_rows(task);
    orbing_invalidate_preview(task);
    return result_OK;
  }

  if (event->data.menu_select.menu == &task->texture_menu)
  {
    task->texture = index;
    orbing_sync_rows(task);
    orbing_invalidate_preview(task);
    return result_OK;
  }

  if (event->data.menu_select.menu != &task->light_menu)
    return result_OK;

  task->current = index;
  orbing_sync_light(task);
  orbing_invalidate_preview(task);

  return result_OK;
}

/* a strip click: a colour set's button opens the picker, the On option
 * toggles the current light, or a slider drag stores the value; each
 * reshades */
static result_t orbing_icon(orbing_task_t      *task,
                            wuss_window_t      *window,
                            const wuss_event_t *event)
{
  int which, row, value;

  for (which = 0; which < ORBING_NCOLOURS; which++)
  {
    if (event->data.icon.icon !=
        wuss_colourset_button(task->colour_sets[which]))
      continue;

    /* the picker opens on the press, like a menu */
    if (event->data.icon.action != wuss_MOUSE_DOWN ||
        !(event->data.icon.button &
          (wuss_BUTTON_SELECT | wuss_BUTTON_ADJUST)))
      return result_OK;

    return orbing_pick(task, which);
  }

  if (event->data.icon.icon == task->on_icon)
  {
    if (event->data.icon.action != wuss_MOUSE_UP)
      return result_OK;

    task->lights[task->current].on = !!wuss_icon_get_selected(task->on_icon);
    orbing_invalidate_preview(task);
    return result_OK;
  }

  for (row = 0; row < ORBING_NROWS; row++)
  {
    if (!wuss_slider_row_event(window, &task->rows[row], event, &value))
      continue;

    *orbing_row_field(task, row) = value;
    orbing_invalidate_preview(task);
    break;
  }

  return result_OK;
}

static result_t orbing_handle(wuss_window_t      *window,
                              const wuss_event_t *event,
                              void               *task_data)
{
  orbing_task_t *task;

  task = task_data;

  switch (event->kind)
  {
  case wuss_EVENT_REDRAW:
    return orbing_redraw(event, task);

  case wuss_EVENT_MOUSE:
    return orbing_mouse(task, event->data.mouse.action,
                          event->data.mouse.point, event->data.mouse.button,
                          window);

  case wuss_EVENT_KEY:
  {
    result_t rc;

    rc = wuss_menu_dispatch_shortcut(task->base.delegate, &task->base.menu,
                                     event);
    if (rc != result_WUSS_KEY_UNCLAIMED)
      return rc;

    return orbing_key(task, event);
  }

  case wuss_EVENT_MENU_SELECT:
    return orbing_menu_select(task, event);

  case wuss_EVENT_ICON:
    if (window != task->pane)
      return result_OK;
    return orbing_icon(task, window, event);

  case wuss_EVENT_QUIT:
    orbing_quit(task);
    return result_OK;

  case wuss_EVENT_RELAYOUT:
    if (window != task->base.window)
      return result_OK;
    return orbing_strip_relayout(task);

  default:
    return result_OK;
  }
}

result_t orbing_app_create(wuss_t *wuss)
{
  static const taskapp_desc_t desc =
  {
    .name          = "Orbing",
    .purpose       = "Lit sphere designer",
    .instance_size = sizeof(orbing_task_t),
    .init          = (taskapp_init_fn_t) orbing_init,
    .handle        = orbing_handle,
    .flags         = taskapp_desc_FLAG_ALL_WINDOWS, /* the pane opens the
                                                     * menu too */
    .save_name     = "orbing.png",
    .save          = orbing_saveas_save,
    .save_bitmap   = orbing_saveas_bitmap
  };

  return taskapp_install(wuss, &desc);
}

#endif /* WUSS_APP */
