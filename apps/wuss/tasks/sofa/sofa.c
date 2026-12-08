/* wuss/tasks/sofa/sofa.c -- rotating wireframe sofa and spaceship task */

#ifdef WUSS_APP

#include <assert.h>
#include <stdbool.h>
#include <stdlib.h>

#include <math.h>

#ifdef FORTIFY
#include "fortify/fortify.h"
#endif

#include "base/utils.h"
#include "framebuf/colour.h"
#include "framebuf/palettes.h"
#include "framebuf/pattern.h"
#include "geom/box.h"
#include "geom/region.h"
#include "utils/fxp.h"
#include "utils/rng.h"
#include "wuss/component/colourmenu.h"
#include "wuss/menu.h"
#include "wuss/window.h"

#include "../apps.h"
#include "../common/taskapp.h"
#include "../common/common.h"

/* which model is currently on show */
typedef enum sofa_shape
{
  sofa_SHAPE_SOFA,
  sofa_SHAPE_SHIP,
  sofa_SHAPE_COBRA,
  sofa_SHAPE_TETRAHEDRON,
  sofa_SHAPE_CUBE,
  sofa_SHAPE_OCTAHEDRON,
  sofa_SHAPE_ICOSAHEDRON,
  sofa_SHAPE_DODECAHEDRON,
  sofa_SHAPE__LIMIT
}
sofa_shape_t;

/* a wireframe sofa (seat, backrest, two arms), spaceship or Platonic solid,
 * spinning about its vertical axis; a SELECT click or Menu > Pause
 * pauses/resumes the spin, an ADJUST click or Menu > Model changes the
 * model, Menu > Solid swaps the wireframe for stippled faces lit from the
 * upper left, Menu > Auto-cycle turns the automatic change of model after a few
 * turns on or off, Menu > Randomise (^R) picks a model and colours afresh,
 * Menu > Reset (R) restores the starting view and Menu > Save opens a
 * Save As dialogue (drag its icon onto a Filer window, or Save with a full
 * path already typed) that writes the window's content out. Once a click has
 * given the window the input focus, Space pauses/resumes, Left/Right step the model
 * back/forward and, while paused, Up/Down step the rotation */
typedef struct sofa_task
{
  taskapp_instance_t  base;
  wuss_menu_item_t    menu_items[8]; /* per-instance: a shared static would
                                       * leak one instance's .window pointer
                                       * into another's menu */
  wuss_menu_item_t    model_items[sofa_SHAPE__LIMIT]; /* one row per shape */
  wuss_menu_t         model_menu;
  wuss_colourlist_t   colours; /* Foreground (line), Background */
  colour_t       bg, line, dot;
  double         angle;
  double         zoom; /* scroll-adjustable */
  bool           spinning;
  sofa_shape_t   shape;
  int            turns; /* completed rotations of the current model */
  bool           cycling; /* advance the model every few turns */
  bool           solid;   /* stippled faces instead of the wireframe */
  rng_t          rng;     /* Randomise */
}
sofa_task_t;

/* MENU click pops this menu; the item table and wuss_menu_t live per-instance
 * in sofa_task_t, not as a file-scope static, so that each window's Info row
 * can hold its own .window pointer to the shared proginfo singleton, retargeted
 * just before wuss_menu_open */
enum
{
  SOFA_MENU_PAUSE = 0,
  SOFA_MENU_SAVE,
  SOFA_MENU_MODEL,
  SOFA_MENU_SOLID,
  SOFA_MENU_CYCLE,
  SOFA_MENU_COLOURS,
  SOFA_MENU_RANDOMISE,
  SOFA_MENU_RESET
};

/* "Model" submenu rows, in sofa_shape_t order */
static const char *sofa_shape_names[sofa_SHAPE__LIMIT] =
{
  "Sofa",
  "Ship",
  "Cobra",
  "Tetrahedron",
  "Cube",
  "Octahedron",
  "Icosahedron",
  "Dodecahedron"
};

#define SOFA_VERTEX_DOT 2 /* side, px, of the white marker square drawn at each vertex */

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

#define SOFA_TILT           -0.5 /* static camera tilt, radians, so the seat is visible from above */
#define SOFA_SPIN_PER_FRAME  0.02 /* radians/frame at 60fps, one turn every ~5s */
#define SOFA_ROTATIONS_PER_MODEL 2 /* auto-cycle to the next model after this many full turns */
#define SOFA_CAMERA_DIST     4.0  /* perspective divisor: bigger = flatter */
#define SOFA_UNIT_FRACTION   0.35 /* fraction of min(width,height) per model unit, at zoom 1.0 */
#define SOFA_ZOOM_MIN        0.2
#define SOFA_ZOOM_MAX        4.0
#define SOFA_ZOOM_PER_NOTCH  0.1
#define SOFA_KEY_STEP        0.1 /* radians per Up/Down press while paused */

/* one 3D point */
typedef struct vec3 { double x, y, z; } vec3_t;

/* an axis-aligned box in model space, given as opposite corners */
typedef struct box3 { double x0, y0, z0, x1, y1, z1; } box3_t;

/* the sofa: seat, backrest and two arms, in model units (roughly -1..1) */
static const box3_t sofa_parts[] =
{
  { -0.8, -0.3, -0.5,   0.8,  0.1,  0.5 }, /* seat */
  { -1.0, -0.3,  0.5,   1.0,  0.9,  0.8 }, /* backrest */
  { -1.0, -0.3, -0.5,  -0.8,  0.5,  0.5 }, /* left arm */
  {  0.8, -0.3, -0.5,   1.0,  0.5,  0.5 }, /* right arm */
};

/* cube corner edges, indexing box3_corners' bit-numbered corners (bit0=x,
 * bit1=y, bit2=z; each pair differs in exactly one bit) */
