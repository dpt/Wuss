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
#include "utils/easing.h"
#include "utils/fxp.h"
#include "utils/rng.h"
#include "wuss/component/colourmenu.h"
#include "wuss/menu.h"
#include "wuss/window.h"

#include "../apps.h"
#include "../common/taskapp.h"
#include "../common/common.h"
#include "../common/easingmenu.h"
#include "../common/speedmenu.h"

/* which model is currently on show, in Model menu order */
typedef enum sofa_shape
{
  sofa_SHAPE_SOFA,
  sofa_SHAPE_CHAIR,
  sofa_SHAPE_LAMP,
  sofa_SHAPE_HOUSE,
  sofa_SHAPE_TOWER,
  sofa_SHAPE_LIGHTHOUSE,
  sofa_SHAPE_WINDMILL,
  sofa_SHAPE_PENCIL,      /* first of the things */
  sofa_SHAPE_GOBLET,
  sofa_SHAPE_HOURGLASS,
  sofa_SHAPE_ANVIL,
  sofa_SHAPE_TOP,
  sofa_SHAPE_PAWN,
  sofa_SHAPE_SNOWMAN,
  sofa_SHAPE_MUSHROOM,
  sofa_SHAPE_TREE,
  sofa_SHAPE_ROBOT,
  sofa_SHAPE_SHIP,        /* first of the craft */
  sofa_SHAPE_COBRA,
  sofa_SHAPE_ROCKET,
  sofa_SHAPE_SATELLITE,
  sofa_SHAPE_CAR,
  sofa_SHAPE_TETRAHEDRON, /* first of the solids */
  sofa_SHAPE_CUBE,
  sofa_SHAPE_OCTAHEDRON,
  sofa_SHAPE_ICOSAHEDRON,
  sofa_SHAPE_DODECAHEDRON,
  sofa_SHAPE_PYRAMID,
  sofa_SHAPE_GEM,
  sofa_SHAPE_CRYSTAL,
  sofa_SHAPE__LIMIT
}
sofa_shape_t;

#define SOFA_FACE_MAX_VERTICES  16  /* the widest lathe cap */
#define SOFA_MAX_FACES         200
#define SOFA_MAX_VERTICES      200
#define SOFA_MAX_EDGES         512
#define SOFA_MAX_HULLS         300  /* hull index entries, separators included */

/* one 3D point */
typedef struct vec3 { double x, y, z; } vec3_t;

/* one flat face of a solid: its vertices in order round the edge, and its
 * outward unit normal, both in model space */
typedef struct face
{
  int    nvertices;
  int    vertices[SOFA_FACE_MAX_VERTICES];
  vec3_t normal;
}
face_t;

/* the model on show, built from its description when the shape changes:
 * vertices, convex pieces as -1-ended index lists, edges and faces */
typedef struct mesh
{
  int    shape; /* built for, or sofa_SHAPE__LIMIT for nothing yet */
  int    nvertices;
  vec3_t vertices[SOFA_MAX_VERTICES];
  int    nhulls;
  int    hulls[SOFA_MAX_HULLS];
  int    nedges;
  int    edges[SOFA_MAX_EDGES][2];
  int    nfaces;
  face_t faces[SOFA_MAX_FACES];
}
mesh_t;

/* sofa_task::flags bits */
enum
{
  sofa_FLAG_SPINNING   = 1u << 0,
  sofa_FLAG_CYCLING    = 1u << 1, /* advance the model every few turns */
  sofa_FLAG_SOLID      = 1u << 2, /* stippled faces instead of the wireframe */
  sofa_FLAG_MOVE_LIGHT = 1u << 3, /* when solid, turn the light, not model */
  sofa_FLAG_REVERSALS  = 1u << 4  /* random backwards runs */
};

/* a wireframe sofa (seat, backrest, two arms), one of many other models or
 * a Platonic solid, spinning about its vertical axis; a SELECT click or Menu > Pause
 * pauses/resumes the spin, Menu > Speed picks its rate (< and > step it), an
 * ADJUST click or Menu > Model changes the model, Menu > View > Solid swaps
 * the wireframe for stippled faces lit from the upper left, Menu > View >
 * Move light holds a solid model still and sends the light round it instead,
 * Menu > Auto-cycle turns the automatic change of model after a few turns on
 * or off, Menu > Reversals turns the random backwards runs on or off,
 * Menu > Easing picks the curve for those runs (None by default),
 * Menu > Randomise (^R) picks a speed, model, easing and colours afresh,
 * Menu > Reset (R) restores the starting view and Menu > Save opens a
 * Save As dialogue (drag its icon onto a Filer window, or Save with a full
 * path already typed) that writes the window's content out. Once a click has
 * given the window the input focus, Space pauses/resumes, S toggles Solid, L
 * toggles Move light, Up/Down step the model back/forward and, while paused,
 * Left/Right step the rotation of the model or light */
typedef struct sofa_task
{
  taskapp_instance_t  base;
  wuss_menu_item_t    menu_items[10]; /* per-instance: a shared static would
                                       * leak one instance's .window pointer
                                       * into another's menu */
  wuss_menu_item_t    view_items[3];
  wuss_menu_t         view_menu;
  speedmenu_t         speeds;
  wuss_menu_item_t    model_items[sofa_SHAPE__LIMIT]; /* one row per shape */
  wuss_menu_t         model_menu;
  easingmenu_t        easings;
  wuss_colourlist_t   colours; /* Foreground (line), Background */
  colour_t       bg, line, dot;
  double         angle;       /* of the model */
  double         light_angle; /* of the light, from its upper left home */
  double         zoom; /* scroll-adjustable */
  unsigned int   flags; /* sofa_FLAG_* */
  sofa_shape_t   shape;
  int            turns; /* completed rotations of the current model */
  easing_kind_t  easing;       /* shapes those runs; easing_LINEAR = None */
  double         reversing;    /* fraction of the backwards run still to do */
  double         reverse_from; /* turning angle at the start of that run */
  rng_t          rng;     /* Randomise */
  mesh_t         mesh;    /* the shape's geometry */
}
sofa_task_t;

/* MENU click pops this menu; the item table and wuss_menu_t live per-instance
 * in sofa_task_t, not as a file-scope static, so that each window's Info row
 * can hold its own .window pointer to the shared proginfo singleton, retargeted
 * just before wuss_menu_open */