static const int box_cube_edges[12][2] =
{
  { 0, 1 }, { 2, 3 }, { 4, 5 }, { 6, 7 },
  { 0, 2 }, { 1, 3 }, { 4, 6 }, { 5, 7 },
  { 0, 4 }, { 1, 5 }, { 2, 6 }, { 3, 7 },
};

/* a simplified wireframe spaceship: diamond fuselage plus
 * delta wings, model units roughly -1.4..1.4 */
static const vec3_t ship_vertices[10] =
{
  {  0.0,  0.0,  1.3 }, /* 0 nose */
  {  0.0,  0.0, -1.0 }, /* 1 tail */
  {  0.0,  0.35, 0.1 }, /* 2 top */
  {  0.0, -0.35, 0.1 }, /* 3 bottom */
  { -0.5,  0.0,  0.1 }, /* 4 left */
  {  0.5,  0.0,  0.1 }, /* 5 right */
  { -1.4,  0.0, -0.5 }, /* 6 left wingtip */
  { -0.5,  0.0, -0.4 }, /* 7 left wing root rear */
  {  1.4,  0.0, -0.5 }, /* 8 right wingtip */
  {  0.5,  0.0, -0.4 }, /* 9 right wing root rear */
};

static const int ship_edges[18][2] =
{
  { 0, 2 }, { 0, 3 }, { 0, 4 }, { 0, 5 }, /* nose to ring */
  { 1, 2 }, { 1, 3 }, { 1, 4 }, { 1, 5 }, /* tail to ring */
  { 2, 4 }, { 4, 3 }, { 3, 5 }, { 5, 2 }, /* ring */
  { 4, 6 }, { 6, 7 }, { 7, 4 },           /* left wing */
  { 5, 8 }, { 8, 9 }, { 9, 5 },           /* right wing */
};

/* the ship's convex pieces for Solid, each ended by -1: the fuselage, then
 * each flat wing, which comes out double-sided */
static const int ship_hulls[] =
{
  0, 1, 2, 3, 4, 5, -1,
  4, 6, 7, -1,
  5, 8, 9, -1,
};

/* a Cobra Mk. 3 from Elite */
static const vec3_t cobra_vertices[28] =
{
  {  32/100.0,   0/100.0,  76/100.0 },
  { -32/100.0,   0/100.0,  76/100.0 },
  {   0/100.0,  26/100.0,  24/100.0 },
  {-120/100.0,  -3/100.0,  -8/100.0 },
  { 120/100.0,  -3/100.0,  -8/100.0 },
  { -88/100.0,  16/100.0, -40/100.0 },
  {  88/100.0,  16/100.0, -40/100.0 },
  { 128/100.0,  -8/100.0, -40/100.0 },
  {-128/100.0,  -8/100.0, -40/100.0 },
  {   0/100.0,  26/100.0, -40/100.0 },
  { -32/100.0, -24/100.0, -40/100.0 },
  {  32/100.0, -24/100.0, -40/100.0 },
  { -36/100.0,   8/100.0, -40/100.0 },
  {  -8/100.0,  12/100.0, -40/100.0 },
  {   8/100.0,  12/100.0, -40/100.0 },
  {  36/100.0,   8/100.0, -40/100.0 },
  {  36/100.0, -12/100.0, -40/100.0 },
  {   8/100.0, -16/100.0, -40/100.0 },
  {  -8/100.0, -16/100.0, -40/100.0 },
  { -36/100.0, -12/100.0, -40/100.0 },
  {   0/100.0,   0/100.0,  76/100.0 },
  {   0/100.0,   0/100.0,  90/100.0 },
  { -80/100.0,  -6/100.0, -40/100.0 },
  { -80/100.0,   6/100.0, -40/100.0 },
  { -88/100.0,   0/100.0, -40/100.0 },
  {  80/100.0,   6/100.0, -40/100.0 },
  {  88/100.0,   0/100.0, -40/100.0 },
  {  80/100.0,  -6/100.0, -40/100.0 },
};

static const int cobra_edges[38][2] =
{
  {  0,  1 },
  {  0,  4 },
  {  1,  3 },
  {  3,  8 },
  {  4,  7 },
  {  6,  7 },
  {  6,  9 },
  {  5,  9 },
  {  5,  8 },
  {  2,  5 },
  {  2,  6 },
  {  3,  5 },
  {  4,  6 },
  {  1,  2 },
  {  0,  2 },
  {  8, 10 },
  { 10, 11 },
  {  7, 11 },
  {  1, 10 },
  {  0, 11 },
  {  1,  5 },
  {  0,  6 },
  { 20, 21 },
  { 12, 13 },
  { 18, 19 },
  { 14, 15 },
  { 16, 17 },
  { 15, 16 },
  { 14, 17 },
  { 13, 18 },
  { 12, 19 },
  {  2,  9 },
  { 22, 24 },
  { 23, 24 },
  { 22, 23 },
  { 25, 26 },
  { 26, 27 },
  { 25, 27 },
};

/* the Cobra's hull for Solid: vertices 12 onwards are the rear decals and
 * the laser, which sit on or stick out of it */
static const int cobra_hulls[] =
{
  0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, -1,
};

/* the five Platonic solids, vertices normalised to unit circumradius */

static const vec3_t tetra_vertices[4] =
{
  {  0.577350269189626,  0.577350269189626,  0.577350269189626 },
  {  0.577350269189626, -0.577350269189626, -0.577350269189626 },
  { -0.577350269189626,  0.577350269189626, -0.577350269189626 },
  { -0.577350269189626, -0.577350269189626,  0.577350269189626 },
};
static const int tetra_edges[6][2] =
{
  { 0, 1 }, { 0, 2 }, { 0, 3 }, { 1, 2 },
  { 1, 3 }, { 2, 3 },
};

static const vec3_t cube_vertices[8] =
{
  {  0.577350269189626,  0.577350269189626,  0.577350269189626 },
  {  0.577350269189626,  0.577350269189626, -0.577350269189626 },
  {  0.577350269189626, -0.577350269189626,  0.577350269189626 },
  {  0.577350269189626, -0.577350269189626, -0.577350269189626 },
  { -0.577350269189626,  0.577350269189626,  0.577350269189626 },
  { -0.577350269189626,  0.577350269189626, -0.577350269189626 },
  { -0.577350269189626, -0.577350269189626,  0.577350269189626 },
  { -0.577350269189626, -0.577350269189626, -0.577350269189626 },
};
static const int cube_edges[12][2] =
{
  { 0, 1 }, { 0, 2 }, { 0, 4 }, { 1, 3 },
  { 1, 5 }, { 2, 3 }, { 2, 6 }, { 3, 7 },
  { 4, 5 }, { 4, 6 }, { 5, 7 }, { 6, 7 },
};

static const vec3_t octa_vertices[6] =
{
  {               1,               0,               0 },
  {              -1,               0,               0 },
  {               0,               1,               0 },
  {               0,              -1,               0 },
  {               0,               0,               1 },
  {               0,               0,              -1 },
};
static const int octa_edges[12][2] =
{
  { 0, 2 }, { 0, 3 }, { 0, 4 }, { 0, 5 },
  { 1, 2 }, { 1, 3 }, { 1, 4 }, { 1, 5 },
  { 2, 4 }, { 2, 5 }, { 3, 4 }, { 3, 5 },
};

static const vec3_t icosa_vertices[12] =
{
  {               0,  0.525731112119134,  0.85065080835204 },
  {               0,  0.525731112119134, -0.85065080835204 },
  {               0, -0.525731112119134,  0.85065080835204 },
  {               0, -0.525731112119134, -0.85065080835204 },
  {  0.525731112119134,  0.85065080835204,               0 },
  {  0.525731112119134, -0.85065080835204,               0 },
  { -0.525731112119134,  0.85065080835204,               0 },
  { -0.525731112119134, -0.85065080835204,               0 },
  {  0.85065080835204,               0,  0.525731112119134 },
  {  0.85065080835204,               0, -0.525731112119134 },
  { -0.85065080835204,               0,  0.525731112119134 },
  { -0.85065080835204,               0, -0.525731112119134 },
};
static const int icosa_edges[30][2] =
{
  { 0, 2 }, { 0, 4 }, { 0, 6 }, { 0, 8 },
  { 0, 10 }, { 1, 3 }, { 1, 4 }, { 1, 6 },
  { 1, 9 }, { 1, 11 }, { 2, 5 }, { 2, 7 },
  { 2, 8 }, { 2, 10 }, { 3, 5 }, { 3, 7 },
  { 3, 9 }, { 3, 11 }, { 4, 6 }, { 4, 8 },
  { 4, 9 }, { 5, 7 }, { 5, 8 }, { 5, 9 },
  { 6, 10 }, { 6, 11 }, { 7, 10 }, { 7, 11 },
  { 8, 9 }, { 10, 11 },
};

static const vec3_t dodeca_vertices[20] =
{
  {  0.577350269189626,  0.577350269189626,  0.577350269189626 },
  {  0.577350269189626,  0.577350269189626, -0.577350269189626 },
  {  0.577350269189626, -0.577350269189626,  0.577350269189626 },
  {  0.577350269189626, -0.577350269189626, -0.577350269189626 },
  { -0.577350269189626,  0.577350269189626,  0.577350269189626 },
  { -0.577350269189626,  0.577350269189626, -0.577350269189626 },
  { -0.577350269189626, -0.577350269189626,  0.577350269189626 },
  { -0.577350269189626, -0.577350269189626, -0.577350269189626 },
  {               0,  0.35682208977309,  0.934172358962716 },
  {               0,  0.35682208977309, -0.934172358962716 },
  {               0, -0.35682208977309,  0.934172358962716 },
  {               0, -0.35682208977309, -0.934172358962716 },
  {  0.35682208977309,  0.934172358962716,               0 },
  {  0.35682208977309, -0.934172358962716,               0 },
  { -0.35682208977309,  0.934172358962716,               0 },
  { -0.35682208977309, -0.934172358962716,               0 },
  {  0.934172358962716,               0,  0.35682208977309 },
  {  0.934172358962716,               0, -0.35682208977309 },
  { -0.934172358962716,               0,  0.35682208977309 },
  { -0.934172358962716,               0, -0.35682208977309 },
};
static const int dodeca_edges[30][2] =
{
  { 0, 8 }, { 0, 12 }, { 0, 16 }, { 1, 9 },
  { 1, 12 }, { 1, 17 }, { 2, 10 }, { 2, 13 },
  { 2, 16 }, { 3, 11 }, { 3, 13 }, { 3, 17 },
  { 4, 8 }, { 4, 14 }, { 4, 18 }, { 5, 9 },
  { 5, 14 }, { 5, 19 }, { 6, 10 }, { 6, 15 },
  { 6, 18 }, { 7, 11 }, { 7, 15 }, { 7, 19 },
  { 8, 10 }, { 9, 11 }, { 12, 14 }, { 13, 15 },
  { 16, 17 }, { 18, 19 },
};

/* a wireframe model: a vertex array plus an edge index array, and for Solid
 * its convex pieces as -1-ended vertex index lists (NULL: all the vertices
 * make one) */
typedef struct wireframe
{
  const vec3_t *vertices;
  int           nvertices;
  const int   (*edges)[2];
  int           nedges;
  const int    *hulls;
  int           nhulls; /* entries in hulls, separators included */
}
wireframe_t;