enum
{
  SOFA_MENU_SAVE = 0,
  SOFA_MENU_VIEW,
  SOFA_MENU_PAUSE,
  SOFA_MENU_SPEED,
  SOFA_MENU_MODEL,
  SOFA_MENU_CYCLE,
  SOFA_MENU_REVERSALS,
  SOFA_MENU_EASING,
  SOFA_MENU_RANDOMISE,
  SOFA_MENU_RESET
};

/* "View" submenu rows */
enum
{
  SOFA_VIEW_SOLID = 0,
  SOFA_VIEW_MOVE_LIGHT,
  SOFA_VIEW_COLOURS
};

/* "Model" submenu rows, in sofa_shape_t order */
static const char *sofa_shape_names[sofa_SHAPE__LIMIT] =
{
  "Sofa",
  "Chair",
  "Lamp",
  "House",
  "Tower",
  "Lighthouse",
  "Windmill",
  "Pencil",
  "Goblet",
  "Hourglass",
  "Anvil",
  "Top",
  "Pawn",
  "Snowman",
  "Mushroom",
  "Tree",
  "Robot",
  "Ship",
  "Cobra",
  "Rocket",
  "Satellite",
  "Car",
  "Tetrahedron",
  "Cube",
  "Octahedron",
  "Icosahedron",
  "Dodecahedron",
  "Pyramid",
  "Gem",
  "Crystal"
};

#define SOFA_VERTEX_DOT 2 /* side, px, of the white marker square drawn at each vertex */

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

#define SOFA_TILT           -0.5 /* static camera tilt, radians, so the seat is visible from above */
#define SOFA_SPIN_PER_FRAME  0.02 /* radians/frame at 60fps, one turn every ~5s */
#define SOFA_ROTATIONS_PER_MODEL 2 /* auto-cycle to the next model after this many full turns */
#define SOFA_REVERSE_ANGLE   (M_PI / 2.0) /* radians covered by a backwards run */
#define SOFA_REVERSE_ODDS    200  /* one frame in this many starts a run; too often and auto-cycle never advances */
#define SOFA_CAMERA_DIST     4.0  /* perspective divisor: bigger = flatter */
#define SOFA_UNIT_FRACTION   0.35 /* fraction of min(width,height) per model unit, at zoom 1.0 */
#define SOFA_ZOOM_MIN        0.2
#define SOFA_ZOOM_MAX        4.0
#define SOFA_ZOOM_PER_NOTCH  0.1
#define SOFA_KEY_STEP        0.1 /* radians per Left/Right press while paused */

/* an axis-aligned box in model space, given as opposite corners */
typedef struct box3 { double x0, y0, z0, x1, y1, z1; } box3_t;

/* a ring of a lathed piece: radius r (0 for a single point on the axis) at
 * h along the axis, its vertices turned by twist sides */
typedef struct ring { double r, h, twist; } ring_t;

#define SOFA_MAX_RINGS 5

/* how a piece of a model is made; each piece is convex */
typedef enum piece_kind
{
  PIECE_BOX,    /* an axis-aligned box */
  PIECE_LATHE,  /* rings of n vertices round an axis */
  PIECE_BALL,   /* a lathed sphere of radius rings[0].r */
  PIECE_POINTS  /* the hull of a point list; flat gives a two-sided plate */
}
piece_kind_t;

typedef struct piece
{
  piece_kind_t  kind;
  box3_t        box;    /* BOX */
  int           n;      /* LATHE, BALL: vertices per ring */
  char          axis;   /* LATHE: 'x', 'y' or 'z' */
  vec3_t        at;     /* LATHE, BALL: where the axis starts */
  int           nrings;
  ring_t        rings[SOFA_MAX_RINGS];
  const vec3_t *points; /* POINTS */
  int           npoints;
}
piece_t;

#define R(r, h)  { r, h, 0.0 }
#define RT(r, h) { r, h, 0.5 } /* turned half a side */

#define BOX(x0, y0, z0, x1, y1, z1) \
  { .kind = PIECE_BOX, .box = { x0, y0, z0, x1, y1, z1 } }
#define LATHE(n_, axis_, x, y, z, ...) \
  { .kind = PIECE_LATHE, .n = n_, .axis = axis_, .at = { x, y, z }, \
    .nrings = sizeof((ring_t[]) { __VA_ARGS__ }) / sizeof(ring_t), \
    .rings = { __VA_ARGS__ } }
#define BALL(n_, x, y, z, r_) \
  { .kind = PIECE_BALL, .n = n_, .axis = 'y', .at = { x, y, z }, \
    .nrings = 1, .rings = { R(r_, 0.0) } }
#define POINTS(p) \
  { .kind = PIECE_POINTS, .points = p, .npoints = NELEMS(p) }

/* the sofa: seat, backrest and two arms, in model units (roughly -1..1) */
static const piece_t sofa_pieces[] =
{
  BOX(-0.8, -0.3, -0.5,   0.8,  0.1,  0.5), /* seat */
  BOX(-1.0, -0.3,  0.5,   1.0,  0.9,  0.8), /* backrest */
  BOX(-1.0, -0.3, -0.5,  -0.8,  0.5,  0.5), /* left arm */
  BOX( 0.8, -0.3, -0.5,   1.0,  0.5,  0.5), /* right arm */
};

static const piece_t chair_pieces[] =
{
  BOX(-0.5, -0.05, -0.5,   0.5,  0.05,  0.5),  /* seat */
  BOX(-0.5,  0.05,  0.4,   0.5,  1.0,   0.5),  /* back */
  BOX(-0.5, -0.9,  -0.5,  -0.4, -0.05, -0.4),  /* legs */
  BOX( 0.4, -0.9,  -0.5,   0.5, -0.05, -0.4),
  BOX(-0.5, -0.9,   0.4,  -0.4, -0.05,  0.5),
  BOX( 0.4, -0.9,   0.4,   0.5, -0.05,  0.5),
};

static const piece_t lamp_pieces[] =
{
  LATHE(10, 'y', 0.0, -0.9,  0.0, R(0.5, 0.0), R(0.4, 0.12)),  /* base */
  LATHE( 6, 'y', 0.0, -0.78, 0.0, R(0.05, 0.0), R(0.05, 1.0)), /* stem */
  LATHE(10, 'y', 0.0,  0.2,  0.0, R(0.6, 0.0), R(0.3, 0.6)),   /* shade */
};