#define WIREFRAME(v, e) { v, NELEMS(v), e, NELEMS(e), NULL, 0 }
#define WIREFRAME_HULLS(v, e, h) { v, NELEMS(v), e, NELEMS(e), h, NELEMS(h) }

/* every shape after sofa_SHAPE_SOFA, in sofa_shape_t order */
static const wireframe_t models[] =
{
  WIREFRAME_HULLS(ship_vertices,  ship_edges,  ship_hulls),
  WIREFRAME_HULLS(cobra_vertices, cobra_edges, cobra_hulls),
  WIREFRAME(tetra_vertices,  tetra_edges),
  WIREFRAME(cube_vertices,   cube_edges),
  WIREFRAME(octa_vertices,   octa_edges),
  WIREFRAME(icosa_vertices,  icosa_edges),
  WIREFRAME(dodeca_vertices, dodeca_edges),
};

static void box3_corners(const box3_t *box, vec3_t out[8])
{
  int i;

  for (i = 0; i < 8; i++)
  {
    out[i].x = (i & 1) ? box->x1 : box->x0;
    out[i].y = (i & 2) ? box->y1 : box->y0;
    out[i].z = (i & 4) ? box->z1 : box->z0;
  }
}

static vec3_t rotate_xy(vec3_t v, double tilt, double spin)
{
  vec3_t r;
  double cs, sn, ct, st;

  /* spin about Y (vertical), then tilt about X (camera pitch) */
  cs = cos(spin); sn = sin(spin);
  r.x = v.x * cs + v.z * sn;
  r.y = v.y;
  r.z = -v.x * sn + v.z * cs;

  ct = cos(tilt); st = sin(tilt);
  v.y = r.y * ct - r.z * st;
  v.z = r.y * st + r.z * ct;
  r.y = v.y;
  r.z = v.z;

  return r;
}

/* a screen-space point in fix8_t, for screen_draw_line_wu_fix8 */
typedef struct fix8_point { fix8_t x, y; } fix8_point_t;

static fix8_point_t project(vec3_t v, int cx, int cy, double unit)
{
  fix8_point_t p;
  double       scale;

  scale = SOFA_CAMERA_DIST / (SOFA_CAMERA_DIST + v.z);
  p.x   = FLOAT_TO_FIX8(cx + v.x * unit * scale);
  p.y   = FLOAT_TO_FIX8(cy - v.y * unit * scale);

  return p;
}

/* a marker square, SOFA_VERTEX_DOT on a side, centred on each projected
 * vertex; drawn after the wireframe so the dots sit on top of the edges */
static void draw_vertex_dots(screen_t           *scr,
                             const fix8_point_t *screen,
                             int                 nvertices,
                             colour_t            colour)
{
  int half;
  int i;

  half = SOFA_VERTEX_DOT / 2;

  for (i = 0; i < nvertices; i++)
    screen_fill_square(scr,
                       FIX8_ROUND_TO_INT(screen[i].x) - half,
                       FIX8_ROUND_TO_INT(screen[i].y) - half,
                       SOFA_VERTEX_DOT,
                       colour);
}

/* draw wf turned to sc's angle about the screen point cx,cy: its edges, then
 * a dot on each vertex */
static void draw_wireframe(screen_t          *scr,
                           const wireframe_t *wf,
                           const sofa_task_t *sc,
                           int                cx,
                           int                cy,
                           double             unit)
{
  fix8_point_t        screen[NELEMS(cobra_vertices)]; /* largest model */
  int                 i;
  const fix8_point_t *a, *b;

  assert(wf->nvertices <= (int) NELEMS(screen));

  for (i = 0; i < wf->nvertices; i++)
    screen[i] = project(rotate_xy(wf->vertices[i], SOFA_TILT, sc->angle),
                        cx, cy, unit);

  for (i = 0; i < wf->nedges; i++)
  {
    a = &screen[wf->edges[i][0]];
    b = &screen[wf->edges[i][1]];
    screen_draw_line_wu_fix8(scr, a->x, a->y, b->x, b->y, sc->line);
  }

  draw_vertex_dots(scr, screen, wf->nvertices, sc->dot);
}

/* ----------------------------------------------------------------------- */

#define SOFA_FACE_MAX_VERTICES 8  /* the Cobra's rear face has 7 */
#define SOFA_MAX_FACES        24  /* the sofa: four boxes of six */
#define SOFA_MAX_VERTICES     32  /* the sofa: four boxes of eight */
#define SOFA_HULL_EPSILON     1e-6
#define SOFA_AMBIENT          0.2 /* light on a face turned from the lamp */

/* one flat face of a solid: its vertices in order round the edge, and its
 * outward unit normal, both in model space */
typedef struct face
{
  int    nvertices;
  int    vertices[SOFA_FACE_MAX_VERTICES];
  vec3_t normal;
}
face_t;

/* a model's faces, found once from its convex pieces */
typedef struct solid
{
  const vec3_t *vertices;
  int           nvertices;
  int           nfaces;
  face_t        faces[SOFA_MAX_FACES];
}
solid_t;

static solid_t solids[sofa_SHAPE__LIMIT];

static vec3_t vec3_sub(vec3_t a, vec3_t b)
{
  vec3_t r;

  r.x = a.x - b.x;
  r.y = a.y - b.y;
  r.z = a.z - b.z;

  return r;
}

static double vec3_dot(vec3_t a, vec3_t b)
{
  return a.x * b.x + a.y * b.y + a.z * b.z;
}

static vec3_t vec3_cross(vec3_t a, vec3_t b)
{
  vec3_t r;

  r.x = a.y * b.z - a.z * b.y;
  r.y = a.z * b.x - a.x * b.z;
  r.z = a.x * b.y - a.y * b.x;

  return r;
}

/* put a face's vertices in order round its centroid */
static void face_order(face_t *f, const vec3_t *v)
{
  vec3_t c, u, w, d;
  double angle[SOFA_FACE_MAX_VERTICES];
  int    i, j, vi;
  double a;

  c.x = c.y = c.z = 0.0;
  for (i = 0; i < f->nvertices; i++)
  {
    c.x += v[f->vertices[i]].x;
    c.y += v[f->vertices[i]].y;
    c.z += v[f->vertices[i]].z;
  }
  c.x /= f->nvertices;
  c.y /= f->nvertices;
  c.z /= f->nvertices;

  u = vec3_sub(v[f->vertices[0]], c);
  w = vec3_cross(f->normal, u);

  /* insertion sort by angle about the normal */
  for (i = 0; i < f->nvertices; i++)
  {
    vi = f->vertices[i];
    d  = vec3_sub(v[vi], c);
    a  = atan2(vec3_dot(d, w), vec3_dot(d, u));
    for (j = i; j > 0 && angle[j - 1] > a; j--)
    {
      angle[j]       = angle[j - 1];
      f->vertices[j] = f->vertices[j - 1];
    }
    angle[j]       = a;
    f->vertices[j] = vi;
  }
}

/* add the faces of the convex hull of the n vertices idx[] to s: every plane
 * through three of them with none of the rest outside. A flat piece passes
 * both ways round, so comes out double-sided. */
static void solid_add_hull(solid_t *s, const int *idx, int n)
{
  const vec3_t *v;
  int           first;
  int           i, j, k, m, sign, f;
  vec3_t        nrm;
  double        len, d, e;
  face_t       *face;

  v     = s->vertices;
  first = s->nfaces;

  for (i = 0; i < n; i++)
    for (j = i + 1; j < n; j++)
      for (k = j + 1; k < n; k++)
      {
        nrm = vec3_cross(vec3_sub(v[idx[j]], v[idx[i]]),
                         vec3_sub(v[idx[k]], v[idx[i]]));
        len = sqrt(vec3_dot(nrm, nrm));
        if (len < SOFA_HULL_EPSILON)
          continue; /* collinear */

        nrm.x /= len;
        nrm.y /= len;
        nrm.z /= len;

        /* try the plane facing each way */
        for (sign = 0; sign < 2; sign++)
        {
          if (sign)
          {
            nrm.x = -nrm.x;
            nrm.y = -nrm.y;
            nrm.z = -nrm.z;
          }
          d = vec3_dot(nrm, v[idx[i]]);

          for (m = 0; m < n; m++)
            if (vec3_dot(nrm, v[idx[m]]) - d > SOFA_HULL_EPSILON)
              break;
          if (m < n)
            continue; /* a vertex lies outside */

          /* another triple of this piece may have found the plane already;
           * a plane of a different piece is its own face */
          for (f = first; f < s->nfaces; f++)
            if (vec3_dot(s->faces[f].normal, nrm) > 1.0 - SOFA_HULL_EPSILON)
              break;
          if (f < s->nfaces)
            continue;

          assert(s->nfaces < SOFA_MAX_FACES);
          if (s->nfaces >= SOFA_MAX_FACES)
            return;

          face            = &s->faces[s->nfaces++];
          face->normal    = nrm;
          face->nvertices = 0;
          for (m = 0; m < n; m++)
          {
            e = vec3_dot(nrm, v[idx[m]]) - d;
            if (e >= -SOFA_HULL_EPSILON &&
                face->nvertices < SOFA_FACE_MAX_VERTICES)
              face->vertices[face->nvertices++] = idx[m];
          }
          face_order(face, v);
        }
      }
}

/* find wf's faces: each -1-ended piece in hulls, or all its vertices */
static void solid_build(solid_t *s, const wireframe_t *wf)
{
  int all[SOFA_MAX_VERTICES];
  int i, start;

  s->vertices  = wf->vertices;
  s->nvertices = wf->nvertices;
  s->nfaces    = 0;

  if (wf->hulls == NULL)
  {
    assert(wf->nvertices <= SOFA_MAX_VERTICES);
    for (i = 0; i < wf->nvertices; i++)
      all[i] = i;
    solid_add_hull(s, all, wf->nvertices);
    return;
  }

  start = 0;
  for (i = 0; i < wf->nhulls; i++)
  {
    if (wf->hulls[i] >= 0)
      continue;
    solid_add_hull(s, &wf->hulls[start], i - start);
    start = i + 1;
  }
}

/* build every model's faces, once: the sofa as one model of four boxes */
static void solids_init(void)
{
  static bool   ready = false;
  static vec3_t sofa_vertices[NELEMS(sofa_parts) * 8];
  static int    sofa_hulls[NELEMS(sofa_parts) * 9];
  wireframe_t   sofa;
  size_t        part;
  int           i;

  if (ready)
    return;

  for (part = 0; part < NELEMS(sofa_parts); part++)
  {
    box3_corners(&sofa_parts[part], &sofa_vertices[part * 8]);
    for (i = 0; i < 8; i++)
      sofa_hulls[part * 9 + i] = (int) part * 8 + i;
    sofa_hulls[part * 9 + 8] = -1;
  }

  sofa.vertices  = sofa_vertices;
  sofa.nvertices = NELEMS(sofa_vertices);
  sofa.edges     = NULL;
  sofa.nedges    = 0;
  sofa.hulls     = sofa_hulls;
  sofa.nhulls    = NELEMS(sofa_hulls);
  solid_build(&solids[sofa_SHAPE_SOFA], &sofa);

  for (i = sofa_SHAPE_SHIP; i < sofa_SHAPE__LIMIT; i++)
    solid_build(&solids[i], &models[i - sofa_SHAPE_SHIP]);

  ready = true;
}