static const vec3_t house_roof[] =
{
  { -0.9, 0.2, -0.7 }, {  0.9, 0.2, -0.7 },
  { -0.9, 0.2,  0.7 }, {  0.9, 0.2,  0.7 },
  { -0.9, 0.8,  0.0 }, {  0.9, 0.8,  0.0 },
};

static const piece_t house_pieces[] =
{
  BOX(-0.8, -0.8, -0.6,  0.8,  0.2,  0.6), /* walls */
  POINTS(house_roof),
  BOX( 0.35, 0.4, -0.4,  0.55, 0.95, -0.2), /* chimney */
};

#define MERLON(x, z) \
  LATHE(4, 'y', x, 0.55, z, RT(0.1, 0.0), RT(0.1, 0.25))

static const piece_t tower_pieces[] =
{
  LATHE(12, 'y', 0.0, -1.0, 0.0, R(0.6, 0.0), R(0.6, 1.4)),  /* wall */
  LATHE(12, 'y', 0.0,  0.4, 0.0, R(0.7, 0.0), R(0.7, 0.15)), /* parapet */
  MERLON( 0.58,  0.0),  MERLON( 0.41,  0.41),
  MERLON( 0.0,   0.58), MERLON(-0.41,  0.41),
  MERLON(-0.58,  0.0),  MERLON(-0.41, -0.41),
  MERLON( 0.0,  -0.58), MERLON( 0.41, -0.41),
};

static const piece_t lighthouse_pieces[] =
{
  LATHE(10, 'y', 0.0, -1.0,  0.0, R(0.45, 0.0), R(0.28, 1.2)), /* tower */
  LATHE(10, 'y', 0.0,  0.2,  0.0, R(0.4, 0.0), R(0.4, 0.06)),  /* gallery */
  LATHE( 8, 'y', 0.0,  0.26, 0.0, R(0.2, 0.0), R(0.2, 0.3)),   /* lantern */
  LATHE( 8, 'y', 0.0,  0.56, 0.0, R(0.26, 0.0), R(0.0, 0.25)), /* roof */
};

static const piece_t windmill_pieces[] =
{
  LATHE(8, 'y', 0.0, -1.0, 0.0, R(0.5, 0.0), R(0.3, 1.3)),  /* tower */
  LATHE(8, 'y', 0.0,  0.3, 0.0, R(0.33, 0.0), R(0.0, 0.35)), /* cap */
  BOX(-0.1,   0.25, -0.52,  0.1,  0.45, -0.47), /* hub */
  BOX(-0.07,  0.42, -0.47,  0.07, 1.25, -0.43), /* sails */
  BOX(-0.07, -0.55, -0.47,  0.07, 0.28, -0.43),
  BOX(-0.9,   0.28, -0.47, -0.07, 0.42, -0.43),
  BOX( 0.07,  0.28, -0.47,  0.9,  0.42, -0.43),
};

static const piece_t pencil_pieces[] =
{
  LATHE(6, 'x', 0.0, 0.0, 0.0, R(0.15, -1.0), R(0.15, 0.6), R(0.0, 1.0)),
  LATHE(6, 'x', 0.0, 0.0, 0.0, R(0.16, -1.2), R(0.16, -1.0)), /* eraser */
};

static const piece_t goblet_pieces[] =
{
  LATHE(12, 'y', 0.0, -1.0, 0.0, R(0.45, 0.0), R(0.4, 0.05)),  /* foot */
  LATHE( 6, 'y', 0.0, -1.0, 0.0, R(0.06, 0.05), R(0.06, 0.8)), /* stem */
  LATHE(12, 'y', 0.0, -0.2, 0.0,                               /* bowl */
        R(0.06, 0.0), R(0.35, 0.15), R(0.5, 0.5), R(0.5, 1.0)),
};

#define HOURGLASS_ROD(x, z) \
  LATHE(4, 'y', x, -0.8, z, RT(0.05, 0.0), RT(0.05, 1.6))

static const piece_t hourglass_pieces[] =
{
  LATHE(10, 'y', 0.0, -0.8, 0.0, R(0.5, 0.0), R(0.5, 0.2), R(0.06, 0.8)),
  LATHE(10, 'y', 0.0,  0.0, 0.0, R(0.06, 0.0), R(0.5, 0.6), R(0.5, 0.8)),
  LATHE( 4, 'y', 0.0, -0.9, 0.0, RT(0.85, 0.0), RT(0.85, 0.1)), /* plates */
  LATHE( 4, 'y', 0.0,  0.8, 0.0, RT(0.85, 0.0), RT(0.85, 0.1)),
  HOURGLASS_ROD( 0.5,  0.5), HOURGLASS_ROD(-0.5,  0.5),
  HOURGLASS_ROD( 0.5, -0.5), HOURGLASS_ROD(-0.5, -0.5),
};

static const piece_t anvil_pieces[] =
{
  BOX(-0.5,  -0.8,  -0.35,  0.5,  -0.6,  0.35), /* foot */
  BOX(-0.3,  -0.6,  -0.2,   0.3,  -0.1,  0.2),  /* waist */
  BOX(-0.6,  -0.1,  -0.3,   0.6,   0.25, 0.3),  /* face */
  BOX(-0.85,  0.05, -0.15, -0.6,   0.25, 0.15), /* heel */
  LATHE(8, 'x', 0.6, 0.075, 0.0, R(0.17, 0.0), R(0.0, 0.6)), /* horn */
};

static const piece_t top_pieces[] =
{
  LATHE(12, 'y', 0.0, -0.9, 0.0,
        R(0.0, 0.0), R(0.75, 0.7), R(0.75, 0.85), R(0.3, 1.05)),
  LATHE( 6, 'y', 0.0,  0.15, 0.0, R(0.07, 0.0), R(0.07, 0.6)), /* handle */
};