/* a face due to be painted: how far away and how brightly lit */
typedef struct face_draw
{
  int    face;
  double depth;
  int    level; /* Bayer coverage of the lit colour, 0..64 */
}
face_draw_t;

/* draw s turned to sc's angle about the screen point cx,cy as faces stippled
 * between the line colour and its shade by how squarely each one meets the
 * light. Faces turned away are culled and the rest painted far to near.
 * ponytail: painter's sort by face centroid, which can misorder the sofa's
 * touching boxes at some angles; a depth buffer if that shows. */
static result_t draw_solid(screen_t          *scr,
                           const solid_t     *s,
                           const sofa_task_t *sc,
                           int                cx,
                           int                cy,
                           double             unit,
                           const box_t       *clip,
                           point_t            origin)
{
  result_t      rc;
  vec3_t        rotated[SOFA_MAX_VERTICES];
  point_t       screen[SOFA_MAX_VERTICES];
  vec3_t        light;
  double        len;
  face_draw_t   order[SOFA_MAX_FACES];
  int           ndraw;
  int           i, j, k;
  fix8_point_t  p;
  const face_t *f;
  vec3_t        c, n;
  face_draw_t   fd;
  colour_t      shade;
  point_t       pts[SOFA_FACE_MAX_VERTICES];
  region_t     *region;
  pattern_t     pat;
  box_t         bounds, run;
  int           y, nruns;
  const int    *runs;

  assert(s->nvertices <= SOFA_MAX_VERTICES);

  for (i = 0; i < s->nvertices; i++)
  {
    rotated[i] = rotate_xy(s->vertices[i], SOFA_TILT, sc->angle);
    p          = project(rotated[i], cx, cy, unit);
    screen[i]  = POINT(FIX8_ROUND_TO_INT(p.x), FIX8_ROUND_TO_INT(p.y));
  }

  /* a lamp up and to the left, on the viewer's side, in view space */
  light.x = -0.5;
  light.y =  0.6;
  light.z = -0.6;
  len     = sqrt(vec3_dot(light, light));
  light.x /= len;
  light.y /= len;
  light.z /= len;

  ndraw = 0;
  for (i = 0; i < s->nfaces; i++)
  {
    f = &s->faces[i];

    c.x = c.y = c.z = 0.0;
    for (j = 0; j < f->nvertices; j++)
    {
      c.x += rotated[f->vertices[j]].x;
      c.y += rotated[f->vertices[j]].y;
      c.z += rotated[f->vertices[j]].z;
    }
    c.x /= f->nvertices;
    c.y /= f->nvertices;
    c.z /= f->nvertices;

    /* the eye sits at z = -SOFA_CAMERA_DIST */
    n    = rotate_xy(f->normal, SOFA_TILT, sc->angle);
    c.z += SOFA_CAMERA_DIST;
    if (vec3_dot(n, c) >= 0.0)
      continue; /* turned away */

    len      = SOFA_AMBIENT + (1.0 - SOFA_AMBIENT) * MAX(0.0, vec3_dot(n, light));
    fd.face  = i;
    fd.depth = c.z;
    fd.level = (int) (len * 64.0 + 0.5);

    /* insertion sort, farthest first */
    for (k = ndraw; k > 0 && order[k - 1].depth < fd.depth; k--)
      order[k] = order[k - 1];
    order[k] = fd;
    ndraw++;
  }

  shade = colour_mix(sc->line, colour_rgb(0, 0, 0), 3, 4);

  for (i = 0; i < ndraw; i++)
  {
    f = &s->faces[order[i].face];
    for (j = 0; j < f->nvertices; j++)
      pts[j] = screen[f->vertices[j]];

    rc = region_from_polygon(NULL, pts, f->nvertices, clip, &region);
    if (rc)
      return rc;
    if (region == NULL)
      continue;

    pat = pattern_from_preset((screen_pattern_t) (screen_PATTERN_BAYER0 +
                                                  order[i].level),
                              sc->line, shade);
    pat.origin = origin;

    bounds = region_bounds(region);
    for (y = bounds.y0; y < bounds.y1; y++)
    {
      nruns = region_row(region, y, &runs);
      for (j = 0; j < nruns; j++)
      {
        run.x0 = runs[j * 2];
        run.y0 = y;
        run.x1 = runs[j * 2 + 1];
        run.y1 = y + 1;
        screen_fill_pattern(scr, &run, &pat);
      }
    }

    region_destroy(region);
  }

  return result_OK;
}

/* the starting view, as sofa_create and Reset restore it */
static void sofa_defaults(sofa_task_t *task)
{
  task->bg       = colour_rgb(0x7E, 0x25, 0x53);
  task->line     = colour_rgb(0xFF, 0xA3, 0x00);
  task->dot      = colour_rgb(0xFF, 0xFF, 0xFF);
  task->angle    = 0.0;
  task->zoom     = 1.0;
  task->spinning = true;
  task->shape    = sofa_SHAPE_SOFA;
  task->turns    = 0;
  task->cycling  = true;
  task->solid    = false;
}

/* pick the model and every colour afresh */
static void sofa_randomise(sofa_task_t *task)
{
  task->shape = (sofa_shape_t) rng_range(&task->rng, sofa_SHAPE__LIMIT);
  task->turns = 0;
  task->bg    = colour_random(&task->rng);
  task->line  = colour_random_contrast(&task->rng, task->bg);
  task->dot   = colour_random_contrast(&task->rng, task->bg);
}

static result_t sofa_init(sofa_task_t *task)
{
  wuss_t *wuss;
  int     i;

  wuss = task->base.wuss;

  rng_seed(&task->rng, (uint32_t) rand());
  sofa_defaults(task);

  wuss_colourlist_init_pair(&task->colours, wuss, &task->line, &task->bg);

  WUSS_MENU_ITEM_SHORTCUT(task->menu_items, SOFA_MENU_PAUSE, "Pause",
                          wuss_MENU_ITEM_NONE, "SPACE");

  taskapp_save_row(&task->base, task->menu_items, SOFA_MENU_SAVE,
                   wuss_MENU_ITEM_NONE);

  for (i = 0; i < sofa_SHAPE__LIMIT; i++)
    WUSS_MENU_ITEM(task->model_items, i, sofa_shape_names[i],
                   wuss_MENU_ITEM_NONE);

  WUSS_MENU_TITLE(task->model_menu, "Model", task->model_items,
                 NELEMS(task->model_items));

  WUSS_MENU_ITEM_MENU(task->menu_items, SOFA_MENU_MODEL, "Model",
                      wuss_MENU_ITEM_DASHED, &task->model_menu);

  WUSS_MENU_ITEM(task->menu_items, SOFA_MENU_SOLID, "Solid",
                 wuss_MENU_ITEM_NONE);

  WUSS_MENU_ITEM(task->menu_items, SOFA_MENU_CYCLE, "Auto-cycle",
                 wuss_MENU_ITEM_NONE);

  WUSS_MENU_ITEM_MENU(task->menu_items, SOFA_MENU_COLOURS, "Colours",
                      wuss_MENU_ITEM_NONE, &task->colours.menu);

  WUSS_MENU_ITEM_SHORTCUT(task->menu_items, SOFA_MENU_RANDOMISE, "Randomise",
                          wuss_MENU_ITEM_DASHED, "^R");
  WUSS_MENU_ITEM_SHORTCUT(task->menu_items, SOFA_MENU_RESET, "Reset",
                          wuss_MENU_ITEM_NONE, "R");

  WUSS_MENU_TITLE(task->base.menu, "Sofa", task->menu_items,
                 NELEMS(task->menu_items));

  return result_OK;
}

static result_t sofa_redraw(const wuss_event_t *event, void *task_data)
{
  sofa_task_t *sc;
  screen_t    *scr;
  const box_t *content, *bounds;
  int          cx, cy, sx, sy;
  double       unit;
  point_t      origin;
  wireframe_t  box;
  vec3_t       corners[8];
  size_t       part;

  sc = task_data;

  scr     = event->data.redraw.scr;
  content = event->data.redraw.content;
  bounds  = event->data.redraw.bounds;
  sx      = event->data.redraw.scroll.x;
  sy      = event->data.redraw.scroll.y;

  screen_fill_rect(scr,
                   content->x0,
                   content->y0, box_size(content),
                   sc->bg);

  cx   = bounds->x0 - sx + (bounds->x1 - bounds->x0) / 2;
  cy   = bounds->y0 - sy + (bounds->y1 - bounds->y0) / 2;
  unit = MIN(bounds->x1 - bounds->x0, bounds->y1 - bounds->y0) * SOFA_UNIT_FRACTION * sc->zoom;

  if (sc->solid)
  {
    /* lock the stipple to the content, as partial redraws must agree */
    origin = POINT(bounds->x0 - sx, bounds->y0 - sy);
    return draw_solid(scr, &solids[sc->shape], sc, cx, cy, unit, content,
                      origin);
  }

  if (sc->shape == sofa_SHAPE_SOFA)
  {
    /* each part is a box: its corners joined by the cube's edges */
    box.vertices  = corners;
    box.nvertices = NELEMS(corners);
    box.edges     = box_cube_edges;
    box.nedges    = NELEMS(box_cube_edges);
    for (part = 0; part < NELEMS(sofa_parts); part++)
    {
      box3_corners(&sofa_parts[part], corners);
      draw_wireframe(scr, &box, sc, cx, cy, unit);
    }
  }
  else
  {
    draw_wireframe(scr, &models[sc->shape - sofa_SHAPE_SHIP], sc, cx, cy,
                   unit);
  }

  return result_OK;
}

/* set every tick from the task's state, for the next open and in place on
 * any level now open, as an ADJUST pick leaves the menu open */
static void sofa_menu_update(sofa_task_t *sc)
{
  wuss_menu_handle_t h;

  h = sc->base.menu_handle;
  wuss_menu_tick_exclusive_live(h, &sc->model_menu, sc->shape);
  wuss_menu_tick_item_live(h, &sc->base.menu, SOFA_MENU_PAUSE, !sc->spinning);
  wuss_menu_tick_item_live(h, &sc->base.menu, SOFA_MENU_SOLID, sc->solid);
  wuss_menu_tick_item_live(h, &sc->base.menu, SOFA_MENU_CYCLE, sc->cycling);
}

static result_t sofa_mouse(wuss_window_t *window,
                           wuss_button_t  button,
                           void          *task_data)
{
  sofa_task_t *sc;

  sc = task_data;

  if (button & wuss_BUTTON_MENU)
  {
    sofa_menu_update(sc);

    return wuss_menu_open_at_pointer(sc->base.delegate, &sc->base.menu,
                                     &sc->base.menu_handle);
  }

  if (button & wuss_BUTTON_ADJUST)
  {
    sc->shape = (sc->shape + 1) % sofa_SHAPE__LIMIT;
    sc->turns = 0;
    wuss_window_invalidate_visible(window);
  }
  else if (button & wuss_BUTTON_SELECT)
  {
    sc->spinning = !sc->spinning;
  }

  return result_OK;
}

/* Left/Right step to the previous/next model; Up/Down step the rotation
 * back/forward while paused. Anything else is passed back unclaimed. */