static const piece_t pawn_pieces[] =
{
  LATHE(12, 'y', 0.0, -1.0, 0.0, R(0.5, 0.0), R(0.5, 0.12), R(0.38, 0.2)),
  LATHE(12, 'y', 0.0, -0.8, 0.0, R(0.33, 0.0), R(0.15, 0.9)),  /* body */
  LATHE(12, 'y', 0.0,  0.1, 0.0, R(0.28, 0.0), R(0.28, 0.07)), /* collar */
  BALL(10, 0.0, 0.45, 0.0, 0.3),                               /* head */
};

static const piece_t snowman_pieces[] =
{
  BALL(10, 0.0, -0.6, 0.0, 0.5),
  BALL(10, 0.0,  0.1, 0.0, 0.35),
  BALL(10, 0.0,  0.6, 0.0, 0.25),
  LATHE(10, 'y', 0.0, 0.8,  0.0, R(0.3, 0.0), R(0.3, 0.03)),   /* brim */
  LATHE(10, 'y', 0.0, 0.83, 0.0, R(0.18, 0.0), R(0.18, 0.3)),  /* hat */
  LATHE( 6, 'z', 0.0, 0.6, -0.24, R(0.05, 0.0), R(0.0, -0.25)), /* nose */
};

static const piece_t mushroom_pieces[] =
{
  LATHE(10, 'y', 0.0, -0.9, 0.0, R(0.25, 0.0), R(0.2, 0.7)), /* stem */
  LATHE(12, 'y', 0.0, -0.2, 0.0,                             /* cap */
        R(0.3, 0.0), R(0.85, 0.1), R(0.8, 0.35), R(0.55, 0.6), R(0.0, 0.75)),
};

static const piece_t tree_pieces[] =
{
  LATHE( 6, 'y', 0.0, -1.0,  0.0, R(0.12, 0.0), R(0.12, 0.4)), /* trunk */
  LATHE(10, 'y', 0.0, -0.6,  0.0, R(0.7, 0.0), R(0.0, 0.7)),
  LATHE(10, 'y', 0.0, -0.15, 0.0, R(0.55, 0.0), R(0.0, 0.6)),
  LATHE(10, 'y', 0.0,  0.25, 0.0, R(0.4, 0.0), R(0.0, 0.55)),
};

static const piece_t robot_pieces[] =
{
  BOX(-0.4,  -0.3,  -0.25,  0.4,   0.5,   0.25), /* torso */
  BOX(-0.08,  0.5,  -0.08,  0.08,  0.55,  0.08), /* neck */
  BOX(-0.22,  0.55, -0.2,   0.22,  0.9,   0.2),  /* head */
  BOX(-0.6,  -0.2,  -0.1,  -0.45,  0.45,  0.1),  /* arms */
  BOX( 0.45, -0.2,  -0.1,   0.6,   0.45,  0.1),
  BOX(-0.3,  -1.0,  -0.12, -0.08, -0.35,  0.12), /* legs */
  BOX( 0.08, -1.0,  -0.12,  0.3,  -0.35,  0.12),
  LATHE(4, 'y', 0.0, 0.9, 0.0, RT(0.02, 0.0), RT(0.02, 0.2)), /* aerial */
  BALL(6, 0.0, 1.12, 0.0, 0.05),
};

/* the rocket's fins: flat quads, so two-sided */
static const vec3_t rocket_fin_px[] =
{
  {  0.25, -0.7, 0.0 }, {  0.55, -0.85, 0.0 },
  {  0.55, -0.6, 0.0 }, {  0.25, -0.3,  0.0 },
};
static const vec3_t rocket_fin_nx[] =
{
  { -0.25, -0.7, 0.0 }, { -0.55, -0.85, 0.0 },
  { -0.55, -0.6, 0.0 }, { -0.25, -0.3,  0.0 },
};
static const vec3_t rocket_fin_pz[] =
{
  { 0.0, -0.7,  0.25 }, { 0.0, -0.85, 0.55 },
  { 0.0, -0.6,  0.55 }, { 0.0, -0.3,  0.25 },
};
static const vec3_t rocket_fin_nz[] =
{
  { 0.0, -0.7, -0.25 }, { 0.0, -0.85, -0.55 },
  { 0.0, -0.6, -0.55 }, { 0.0, -0.3,  -0.25 },
};

static const piece_t rocket_pieces[] =
{
  LATHE(8, 'y', 0.0, -0.7, 0.0,                    /* body and nose */
        R(0.25, 0.0), R(0.25, 1.0), R(0.2, 1.3), R(0.1, 1.5), R(0.0, 1.6)),
  LATHE(8, 'y', 0.0, -0.7, 0.0, R(0.15, 0.0), R(0.22, -0.2)), /* nozzle */
  POINTS(rocket_fin_px), POINTS(rocket_fin_nx),
  POINTS(rocket_fin_pz), POINTS(rocket_fin_nz),
};

static const piece_t satellite_pieces[] =
{
  BOX(-0.25, -0.3,  -0.25,  0.25,  0.3,  0.25), /* body */
  BOX(-1.2,  -0.02, -0.25, -0.35,  0.02, 0.25), /* panels */
  BOX( 0.35, -0.02, -0.25,  1.2,   0.02, 0.25),
  BOX(-0.35, -0.02, -0.02, -0.25,  0.02, 0.02), /* booms */
  BOX( 0.25, -0.02, -0.02,  0.35,  0.02, 0.02),
  LATHE(10, 'y', 0.0, 0.3, 0.0, R(0.08, 0.0), R(0.45, 0.25)), /* dish */
  LATHE( 4, 'y', 0.0, 0.55, 0.0, RT(0.02, 0.0), RT(0.02, 0.25)),
};

static const vec3_t car_cabin[] =
{
  { -0.55, 0.05, -0.4  }, { 0.45, 0.05, -0.4  },
  { -0.55, 0.05,  0.4  }, { 0.45, 0.05,  0.4  },
  { -0.35, 0.4,  -0.35 }, { 0.2,  0.4,  -0.35 },
  { -0.35, 0.4,   0.35 }, { 0.2,  0.4,   0.35 },
};

#define CAR_WHEEL(x, z) \
  LATHE(10, 'z', x, -0.3, z, R(0.22, -0.08), R(0.22, 0.08))

static const piece_t car_pieces[] =
{
  BOX(-1.0, -0.3, -0.45,  1.0, 0.05, 0.45), /* body */
  POINTS(car_cabin),
  CAR_WHEEL( 0.6,  0.47), CAR_WHEEL(-0.6,  0.47),
  CAR_WHEEL( 0.6, -0.47), CAR_WHEEL(-0.6, -0.47),
};