static result_t sofa_key(sofa_task_t *sc, int code)
{
  int dir;

  switch (code)
  {
  case wuss_KEY_UP:
  case wuss_KEY_DOWN:
    if (sc->spinning)
      return result_WUSS_KEY_UNCLAIMED;
    sc->angle += (code == wuss_KEY_UP ? -1 : 1) * SOFA_KEY_STEP;
    wuss_window_invalidate_visible(sc->base.window);
    return result_OK;

  case wuss_KEY_LEFT:  dir = sofa_SHAPE__LIMIT - 1; break;
  case wuss_KEY_RIGHT: dir = 1;                     break;
  default:             return result_WUSS_KEY_UNCLAIMED;
  }

  sc->shape = (sc->shape + dir) % sofa_SHAPE__LIMIT;
  sc->turns = 0;
  sofa_menu_update(sc);
  wuss_window_invalidate_visible(sc->base.window);

  return result_OK;
}

static result_t sofa_scroll(wuss_window_t *window,
                            int            delta,
                            void          *task_data)
{
  sofa_task_t *sc;

  sc = task_data;

  sc->zoom += delta * SOFA_ZOOM_PER_NOTCH;
  sc->zoom  = CLAMP(sc->zoom, SOFA_ZOOM_MIN, SOFA_ZOOM_MAX);

  wuss_window_invalidate_visible(window);

  return result_OK;
}

static result_t sofa_idle(void *task_data)
{
  sofa_task_t *task;

  task = task_data;

  /* the shared proginfo singleton is a second window on this same
   * (autoclose) delegate while its dialogue is open, so closing the main
   * window alone doesn't necessarily empty task->base.windows immediately --
   * guard against the dangling window in the meantime */
  if (task->base.window == NULL)
    return result_OK;

  if (!task->spinning)
    return result_OK;

  task->angle += SOFA_SPIN_PER_FRAME;
  if (task->angle > 2.0 * M_PI)
  {
    task->angle -= 2.0 * M_PI;
    if (task->cycling && ++task->turns >= SOFA_ROTATIONS_PER_MODEL)
    {
      task->turns = 0;
      task->shape = (task->shape + 1) % sofa_SHAPE__LIMIT;
      sofa_menu_update(task);
    }
  }

  wuss_window_invalidate_visible(task->base.window);

  return result_OK;
}

static result_t sofa_menu_select(sofa_task_t *sc, const wuss_event_t *event)
{
  if (wuss_menu_select_is(event, &sc->base.menu, SOFA_MENU_PAUSE))
  {
    sc->spinning = !sc->spinning;
    sofa_menu_update(sc);
    return result_OK;
  }

  if (wuss_menu_select_is(event, &sc->base.menu, SOFA_MENU_SOLID))
  {
    sc->solid = !sc->solid;
    sofa_menu_update(sc);
    wuss_window_invalidate_visible(sc->base.window);
    return result_OK;
  }

  if (wuss_menu_select_is(event, &sc->base.menu, SOFA_MENU_CYCLE))
  {
    sc->cycling = !sc->cycling;
    sc->turns   = 0; /* a re-enabled cycle gives the model its full turns */
    sofa_menu_update(sc);
    return result_OK;
  }

  if (event->data.menu_select.menu == &sc->base.menu &&
      (event->data.menu_select.index == SOFA_MENU_RANDOMISE ||
       event->data.menu_select.index == SOFA_MENU_RESET))
  {
    if (event->data.menu_select.index == SOFA_MENU_RANDOMISE)
      sofa_randomise(sc);
    else
      sofa_defaults(sc);

    sofa_menu_update(sc);
    wuss_window_invalidate_visible(sc->base.window);
    return result_OK;
  }

  if (event->data.menu_select.menu == &sc->model_menu)
  {
    /* restart the model's rotation count so it gets its full turns before
     * the idle auto-advance moves on */
    sc->shape = (sofa_shape_t) event->data.menu_select.index;
    sc->turns = 0;
    sofa_menu_update(sc);
    wuss_window_invalidate_visible(sc->base.window);
    return result_OK;
  }

  if (wuss_colourlist_selected(&sc->colours, sc->base.wuss, event))
    wuss_window_invalidate_visible(sc->base.window);

  return result_OK;
}

static result_t sofa_handle(wuss_window_t      *window,
                            const wuss_event_t *event,
                            void               *task_data)
{
  sofa_task_t *sc;

  sc = task_data;

  switch (event->kind)
  {
  case wuss_EVENT_REDRAW:
    return sofa_redraw(event, task_data);

  case wuss_EVENT_MOUSE:
    if (event->data.mouse.action != wuss_MOUSE_DOWN)
      return result_OK;
    return sofa_mouse(window, event->data.mouse.button, task_data);

  case wuss_EVENT_SCROLL:
    return sofa_scroll(window, event->data.scroll.delta, task_data);

  case wuss_EVENT_IDLE:
    return sofa_idle(task_data);

  case wuss_EVENT_KEY:
  {
    result_t rc;

    if (!task_key_is_plain(sc->base.delegate, &sc->base.menu, event, &rc))
      return rc;

    return sofa_key(sc, event->data.key.code);
  }

  case wuss_EVENT_PRE_SUBMENU_OPEN:
    return task_pre_submenu_open(&sc->colours, sc->base.wuss, event);

  case wuss_EVENT_MENU_SELECT:
    return sofa_menu_select(sc, event);

  default:
    return result_OK;
  }
}

result_t sofa_app_create(wuss_t *wuss)
{
  static const taskapp_desc_t desc =
  {
    .name          = "Sofa",
    .purpose       = "Rotating wireframe shapes",
    .instance_size = sizeof(sofa_task_t),
    .window_size   = { 180, 160 },
    .init          = (taskapp_init_fn_t) sofa_init,
    .handle        = sofa_handle,
    .save_name     = "sofa.png"
  };

  solids_init();

  return taskapp_install(wuss, &desc);
}

#endif /* WUSS_APP */