static const piece_t pyramid_pieces[] =
{
  LATHE(4, 'y', 0.0, -0.6, 0.0, RT(0.95, 0.0), R(0.0, 1.2)),
};

static const piece_t gem_pieces[] =
{
  LATHE(8, 'y', 0.0, -0.7, 0.0,
        R(0.0, 0.0), R(0.9, 0.8), R(0.9, 0.88), RT(0.55, 1.2)),
};

static const piece_t crystal_pieces[] =
{
  LATHE(6, 'y', 0.0, -0.95, 0.0,
        R(0.0, 0.0), R(0.4, 0.35), R(0.4, 1.5), R(0.0, 1.9)),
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

/* a model: either a vertex array and an edge index array, with its convex
 * pieces as -1-ended vertex index lists (NULL: all the vertices make one),
 * or a list of pieces whose face edges make the wireframe */
typedef struct model
{
  const vec3_t  *vertices;
  int            nvertices;
  const int    (*edges)[2];
  int            nedges;
  const int     *hulls;
  int            nhulls; /* entries in hulls, separators included */
  const piece_t *pieces;
  int            npieces;
}
model_t;

#define MODEL_WIRE(v, e) \
  { v, NELEMS(v), e, NELEMS(e), NULL, 0, NULL, 0 }
#define MODEL_WIRE_HULLS(v, e, h) \
  { v, NELEMS(v), e, NELEMS(e), h, NELEMS(h), NULL, 0 }
#define MODEL_PIECES(p) \
  { NULL, 0, NULL, 0, NULL, 0, p, NELEMS(p) }

static const model_t models[sofa_SHAPE__LIMIT] =
{
  [sofa_SHAPE_SOFA]         = MODEL_PIECES(sofa_pieces),
  [sofa_SHAPE_CHAIR]        = MODEL_PIECES(chair_pieces),
  [sofa_SHAPE_LAMP]         = MODEL_PIECES(lamp_pieces),
  [sofa_SHAPE_HOUSE]        = MODEL_PIECES(house_pieces),
  [sofa_SHAPE_TOWER]        = MODEL_PIECES(tower_pieces),
  [sofa_SHAPE_LIGHTHOUSE]   = MODEL_PIECES(lighthouse_pieces),
  [sofa_SHAPE_WINDMILL]     = MODEL_PIECES(windmill_pieces),
  [sofa_SHAPE_PENCIL]       = MODEL_PIECES(pencil_pieces),
  [sofa_SHAPE_GOBLET]       = MODEL_PIECES(goblet_pieces),
  [sofa_SHAPE_HOURGLASS]    = MODEL_PIECES(hourglass_pieces),
  [sofa_SHAPE_ANVIL]        = MODEL_PIECES(anvil_pieces),
  [sofa_SHAPE_TOP]          = MODEL_PIECES(top_pieces),
  [sofa_SHAPE_PAWN]         = MODEL_PIECES(pawn_pieces),
  [sofa_SHAPE_SNOWMAN]      = MODEL_PIECES(snowman_pieces),
  [sofa_SHAPE_MUSHROOM]     = MODEL_PIECES(mushroom_pieces),
  [sofa_SHAPE_TREE]         = MODEL_PIECES(tree_pieces),
  [sofa_SHAPE_ROBOT]        = MODEL_PIECES(robot_pieces),
  [sofa_SHAPE_SHIP]         = MODEL_WIRE_HULLS(ship_vertices, ship_edges,
                                               ship_hulls),
  [sofa_SHAPE_COBRA]        = MODEL_WIRE_HULLS(cobra_vertices, cobra_edges,
                                               cobra_hulls),
  [sofa_SHAPE_ROCKET]       = MODEL_PIECES(rocket_pieces),
  [sofa_SHAPE_SATELLITE]    = MODEL_PIECES(satellite_pieces),
  [sofa_SHAPE_CAR]          = MODEL_PIECES(car_pieces),
  [sofa_SHAPE_TETRAHEDRON]  = MODEL_WIRE(tetra_vertices, tetra_edges),
  [sofa_SHAPE_CUBE]         = MODEL_WIRE(cube_vertices, cube_edges),
  [sofa_SHAPE_OCTAHEDRON]   = MODEL_WIRE(octa_vertices, octa_edges),
  [sofa_SHAPE_ICOSAHEDRON]  = MODEL_WIRE(icosa_vertices, icosa_edges),
  [sofa_SHAPE_DODECAHEDRON] = MODEL_WIRE(dodeca_vertices, dodeca_edges),
  [sofa_SHAPE_PYRAMID]      = MODEL_PIECES(pyramid_pieces),
  [sofa_SHAPE_GEM]          = MODEL_PIECES(gem_pieces),
  [sofa_SHAPE_CRYSTAL]      = MODEL_PIECES(crystal_pieces),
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

/* draw m turned to sc's angle about the screen point cx,cy: its edges, then
 * a dot on each vertex */
static void draw_wireframe(screen_t          *scr,
                           const mesh_t      *m,
                           const sofa_task_t *sc,
                           int                cx,
                           int                cy,
                           double             unit)
{
  fix8_point_t        screen[SOFA_MAX_VERTICES];
  int                 i;
  const fix8_point_t *a, *b;

  for (i = 0; i < m->nvertices; i++)
    screen[i] = project(rotate_xy(m->vertices[i], SOFA_TILT, sc->angle),
                        cx, cy, unit);

  for (i = 0; i < m->nedges; i++)
  {
    a = &screen[m->edges[i][0]];
    b = &screen[m->edges[i][1]];
    screen_draw_line_wu_fix8(scr, a->x, a->y, b->x, b->y, sc->line);
  }

  draw_vertex_dots(scr, screen, m->nvertices, sc->dot);
}

/* ----------------------------------------------------------------------- */

#define SOFA_HULL_EPSILON     1e-6
#define SOFA_AMBIENT          0.2 /* light on a face turned from the lamp */
#define SOFA_BALL_BANDS       4   /* latitude bands of a PIECE_BALL */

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
 * both ways round, so comes out double-sided.
 * ponytail: O(n^4) in a piece's vertices, fine for the few dozen of a
 * PIECE_BALL; generate lathe faces directly if bigger pieces come. */
static void mesh_add_hull(mesh_t *s, const int *idx, int n)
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

/* append a vertex; false if the mesh is full */
static bool mesh_add_vertex(mesh_t *m, vec3_t v)
{
  assert(m->nvertices < SOFA_MAX_VERTICES);
  if (m->nvertices >= SOFA_MAX_VERTICES)
    return false;

  m->vertices[m->nvertices++] = v;

  return true;
}

/* append a lathe's rings: each ring's points round p's axis at p->at */
static void mesh_add_rings(mesh_t        *m,
                           const piece_t *p,
                           const ring_t  *rings,
                           int            nrings)
{
  int    i, k;
  double a, u, w;
  vec3_t v;

  for (i = 0; i < nrings; i++)
    for (k = 0; k < (rings[i].r == 0.0 ? 1 : p->n); k++)
    {
      a = 2.0 * M_PI * (k + rings[i].twist) / p->n;
      u = rings[i].r * cos(a);
      w = rings[i].r * sin(a);

      switch (p->axis)
      {
      case 'x':
        v.x = rings[i].h; v.y = u; v.z = w;
        break;
      case 'z':
        v.x = u; v.y = w; v.z = rings[i].h;
        break;
      default:
        v.x = u; v.y = rings[i].h; v.z = w;
        break;
      }

      v.x += p->at.x;
      v.y += p->at.y;
      v.z += p->at.z;
      if (!mesh_add_vertex(m, v))
        return;
    }
}

/* append a piece's vertices, then its hull entry */
static void mesh_add_piece(mesh_t *m, const piece_t *p)
{
  int    first;
  vec3_t corners[8];
  ring_t rings[SOFA_BALL_BANDS + 1];
  double theta;
  int    i;

  first = m->nvertices;

  switch (p->kind)
  {
  case PIECE_BOX:
    box3_corners(&p->box, corners);
    for (i = 0; i < 8; i++)
      mesh_add_vertex(m, corners[i]);
    break;

  case PIECE_LATHE:
    mesh_add_rings(m, p, p->rings, p->nrings);
    break;

  case PIECE_BALL:
    /* pole to pole, a ring at each band edge */
    for (i = 0; i <= SOFA_BALL_BANDS; i++)
    {
      theta          = M_PI * i / SOFA_BALL_BANDS;
      rings[i].r     = p->rings[0].r * sin(theta);
      rings[i].h     = p->rings[0].r * cos(theta);
      rings[i].twist = 0.0;
    }
    rings[0].r = rings[SOFA_BALL_BANDS].r = 0.0;
    mesh_add_rings(m, p, rings, SOFA_BALL_BANDS + 1);
    break;

  case PIECE_POINTS:
    for (i = 0; i < p->npoints; i++)
      mesh_add_vertex(m, p->points[i]);
    break;
  }

  if (m->nhulls + (m->nvertices - first) + 1 > SOFA_MAX_HULLS)
  {
    assert(0);
    return;
  }

  for (i = first; i < m->nvertices; i++)
    m->hulls[m->nhulls++] = i;
  m->hulls[m->nhulls++] = -1;
}

/* append edge a-b unless it is there already */
static void mesh_add_edge(mesh_t *m, int a, int b)
{
  int i;

  if (a > b)
  {
    i = a;
    a = b;
    b = i;
  }

  for (i = 0; i < m->nedges; i++)
    if (m->edges[i][0] == a && m->edges[i][1] == b)
      return;

  assert(m->nedges < SOFA_MAX_EDGES);
  if (m->nedges >= SOFA_MAX_EDGES)
    return;

  m->edges[m->nedges][0] = a;
  m->edges[m->nedges][1] = b;
  m->nedges++;
}

/* build shape's vertices, hulls, faces and edges into m */
static void mesh_build(mesh_t *m, sofa_shape_t shape)
{
  const model_t *model;
  int            i, j, start;
  const face_t  *f;

  model = &models[shape];

  m->shape     = shape;
  m->nvertices = 0;
  m->nhulls    = 0;
  m->nedges    = 0;
  m->nfaces    = 0;

  if (model->pieces)
  {
    for (i = 0; i < model->npieces; i++)
      mesh_add_piece(m, &model->pieces[i]);
  }
  else
  {
    for (i = 0; i < model->nvertices; i++)
      mesh_add_vertex(m, model->vertices[i]);

    if (model->hulls)
    {
      assert(model->nhulls <= SOFA_MAX_HULLS);
      for (i = 0; i < model->nhulls; i++)
        m->hulls[i] = model->hulls[i];
      m->nhulls = model->nhulls;
    }
    else
    {
      for (i = 0; i < m->nvertices; i++)
        m->hulls[i] = i;
      m->hulls[i] = -1;
      m->nhulls   = m->nvertices + 1;
    }
  }

  start = 0;
  for (i = 0; i < m->nhulls; i++)
  {
    if (m->hulls[i] >= 0)
      continue;
    mesh_add_hull(m, &m->hulls[start], i - start);
    start = i + 1;
  }

  if (model->edges)
  {
    for (i = 0; i < model->nedges; i++)
      mesh_add_edge(m, model->edges[i][0], model->edges[i][1]);
  }
  else
  {
    /* the wireframe is the faces' outlines */
    for (i = 0; i < m->nfaces; i++)
    {
      f = &m->faces[i];
      for (j = 0; j < f->nvertices; j++)
        mesh_add_edge(m, f->vertices[j], f->vertices[(j + 1) % f->nvertices]);
    }
  }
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
 * ponytail: painter's sort by face centroid, which can misorder touching or
 * crossing pieces at some angles; a depth buffer if that shows. */
static result_t draw_solid(screen_t          *scr,
                           const mesh_t      *s,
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

  /* a lamp up and to the left, on the viewer's side, in view space, then
   * carried round the view's vertical axis */
  light.x = -0.5;
  light.y =  0.6;
  light.z = -0.6;
  len     = sqrt(vec3_dot(light, light));
  light.x /= len;
  light.y /= len;
  light.z /= len;
  light    = rotate_xy(light, 0.0, sc->light_angle);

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

/* the angle that the spin turns: the light's or the model's. A wireframe is
 * unlit, so there the model always turns. Whatever changes the answer must
 * also zero reversing, as reverse_from belongs to the old angle */
static double *sofa_turning_angle(sofa_task_t *task)
{
  unsigned int both;

  both = sofa_FLAG_SOLID | sofa_FLAG_MOVE_LIGHT;

  return (task->flags & both) == both ? &task->light_angle : &task->angle;
}

/* the starting view, as sofa_create and Reset restore it */
static void sofa_defaults(sofa_task_t *task)
{
  task->bg          = colour_rgb(0x7E, 0x25, 0x53);
  task->line        = colour_rgb(0xFF, 0xA3, 0x00);
  task->dot         = colour_rgb(0xFF, 0xFF, 0xFF);
  task->angle       = 0.0;
  task->light_angle = 0.0;
  task->zoom        = 1.0;
  task->flags       = sofa_FLAG_SPINNING | sofa_FLAG_CYCLING |
                      sofa_FLAG_REVERSALS;
  task->shape       = sofa_SHAPE_SOFA;
  task->turns       = 0;
  task->easing      = easing_LINEAR; /* row 0, "None" */
  task->reversing   = 0.0;
  task->speeds.rate = SPEEDMENU_NORMAL;
}

/* pick the speed, model, easing and every colour afresh */
static void sofa_randomise(sofa_task_t *task)
{
  task->speeds.rate = rng_range(&task->rng, SPEEDMENU_NRATES);

  task->shape     = (sofa_shape_t) rng_range(&task->rng, sofa_SHAPE__LIMIT);
  task->turns     = 0;
  task->easing    = (easing_kind_t) rng_range(&task->rng, easing_NKINDS);
  task->reversing = 0.0;
  task->bg        = colour_random(&task->rng);
  task->line      = colour_random_contrast(&task->rng, task->bg);
  task->dot       = colour_random_contrast(&task->rng, task->bg);
}

static result_t sofa_init(sofa_task_t *task)
{
  wuss_t *wuss;
  int     i;

  wuss = task->base.wuss;

  rng_seed(&task->rng, (uint32_t) rand());
  sofa_defaults(task);

  wuss_colourlist_init_pair(&task->colours, wuss, &task->line, &task->bg);

  taskapp_save_row(&task->base, task->menu_items, SOFA_MENU_SAVE,
                   wuss_MENU_ITEM_NONE);

  WUSS_MENU_ITEM_SHORTCUT(task->view_items, SOFA_VIEW_SOLID, "Solid",
                          wuss_MENU_ITEM_NONE, "S");

  /* shaded from the start, so that L does nothing to the initial wireframe */
  WUSS_MENU_ITEM_SHORTCUT(task->view_items, SOFA_VIEW_MOVE_LIGHT, "Move light",
                          wuss_MENU_ITEM_DISABLED, "L");

  WUSS_MENU_ITEM_MENU(task->view_items, SOFA_VIEW_COLOURS, "Colours",
                      wuss_MENU_ITEM_NONE, &task->colours.menu);

  WUSS_MENU_TITLE(task->view_menu, "View", task->view_items,
                 NELEMS(task->view_items));

  WUSS_MENU_ITEM_MENU(task->menu_items, SOFA_MENU_VIEW, "View",
                      wuss_MENU_ITEM_NONE, &task->view_menu);

  WUSS_MENU_ITEM_SHORTCUT(task->menu_items, SOFA_MENU_PAUSE, "Pause",
                          wuss_MENU_ITEM_DASHED, "SPACE");

  speedmenu_init(&task->speeds, task->menu_items, SOFA_MENU_SPEED);

  task->mesh.shape = sofa_SHAPE__LIMIT; /* built at the first redraw */

  /* a divider above the first of the things, the craft and the solids */
  for (i = 0; i < sofa_SHAPE__LIMIT; i++)
    WUSS_MENU_ITEM(task->model_items, i, sofa_shape_names[i],
                   (i == sofa_SHAPE_PENCIL ||
                    i == sofa_SHAPE_SHIP ||
                    i == sofa_SHAPE_TETRAHEDRON) ? wuss_MENU_ITEM_DASHED
                                                 : wuss_MENU_ITEM_NONE);

  WUSS_MENU_TITLE(task->model_menu, "Model", task->model_items,
                 NELEMS(task->model_items));

  WUSS_MENU_ITEM_MENU(task->menu_items, SOFA_MENU_MODEL, "Model",
                      wuss_MENU_ITEM_NONE, &task->model_menu);

  WUSS_MENU_ITEM(task->menu_items, SOFA_MENU_CYCLE, "Auto-cycle",
                 wuss_MENU_ITEM_NONE);

  WUSS_MENU_ITEM(task->menu_items, SOFA_MENU_REVERSALS, "Reversals",
                 wuss_MENU_ITEM_NONE);

  easingmenu_init(&task->easings);

  WUSS_MENU_ITEM_MENU(task->menu_items, SOFA_MENU_EASING, "Easing",
                      wuss_MENU_ITEM_NONE, &task->easings.menu);

  WUSS_MENU_ITEM_SHORTCUT(task->menu_items, SOFA_MENU_RANDOMISE, "Randomise",
                          wuss_MENU_ITEM_NONE, "^R");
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

  /* every route that changes the shape lands here before it shows */
  if (sc->mesh.shape != (int) sc->shape)
    mesh_build(&sc->mesh, sc->shape);

  if (sc->flags & sofa_FLAG_SOLID)
  {
    /* lock the stipple to the content, as partial redraws must agree */
    origin = POINT(bounds->x0 - sx, bounds->y0 - sy);
    return draw_solid(scr, &sc->mesh, sc, cx, cy, unit, content, origin);
  }

  draw_wireframe(scr, &sc->mesh, sc, cx, cy, unit);

  return result_OK;
}

/* set every tick and shade from the task's state, for the next open and in
 * place on any level now open, as an ADJUST pick leaves the menu open */
static void sofa_menu_update(sofa_task_t *sc)
{
  wuss_menu_handle_t h;

  h = sc->base.menu_handle;
  speedmenu_set(&sc->speeds, h, sc->speeds.rate);
  wuss_menu_tick_exclusive_live(h, &sc->model_menu, sc->shape);
  wuss_menu_tick_item_live(h, &sc->base.menu, SOFA_MENU_PAUSE,
                           (sc->flags & sofa_FLAG_SPINNING) == 0);
  wuss_menu_tick_item_live(h, &sc->view_menu, SOFA_VIEW_SOLID,
                           (sc->flags & sofa_FLAG_SOLID) != 0);
  wuss_menu_tick_item_live(h, &sc->view_menu, SOFA_VIEW_MOVE_LIGHT,
                           (sc->flags & sofa_FLAG_MOVE_LIGHT) != 0);
  wuss_menu_disable_item_live(h, &sc->view_menu, SOFA_VIEW_MOVE_LIGHT,
                              (sc->flags & sofa_FLAG_SOLID) == 0);
  wuss_menu_tick_item_live(h, &sc->base.menu, SOFA_MENU_CYCLE,
                           (sc->flags & sofa_FLAG_CYCLING) != 0);
  wuss_menu_tick_item_live(h, &sc->base.menu, SOFA_MENU_REVERSALS,
                           (sc->flags & sofa_FLAG_REVERSALS) != 0);
  wuss_menu_tick_exclusive_live(h, &sc->easings.menu, sc->easing);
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
    sc->flags ^= sofa_FLAG_SPINNING;
  }

  return result_OK;
}

/* Up/Down step to the previous/next model; Left/Right step the rotation (of
 * the light, if that is what turns) back/forward while paused; '<' '>' step
 * the speed. Anything else is passed back unclaimed. */
static result_t sofa_key(sofa_task_t *sc, int code)
{
  int dir;

  if (speedmenu_key(&sc->speeds, sc->base.menu_handle, code))
    return result_OK;

  switch (code)
  {
  case wuss_KEY_LEFT:
  case wuss_KEY_RIGHT:
    if (sc->flags & sofa_FLAG_SPINNING)
      return result_WUSS_KEY_UNCLAIMED;
    *sofa_turning_angle(sc) += (code == wuss_KEY_LEFT ? -1 : 1) * SOFA_KEY_STEP;
    sc->reversing            = 0.0; /* a run resumed later would undo the step */
    wuss_window_invalidate_visible(sc->base.window);
    return result_OK;

  case wuss_KEY_UP:   dir = sofa_SHAPE__LIMIT - 1; break;
  case wuss_KEY_DOWN: dir = 1;                     break;
  default:            return result_WUSS_KEY_UNCLAIMED;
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
  double      *angle;
  double       scale;
  double       spin;

  task = task_data;

  /* the shared proginfo singleton is a second window on this same
   * (autoclose) delegate while its dialogue is open, so closing the main
   * window alone doesn't necessarily empty task->base.windows immediately --
   * guard against the dangling window in the meantime */
  if (task->base.window == NULL)
    return result_OK;

  if ((task->flags & sofa_FLAG_SPINNING) == 0)
    return result_OK;

  angle = sofa_turning_angle(task);
  scale = speedmenu_scale(&task->speeds);
  spin  = SOFA_SPIN_PER_FRAME * scale;

  /* the odds follow the speed, so that slow spins still make headway */
  if ((task->flags & sofa_FLAG_REVERSALS) && task->reversing <= 0.0 &&
      rng_range(&task->rng, (int) (SOFA_REVERSE_ODDS / scale)) == 0)
  {
    task->reversing    = 1.0;
    task->reverse_from = *angle;
  }

  if (task->reversing > 0.0)
  {
    /* same duration as a linear run at the spin rate; the chosen curve shapes
     * it. The angle may go below zero and is not wrapped, so the ground made
     * up afterwards does not count as another turn */
    task->reversing = MAX(task->reversing - spin / SOFA_REVERSE_ANGLE, 0.0);
    *angle          = task->reverse_from -
                      SOFA_REVERSE_ANGLE * easing(task->easing, easing_IN_OUT,
                                                  1.0 - task->reversing);
  }
  else
  {
    *angle += spin;
    if (*angle > 2.0 * M_PI)
    {
      *angle -= 2.0 * M_PI;
      if ((task->flags & sofa_FLAG_CYCLING) &&
          ++task->turns >= SOFA_ROTATIONS_PER_MODEL)
      {
        task->turns = 0;
        task->shape = (task->shape + 1) % sofa_SHAPE__LIMIT;
        sofa_menu_update(task);
      }
    }
  }

  wuss_window_invalidate_visible(task->base.window);

  return result_OK;
}

static result_t sofa_menu_select(sofa_task_t *sc, const wuss_event_t *event)
{
  if (wuss_menu_select_is(event, &sc->base.menu, SOFA_MENU_PAUSE))
  {
    sc->flags ^= sofa_FLAG_SPINNING;
    sofa_menu_update(sc);
    return result_OK;
  }

  if (wuss_menu_select_is(event, &sc->view_menu, SOFA_VIEW_SOLID))
  {
    sc->flags    ^= sofa_FLAG_SOLID;
    sc->reversing = 0.0; /* the turning angle may have changed */
    sofa_menu_update(sc);
    wuss_window_invalidate_visible(sc->base.window);
    return result_OK;
  }

  if (wuss_menu_select_is(event, &sc->view_menu, SOFA_VIEW_MOVE_LIGHT))
  {
    /* the light stays where it was left when the model takes over again */
    sc->flags    ^= sofa_FLAG_MOVE_LIGHT;
    sc->reversing = 0.0;
    sofa_menu_update(sc);
    return result_OK;
  }

  if (wuss_menu_select_is(event, &sc->base.menu, SOFA_MENU_CYCLE))
  {
    sc->flags ^= sofa_FLAG_CYCLING;
    sc->turns  = 0; /* a re-enabled cycle gives the model its full turns */
    sofa_menu_update(sc);
    return result_OK;
  }

  if (wuss_menu_select_is(event, &sc->base.menu, SOFA_MENU_REVERSALS))
  {
    sc->flags ^= sofa_FLAG_REVERSALS;
    sofa_menu_update(sc);
    return result_OK;
  }

  if (speedmenu_selected(&sc->speeds, sc->base.menu_handle, event))
    return result_OK;

  if (event->data.menu_select.menu == &sc->easings.menu)
  {
    sc->easing = (easing_kind_t) event->data.menu_select.index;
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

  return taskapp_install(wuss, &desc);
}

#endif /* WUSS_APP */
