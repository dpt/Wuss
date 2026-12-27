/* wuss/tasks/fireworks/fireworks.c -- particle explosion task */

#ifdef WUSS_APP

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef FORTIFY
#include "fortify/fortify.h"
#endif

#include "base/utils.h"
#include "framebuf/colour.h"
#include "framebuf/screen.h"
#include "geom/box.h"
#include "geom/size.h"
#include "geom/stack.h"
#include "utils/rng.h"
#include "wuss/component/colourmenu.h"
#include "wuss/component/dialogue.h"
#include "wuss/icon-spec.h"
#include "wuss/menu.h"
#include "wuss/window.h"

#include "explosion.h" /* fetched from github.com/dpt/Explosion */

#include "../apps.h"
#include "../common/common.h"
#include "../common/speedmenu.h"
#include "../common/taskapp.h"

#define FIREWORKS_NSTYLES 4

/* the Strength dialogue's icons, in creation order (see
 * fireworks_strength_dialogue_create) */
enum
{
  FIREWORKS_STRENGTH_ICON_LABEL = 0,
  FIREWORKS_STRENGTH_ICON_SLIDER,
  FIREWORKS_STRENGTH_ICON_VALUE,

  FIREWORKS_STRENGTH_ICON_RANGE_LABEL,
  FIREWORKS_STRENGTH_ICON_RANGE_SLIDER,
  FIREWORKS_STRENGTH_ICON_RANGE_VALUE,

  FIREWORKS_STRENGTH_ICON_CANCEL,
  FIREWORKS_STRENGTH_ICON_APPLY,

  FIREWORKS_STRENGTH_NICONS
};

/* window task: the Explosion particle engine. SELECT bursts a random mix of
 * styles at the click; ADJUST bursts flecks. The pointer trails particles
 * while over the content. Menu > Add > Emitter adds a smoke emitter, at a
 * chosen intensity, where the menu was opened; Menu > Add > Attractor and
 * Menu > Add > Repeller open a shared Strength dialogue (a 1..100 slider,
 * Cancel/Apply) and add an attractor/repeller there too, at the applied
 * strength; Menu > Colours > Background picks the fill; Menu > Speed scales
 * simulated time (< and > step it); Menu > Gravity scales every style's pull; Menu > Walls bounces particles off the edges;
 * Menu > Markers shows rings round emitters (green),
 * repellers (red) and attractors (orange); Menu > Clear removes every
 * particle and emitter; Menu > Save opens a Save As dialogue (drag its
 * icon onto a Filer window, or Save with a full path already typed) that
 * writes the window's content out.
 * Space toggles pause, W toggles walls, M markers and C clears, once a click
 * has given the window the input focus. A fresh burst fires by itself whenever the
 * window falls quiet. */
typedef struct fireworks_task
{
  taskapp_instance_t  base;
  wuss_menu_item_t    menu_items[9]; /* per-instance, not a shared static */
  int                 paused; /* Menu > Pause; idle does nothing while set */
  speedmenu_t         speeds;
  int                 markers; /* Menu > Markers; rings on emitters etc. */
  wuss_menu_item_t    add_items[3]; /* Add > Emitter / Attractor / Repeller */
  wuss_menu_t         add_menu;
  wuss_menu_item_t    emitter_items[3]; /* one row per intensity */
  wuss_menu_t         emitter_menu;
  wuss_dialogue_t    *strength_dialogue; /* Add > Attractor/Repeller's shared
                                          * Strength dialogue; borrowed
                                          * window leaf, never closed here */
  wuss_slider_row_t   strength_row;
  wuss_slider_row_t   range_row; /* the force's sphere of influence, pixels */
  wuss_icon_t        *strength_icons[FIREWORKS_STRENGTH_NICONS];
  int                 strength_which; /* FIREWORKS_ADD_ATTRACTOR or
                                       * FIREWORKS_ADD_REPELLER: set from the
                                       * leaf's PRE_SHOW index, read by Apply */
  wuss_menu_item_t    gravity_items[5]; /* one row per strength */
  wuss_menu_t         gravity_menu;
  int                 gravity; /* index into fireworks_gravities */
  int                 menu_x, menu_y; /* where the menu was opened: an
                                       * emitter picked from it goes here */
  rng_t               rng;
  unsigned int        now_ms;   /* simulated clock, advanced per idle tick */
  particle_style_t    styles[FIREWORKS_NSTYLES];
  colour_t            bg;
  wuss_colourlist_t   colours; /* Menu > Colours, its one row Background */
  colour_t            palette[FIREWORKS_NSTYLES * PALETTE_SIZE];
  particle_system_t   ps;

  /* pointer trail: last seen position and velocity (pixels/second) */
  int                 pointer_in; /* moved over content since last exit */
  int                 mx, my;
  float               mvx, mvy;
  unsigned int        last_move_ms;
  unsigned int        last_emit_ms;

  /* valid only during redraw, for the engine's render callback */
  screen_t           *scr;
  int                 ox, oy;
  pixelfmt_any_t      pixels[FIREWORKS_NSTYLES * PALETTE_SIZE]; /* palette[] in scr's format */
}
fireworks_task_t;

#define FIREWORKS_WIDTH     480
#define FIREWORKS_HEIGHT    384

#define FIREWORKS_BURST (MAX_PARTICLES / 2) /* particles per click */

/* pointer trail, as Explosion's playground */
#define FIREWORKS_TRAIL_RATE    5.0f  /* particles per second */
#define FIREWORKS_TRAIL_MAX     10    /* cap per idle tick */
#define FIREWORKS_TRAIL_DAMPING 0.25f /* fraction of pointer velocity kept */

/* MENU click pops this menu; the item table and wuss_menu_t live
 * per-instance in fireworks_task_t, not as a file-scope static */
enum
{
  FIREWORKS_MENU_PAUSE,
  FIREWORKS_MENU_SPEED,
  FIREWORKS_MENU_SAVE,
  FIREWORKS_MENU_ADD,
  FIREWORKS_MENU_CLEAR,
  FIREWORKS_MENU_GRAVITY,
  FIREWORKS_MENU_WALLS,
  FIREWORKS_MENU_COLOURS,
  FIREWORKS_MENU_MARKERS
};

static const char *const fireworks_colour_names[] = { "Background" };

/* "Add" submenu rows */
enum
{
  FIREWORKS_ADD_EMITTER,
  FIREWORKS_ADD_ATTRACTOR,
  FIREWORKS_ADD_REPELLER
};

/* "Gravity" submenu rows: each scales every style's own gravity */
static const struct
{
  const char *name;
  float       scale;
}
fireworks_gravities[] =
{
  { "Off",       0.0f },
  { "Low",       0.5f },
  { "Normal",    1.0f },
  { "High",      2.0f },
  { "Reversed", -1.0f }
};

#define FIREWORKS_GRAVITY_NORMAL 2

/* "Add emitter" submenu rows; picking one adds an emitter at that intensity.
 * wuss never picks a row that has a submenu, so the intensity rows are
 * what add the emitter rather than the "Add emitter" row itself. */
static const struct
{
  const char *name;
  float       rate; /* particles per second */
}
fireworks_intensities[] =
{
  { "Low",     5.0f },
  { "Medium", 20.0f },
  { "High",   80.0f }
};

/* Add > Attractor/Repeller's shared Strength dialogue: a 1..100 slider,
 * scaled to a force strength (attractor: create_repeller with strength
 * negated -- same force, opposite sign) and a second slider for the range
 * (max_distance, in pixels) of its sphere of influence. */
#define FIREWORKS_STRENGTH_MIN         1
#define FIREWORKS_STRENGTH_MAX         100
#define FIREWORKS_STRENGTH_SCALE       1000.0f /* slider value -> strength */
#define FIREWORKS_STRENGTH_DEFAULT     20
#define FIREWORKS_RANGE_MIN            10
#define FIREWORKS_RANGE_MAX            200
#define FIREWORKS_RANGE_DEFAULT        100 /* pixels of influence */

#define FIREWORKS_EMITTER_RING         6 /* radius of an emitter's marker */

static result_t fireworks_strength_dialogue_create(fireworks_task_t *task);
static result_t fireworks_strength_fillout(void *opaque);
static result_t fireworks_strength_cancel(wuss_button_t button,
                                          void         *opaque);
static result_t fireworks_strength_apply_action(wuss_button_t button,
                                                void         *opaque);

/* styles, in the order fireworks_init_styles sets them up */
enum
{
  FIREWORKS_FIREY,
  FIREWORKS_SMOKEY,
  FIREWORKS_FLECK,
  FIREWORKS_PASTEL
};

/* ----------------------------------------------------------------------- */

/* a gradient colour stop; each ramp runs from stop 0.0 to stop 1.0 */
typedef struct
{
  unsigned char r, g, b;
  float         stop;
}
fireworks_stop_t;

static const fireworks_stop_t fireworks_firey[] =
{
  { 255, 255, 255, 0.0f }, /* white */
  { 255, 232,   8, 0.1f }, /* yellow */
  { 255, 206,   0, 0.2f }, /* yellow-orange */
  { 255, 154,   0, 0.5f }, /* orange */
  { 255,  90,   0, 0.6f }, /* red */
  {   0,   0, 127, 1.0f }  /* dark blue */
};

static const fireworks_stop_t fireworks_smokey[] =
{
  { 255, 154,   0, 0.0f }, /* orange */
  { 127, 127, 127, 0.4f }, /* mid grey */
  {  31,  31,  31, 0.9f }, /* dark grey */
  {   0,   0,   0, 1.0f }  /* black */
};

static const fireworks_stop_t fireworks_fleck[] =
{
  { 255, 255, 255, 0.0f }, /* white */
  { 255, 255,   0, 0.2f }, /* yellow */
  {   0, 255,   0, 0.3f }, /* green */
  {   0, 127,   0, 0.5f }, /* dark green */
  {   0,   0, 127, 0.9f }, /* dark blue */
  {   0,   0,   0, 1.0f }  /* black */
};

static const fireworks_stop_t fireworks_pastel[] =
{
  { 251, 243, 185, 0.0f }, /* lemon */
  { 255, 220, 204, 0.3f }, /* peach */
  { 253, 183, 234, 0.7f }, /* pink */
  { 183, 177, 242, 1.0f }  /* mauve */
};

/* fill palette[0..PALETTE_SIZE) by sampling the stops evenly */
static void fireworks_ramp(const fireworks_stop_t *stops, colour_t *palette)
{
  int                     i;
  float                   t;
  const fireworks_stop_t *a, *b;
  float                   u;

  for (i = 0; i < PALETTE_SIZE; i++)
  {
    t = (float) i / (PALETTE_SIZE - 1);

    for (a = stops; t > a[1].stop; a++)
      ;
    b = a + 1;
    u = (t - a->stop) / (b->stop - a->stop);

    palette[i] = colour_rgb((unsigned int) (a->r + (b->r - a->r) * u),
                            (unsigned int) (a->g + (b->g - a->g) * u),
                            (unsigned int) (a->b + (b->b - a->b) * u));
  }
}

/* the same style set as Explosion's own playground */
static void fireworks_init_styles(particle_style_t *styles)
{
  float frame_ms;

  frame_ms = 1000.0f / PHYSICS_FPS;

  set_default_style(&styles[FIREWORKS_FIREY], frame_ms);
  styles[FIREWORKS_FIREY].probability    = 90;
  styles[FIREWORKS_FIREY].palette_index  = FIREWORKS_FIREY;
  styles[FIREWORKS_FIREY].emit_angle     = 270.0f;
  styles[FIREWORKS_FIREY].emit_range     = 90.0f;

  set_default_style(&styles[FIREWORKS_SMOKEY], frame_ms);
  styles[FIREWORKS_SMOKEY].probability   = 8;
  styles[FIREWORKS_SMOKEY].palette_index = FIREWORKS_SMOKEY;
  styles[FIREWORKS_SMOKEY].emit_angle    = 270.0f;
  styles[FIREWORKS_SMOKEY].emit_range    = 90.0f;
  styles[FIREWORKS_SMOKEY].min_life     *= 4;
  styles[FIREWORKS_SMOKEY].max_life     *= 4;
  styles[FIREWORKS_SMOKEY].vel_scale     = 0.1f;
  styles[FIREWORKS_SMOKEY].emit_speed    = 10;
  styles[FIREWORKS_SMOKEY].min_size      = 1;
  styles[FIREWORKS_SMOKEY].max_size      = 2;
  styles[FIREWORKS_SMOKEY].gravity      /= -100.0f;

  set_default_style(&styles[FIREWORKS_FLECK], frame_ms);
  styles[FIREWORKS_FLECK].probability    = 2;
  styles[FIREWORKS_FLECK].palette_index  = FIREWORKS_FLECK;
  styles[FIREWORKS_FLECK].emit_speed     = 200;

  set_default_style(&styles[FIREWORKS_PASTEL], frame_ms);
  styles[FIREWORKS_PASTEL].probability   = 0;
  styles[FIREWORKS_PASTEL].palette_index = FIREWORKS_PASTEL;
  styles[FIREWORKS_PASTEL].min_life     /= 2;
  styles[FIREWORKS_PASTEL].max_life     /= 2;
  styles[FIREWORKS_PASTEL].emit_speed    = 25;
  styles[FIREWORKS_PASTEL].gravity      /= 2.0f;
}

/* ----------------------------------------------------------------------- */

/* engine callbacks */

static unsigned int fireworks_rand(int nbits, void *opaque)
{
  fireworks_task_t *pt;

  pt = opaque;

  return rng_bits(&pt->rng, nbits);
}

static unsigned int fireworks_time(void *opaque)
{
  fireworks_task_t *pt;

  pt = opaque;

  return pt->now_ms;
}

/* a filled square centred on (x,y), as Explosion's playground draws it */
static void fireworks_render(int   x,
                             int   y,
                             int   size,
                             int   palette_index,
                             void *opaque)
{
  fireworks_task_t *pt;

  pt = opaque;

  screen_fill_rect_value(pt->scr,
                         pt->ox + x - size / 2,
                         pt->oy + y - size / 2,
                         SIZE2D(size, size),
                         pt->pixels[palette_index]);
}

/* ----------------------------------------------------------------------- */

static result_t fireworks_init(fireworks_task_t *task)
{
  result_t  rc;
  wuss_t   *wuss;
  int       i;
  colour_t *fields[1];

  wuss     = task->base.wuss;
  task->bg = colour_rgb(0x00, 0x00, 0x00);
  rng_seed(&task->rng, (uint32_t) rand());

  fireworks_ramp(fireworks_firey,  &task->palette[PALETTE_SIZE * FIREWORKS_FIREY]);
  fireworks_ramp(fireworks_smokey, &task->palette[PALETTE_SIZE * FIREWORKS_SMOKEY]);
  fireworks_ramp(fireworks_fleck,  &task->palette[PALETTE_SIZE * FIREWORKS_FLECK]);
  fireworks_ramp(fireworks_pastel, &task->palette[PALETTE_SIZE * FIREWORKS_PASTEL]);

  fireworks_init_styles(task->styles);
  init_particle_system(&task->ps,
                       0,
                       task->styles,
                       FIREWORKS_NSTYLES,
                       0.2f,
                       fireworks_rand,
                       fireworks_time,
                       fireworks_render,
                       task);
  task->ps.width  = FIREWORKS_WIDTH;
  task->ps.height = FIREWORKS_HEIGHT;

  WUSS_MENU_ITEM_SHORTCUT(task->menu_items, FIREWORKS_MENU_PAUSE, "Pause",
                          wuss_MENU_ITEM_NONE, "SPACE");

  task->speeds.rate = SPEEDMENU_NORMAL;
  speedmenu_init(&task->speeds, task->menu_items, FIREWORKS_MENU_SPEED);

  taskapp_save_row(&task->base, task->menu_items, FIREWORKS_MENU_SAVE,
                   wuss_MENU_ITEM_NONE);

  fields[0] = &task->bg;
  rc = wuss_colourlist_init(&task->colours, wuss, NELEMS(fields), fields,
                            fireworks_colour_names);
  if (rc != result_OK)
    return rc;

  for (i = 0; i < NELEMS(task->emitter_items); i++)
    WUSS_MENU_ITEM(task->emitter_items, i, fireworks_intensities[i].name,
                   wuss_MENU_ITEM_NONE);

  WUSS_MENU_TITLE(task->emitter_menu, "Intensity", task->emitter_items,
                 NELEMS(task->emitter_items));

  WUSS_MENU_ITEM_MENU(task->add_items, FIREWORKS_ADD_EMITTER, "Emitter",
                      wuss_MENU_ITEM_NONE, &task->emitter_menu);
  WUSS_MENU_ITEM(task->add_items, FIREWORKS_ADD_ATTRACTOR, "Attractor",
                wuss_MENU_ITEM_BORROWED_SUBMENU | wuss_MENU_ITEM_PRE_OPEN);
  WUSS_MENU_ITEM(task->add_items, FIREWORKS_ADD_REPELLER, "Repeller",
                wuss_MENU_ITEM_BORROWED_SUBMENU | wuss_MENU_ITEM_PRE_OPEN);

  WUSS_MENU_TITLE(task->add_menu, "Add", task->add_items,
                 NELEMS(task->add_items));

  WUSS_MENU_ITEM_MENU(task->menu_items, FIREWORKS_MENU_ADD, "Add",
                      wuss_MENU_ITEM_DASHED, &task->add_menu);

  WUSS_MENU_ITEM_SHORTCUT(task->menu_items, FIREWORKS_MENU_CLEAR, "Clear",
                          wuss_MENU_ITEM_NONE, "C");

  task->gravity = FIREWORKS_GRAVITY_NORMAL;
  for (i = 0; i < NELEMS(task->gravity_items); i++)
    WUSS_MENU_ITEM(task->gravity_items, i, fireworks_gravities[i].name,
                   wuss_MENU_ITEM_NONE);

  WUSS_MENU_TITLE(task->gravity_menu, "Gravity", task->gravity_items,
                 NELEMS(task->gravity_items));

  WUSS_MENU_ITEM_MENU(task->menu_items, FIREWORKS_MENU_GRAVITY, "Gravity",
                      wuss_MENU_ITEM_DASHED, &task->gravity_menu);

  WUSS_MENU_ITEM_SHORTCUT(task->menu_items, FIREWORKS_MENU_WALLS, "Walls",
                          wuss_MENU_ITEM_NONE, "W");

  WUSS_MENU_ITEM_MENU(task->menu_items, FIREWORKS_MENU_COLOURS, "Colours",
                      wuss_MENU_ITEM_NONE, &task->colours.menu);

  task->markers = 1;
  WUSS_MENU_ITEM_SHORTCUT(task->menu_items, FIREWORKS_MENU_MARKERS, "Markers",
                          wuss_MENU_ITEM_NONE, "M");

  WUSS_MENU_TITLE(task->base.menu, "Fireworks", task->menu_items,
                 NELEMS(task->menu_items));

  rc = fireworks_strength_dialogue_create(task);
  if (rc != result_OK)
    return rc;

  task->add_items[FIREWORKS_ADD_ATTRACTOR].window =
    wuss_dialogue_window(task->strength_dialogue);
  task->add_items[FIREWORKS_ADD_REPELLER].window =
    wuss_dialogue_window(task->strength_dialogue);

  return result_OK;
}

/* stack items for the Strength dialogue's layout: label/slider/value-echo
 * rows above a Cancel/Apply button row. Labels and values are size-grouped;
 * sizes are patched from the font in fireworks_strength_solve. A spacer in
 * the label group puts the buttons under the sliders. */
enum
{
  PST_ROOT,

  PST_ROW,
  PST_LABL,
  PST_SLDR,
  PST_VAL,

  PST_ROW2,
  PST_LABL2,
  PST_SLDR2,
  PST_VAL2,

  PST_BTNS,
  PST_BSPC,
  PST_BBOX,
  PST_CNCL,
  PST_APLY,

  FIREWORKS_STRENGTH_STACK__LIMIT
};

#define PST_G_LABEL      1 /* size groups, see stack_item_t::group */
#define PST_G_VALUE      2
#define PST_SLIDER_MIN_W (64)

static const stack_item_t g_fireworks_strength_stack[FIREWORKS_STRENGTH_STACK__LIMIT] =
{
  [PST_ROOT] = { .kind = stack_KIND_VBOX, .parent = -1,
               .gap = wuss_STD_GAP, .pad = wuss_STD_INSETS },

  [PST_ROW]  = STACK_HBOX(PST_ROOT, 0, wuss_STD_GAP, stack_ALIGN_START),
  [PST_LABL] = STACK_LEAF_GROUP(PST_ROW, 0, 0, stack_ALIGN_CENTRE, PST_G_LABEL),
  [PST_SLDR] = STACK_LEAF_EX(PST_ROW, 0, 0, stack_ALIGN_CENTRE, 1, PST_SLIDER_MIN_W, 0),
  [PST_VAL]  = STACK_LEAF_GROUP(PST_ROW, 0, 0, stack_ALIGN_CENTRE, PST_G_VALUE),

  [PST_ROW2]  = STACK_HBOX(PST_ROOT, 0, wuss_STD_GAP, stack_ALIGN_START),
  [PST_LABL2] = STACK_LEAF_GROUP(PST_ROW2, 0, 0, stack_ALIGN_CENTRE, PST_G_LABEL),
  [PST_SLDR2] = STACK_LEAF_EX(PST_ROW2, 0, 0, stack_ALIGN_CENTRE, 1, PST_SLIDER_MIN_W, 0),
  [PST_VAL2]  = STACK_LEAF_GROUP(PST_ROW2, 0, 0, stack_ALIGN_CENTRE, PST_G_VALUE),

  [PST_BTNS] = STACK_HBOX(PST_ROOT, 0, wuss_STD_GAP, stack_ALIGN_START),
  [PST_BSPC] = STACK_SPACER_GROUP(PST_BTNS, 0, PST_G_LABEL),
  [PST_BBOX] = { .kind = stack_KIND_HBOX, .parent = PST_BTNS,
               .gap = wuss_STD_GAP, .flex = 1 },
  [PST_CNCL] = STACK_LEAF_EX(PST_BBOX, 0, 0, stack_ALIGN_CENTRE, 1, 0, 0),
  [PST_APLY] = STACK_LEAF_EX(PST_BBOX, 0, 0, stack_ALIGN_CENTRE, 1, 0, 0),
};

/* the stack item laying out each of the Strength dialogue's icons */
static const int g_fireworks_strength_item[FIREWORKS_STRENGTH_NICONS] =
{
  PST_LABL, PST_SLDR, PST_VAL, PST_LABL2, PST_SLDR2, PST_VAL2, PST_CNCL,
  PST_APLY
};

/* lay the Strength dialogue out for the current desktop font */
static result_t fireworks_strength_solve(fireworks_task_t *task,
                                         size2d_t         *size,
                                         box_t             boxes[FIREWORKS_STRENGTH_STACK__LIMIT])
{
  result_t     rc;
  stack_item_t items[FIREWORKS_STRENGTH_STACK__LIMIT];
  wuss_t      *wuss;
  int          label_h;
  int          slider_h;
  int          button_h;
  int          button_w;
  box_t        root;

  memcpy(items, g_fireworks_strength_stack, sizeof(items));

  wuss     = task->base.wuss;
  label_h  = wuss_std_height(wuss, wuss_STD_LABEL);
  slider_h = wuss_std_height(wuss, wuss_STD_SLIDER);
  button_h = wuss_std_height(wuss, wuss_STD_SECONDARY_BUTTON);

  items[PST_ROW].axis_size    = slider_h;
  items[PST_ROW2].axis_size   = slider_h;
  items[PST_SLDR].cross_size  = slider_h;
  items[PST_SLDR2].cross_size = slider_h;
  items[PST_LABL].cross_size  = label_h;
  items[PST_LABL2].cross_size = label_h;
  items[PST_VAL].cross_size   = label_h;
  items[PST_VAL2].cross_size  = label_h;
  items[PST_BTNS].axis_size   = button_h;
  items[PST_CNCL].cross_size  = button_h;
  items[PST_APLY].cross_size  = button_h;

  /* each label/value's natural width; the size groups widen the rest to match */
  items[PST_LABL].axis_size  = task_text_width(wuss, "Strength");
  items[PST_LABL2].axis_size = task_text_width(wuss, "Range");
  items[PST_VAL].axis_size   =
    wuss_slider_row_value_width(wuss, NULL, FIREWORKS_STRENGTH_MIN,
                                FIREWORKS_STRENGTH_MAX);
  items[PST_VAL2].axis_size  =
    wuss_slider_row_value_width(wuss, NULL, FIREWORKS_RANGE_MIN,
                                FIREWORKS_RANGE_MAX);

  /* the buttons share the widest label's width */
  button_w = task_button_width(wuss, "Cancel",
                               wuss_STD_SECONDARY_BUTTON_BORDER);
  items[PST_CNCL].min = button_w;
  items[PST_APLY].min = button_w;

  rc = stack_smallest(items, NELEMS(items), size);
  if (rc != result_OK)
    return rc;

  root = (box_t) BOX_POS_SIZE(0, 0, size->w, size->h);
  return stack_solve(items, NELEMS(items), &root, boxes);
}

static result_t fireworks_strength_relayout(fireworks_task_t *task)
{
  result_t       rc;
  size2d_t       size;
  box_t          boxes[FIREWORKS_STRENGTH_STACK__LIMIT];
  wuss_window_t *window;
  int            i;

  rc = fireworks_strength_solve(task, &size, boxes);
  if (rc != result_OK)
    return rc;

  window = wuss_dialogue_window(task->strength_dialogue);

  rc = task_fit_window(window, size);
  if (rc != result_OK)
    return rc;

  for (i = 0; i < FIREWORKS_STRENGTH_NICONS; i++)
    wuss_icon_set_bbox(window, task->strength_icons[i],
                       &boxes[g_fireworks_strength_item[i]]);

  return result_OK;
}

/* Build the Strength dialogue once: a label, a slider 1..100, a label
 * echoing its current value, and Cancel/Apply buttons, positioned by
 * stack_solve. Created hidden -- wuss shows and hides it itself, as a
 * borrowed window shared by both the Attractor and Repeller menu leaves
 * (see task->add_items[FIREWORKS_ADD_ATTRACTOR/REPELLER].window), so it
 * must outlive the open menu chain and is never closed here, only
 * hidden. */
static result_t fireworks_strength_dialogue_create(fireworks_task_t *task)
{
  result_t         rc;
  box_t            boxes[FIREWORKS_STRENGTH_STACK__LIMIT];
  size2d_t         min_sz;
  wuss_icon_spec_t specs[FIREWORKS_STRENGTH_NICONS];
  char             value_buf[WUSS_SLIDER_ROW_BUF];
  char             range_buf[WUSS_SLIDER_ROW_BUF];
  wuss_icon_t    **made;

  rc = fireworks_strength_solve(task, &min_sz, boxes);
  if (rc != result_OK)
    return rc;

  rc = wuss_dialogue_create(task->base.delegate, min_sz, "Strength",
                            fireworks_strength_fillout, task,
                            &task->strength_dialogue);
  if (rc != result_OK)
    return rc;

  wuss_dialogue_set_focusable(task->strength_dialogue, 0); /* no writables */

  wuss_icon_spec_label(&specs[FIREWORKS_STRENGTH_ICON_LABEL], boxes[PST_LABL],
                       "Strength", wuss_ICON_FLAGS_JUSTIFY_RIGHT);
  wuss_icon_spec_slider_row(&specs[FIREWORKS_STRENGTH_ICON_SLIDER],
                            &specs[FIREWORKS_STRENGTH_ICON_VALUE],
                            boxes[PST_SLDR], boxes[PST_VAL],
                            wuss_SLIDER_HORIZONTAL,
                            FIREWORKS_STRENGTH_MIN, FIREWORKS_STRENGTH_MAX,
                            FIREWORKS_STRENGTH_DEFAULT, NULL, 0,
                            value_buf, sizeof(value_buf));

  wuss_icon_spec_label(&specs[FIREWORKS_STRENGTH_ICON_RANGE_LABEL],
                       boxes[PST_LABL2], "Range",
                       wuss_ICON_FLAGS_JUSTIFY_RIGHT);
  wuss_icon_spec_slider_row(&specs[FIREWORKS_STRENGTH_ICON_RANGE_SLIDER],
                            &specs[FIREWORKS_STRENGTH_ICON_RANGE_VALUE],
                            boxes[PST_SLDR2], boxes[PST_VAL2],
                            wuss_SLIDER_HORIZONTAL,
                            FIREWORKS_RANGE_MIN, FIREWORKS_RANGE_MAX,
                            FIREWORKS_RANGE_DEFAULT, NULL, 0,
                            range_buf, sizeof(range_buf));

  wuss_icon_spec_action(&specs[FIREWORKS_STRENGTH_ICON_CANCEL], boxes[PST_CNCL], "Cancel", 0);
  wuss_icon_spec_action(&specs[FIREWORKS_STRENGTH_ICON_APPLY], boxes[PST_APLY], "Apply", 0);

  made = task->strength_icons;
  rc   = wuss_icon_create_array(wuss_dialogue_window(task->strength_dialogue),
                                specs, FIREWORKS_STRENGTH_NICONS, made);
  if (rc != result_OK)
    goto exit;

  wuss_slider_row_bind(&task->strength_row,
                       made[FIREWORKS_STRENGTH_ICON_SLIDER],
                       made[FIREWORKS_STRENGTH_ICON_VALUE], NULL,
                       FIREWORKS_STRENGTH_MIN, FIREWORKS_STRENGTH_MAX, 0);
  wuss_slider_row_bind(&task->range_row,
                       made[FIREWORKS_STRENGTH_ICON_RANGE_SLIDER],
                       made[FIREWORKS_STRENGTH_ICON_RANGE_VALUE], NULL,
                       FIREWORKS_RANGE_MIN, FIREWORKS_RANGE_MAX, 0);

  {
    wuss_dialogue_action_t actions[2];

    actions[0].icon = made[FIREWORKS_STRENGTH_ICON_CANCEL];
    actions[0].fn   = fireworks_strength_cancel;
    actions[1].icon = made[FIREWORKS_STRENGTH_ICON_APPLY];
    actions[1].fn   = fireworks_strength_apply_action;

    rc = wuss_dialogue_set_actions(task->strength_dialogue, actions,
                                   NELEMS(actions));
    if (rc != result_OK)
      goto exit;
  }

  return result_OK;


exit:
  wuss_dialogue_destroy(task->strength_dialogue); /* not yet a menu leaf: safe to close */
  task->strength_dialogue = NULL;
  return rc;
}

/* Dialogue fillout callback: reset the slider and its echo label to
 * FIREWORKS_STRENGTH_DEFAULT. Called by wuss_dialogue_handle_pre_show on
 * every reveal, and directly by fireworks_strength_cancel to reset the
 * dialogue on an ADJUST-Cancel click. */
static result_t fireworks_strength_fillout(void *opaque)
{
  result_t          rc;
  fireworks_task_t *task;

  task = opaque;

  rc = wuss_slider_row_set(wuss_dialogue_window(task->strength_dialogue),
                           &task->strength_row, FIREWORKS_STRENGTH_DEFAULT);
  if (rc != result_OK)
    return rc;

  return wuss_slider_row_set(wuss_dialogue_window(task->strength_dialogue),
                             &task->range_row, FIREWORKS_RANGE_DEFAULT);
}

/* Adds the attractor/repeller at the slider's current value, scaled to a
 * force strength and negated for an attractor, shared by a SELECT and an
 * ADJUST click on Apply. */
static void fireworks_strength_apply(fireworks_task_t *task)
{
  float strength;

  strength = wuss_icon_get_value(task->strength_row.slider) *
            FIREWORKS_STRENGTH_SCALE / FIREWORKS_STRENGTH_MAX;
  if (task->strength_which == FIREWORKS_ADD_ATTRACTOR)
    strength = -strength;

  create_repeller(&task->ps, task->menu_x, task->menu_y, strength,
                  (float) wuss_icon_get_value(task->range_row.slider));
}

/* Dialogue action callback for Cancel, split by button per the RISC OS
 * "ADJUST doesn't dismiss" convention: SELECT dismisses the menu chain;
 * ADJUST resets the dialogue to the default strength instead. */
static result_t fireworks_strength_cancel(wuss_button_t button, void *opaque)
{
  fireworks_task_t *task;

  task = opaque;

  if (button & wuss_BUTTON_SELECT)
  {
    wuss_menu_close(task->base.menu_handle);
    task->base.menu_handle = NULL;
    return result_OK;
  }
  if (button & wuss_BUTTON_ADJUST)
    return fireworks_strength_fillout(task);
  return result_OK;
}

/* Dialogue action callback for Apply: SELECT applies and dismisses; ADJUST
 * applies but leaves the dialogue open. */
static result_t fireworks_strength_apply_action(wuss_button_t button,
                                                void         *opaque)
{
  fireworks_task_t *task;

  task = opaque;

  if (button & wuss_BUTTON_SELECT)
  {
    wuss_menu_close(task->base.menu_handle);
    task->base.menu_handle = NULL;
    fireworks_strength_apply(task);
    return result_OK;
  }
  if (button & wuss_BUTTON_ADJUST)
    fireworks_strength_apply(task);
  return result_OK;
}

/* wuss_EVENT_ICON on the Strength dialogue: slider drag updates the echo
 * label live on DOWN/MOVE, handled here directly; a Cancel/Apply click (UP
 * only) is dispatched through the dialogue's action table. */
static result_t fireworks_strength_dialogue_icon(fireworks_task_t   *task,
                                                 const wuss_event_t *event)
{
  result_t rc;

  if (wuss_slider_row_event(wuss_dialogue_window(task->strength_dialogue),
                            &task->strength_row, event, NULL))
    return result_OK;

  if (wuss_slider_row_event(wuss_dialogue_window(task->strength_dialogue),
                            &task->range_row, event, NULL))
    return result_OK;

  if (wuss_dialogue_handle_icon(task->strength_dialogue, event, &rc))
    return rc;

  return result_OK;
}

static result_t fireworks_redraw(const wuss_event_t *event, void *task_data)
{
  fireworks_task_t *pt;
  const box_t      *content, *bounds;
  int               i;

  pt = task_data;

  content = event->data.redraw.content;
  bounds  = event->data.redraw.bounds;

  pt->scr = event->data.redraw.scr;
  pt->ox  = bounds->x0 - event->data.redraw.scroll.x;
  pt->oy  = bounds->y0 - event->data.redraw.scroll.y;

  /* resolve the palette once per redraw rather than once per particle; the
   * screen's own palette can change between redraws */
  for (i = 0; i < (int) NELEMS(pt->pixels); i++)
    pt->pixels[i] = screen_colour_to_pixel(pt->scr, pt->palette[i]);

  screen_fill_rect(pt->scr, content->x0, content->y0, box_size(content),
                   pt->bg);

  render_particles(&pt->ps);

  /* green ring round each emitter, red round each repeller and orange round
   * each attractor (a repeller of negative strength), the latter two at
   * their range of influence */
  for (i = 0; pt->markers && i < MAX_EMITTERS; i++)
  {
    if (pt->ps.emitters[i].active)
      screen_draw_circle(pt->scr,
                         pt->ox + (int) pt->ps.emitters[i].x,
                         pt->oy + (int) pt->ps.emitters[i].y,
                         FIREWORKS_EMITTER_RING,
                         colour_rgb(0x00, 0xFF, 0x00));

    if (pt->ps.repellers[i].active)
      screen_draw_circle(pt->scr,
                         pt->ox + (int) pt->ps.repellers[i].x,
                         pt->oy + (int) pt->ps.repellers[i].y,
                         (int) pt->ps.repellers[i].max_distance,
                         pt->ps.repellers[i].strength < 0.0f ?
                           colour_rgb(0xFF, 0x99, 0x00) :
                           colour_rgb(0xFF, 0x00, 0x00));
  }

  pt->scr = NULL;

  return result_OK;
}

/* note the pointer's position and velocity for fireworks_trail */
static void fireworks_track(fireworks_task_t *pt, int x, int y)
{
  float dt;

  dt = (pt->now_ms - pt->last_move_ms) / 1000.0f;
  if (pt->pointer_in && dt > 0.0f)
  {
    pt->mvx = (x - pt->mx) / dt;
    pt->mvy = (y - pt->my) / dt;
  }
  else if (!pt->pointer_in)
  {
    /* first move since entering: no velocity yet, and no backlog of trail
     * particles owed for the time spent outside */
    pt->mvx          = 0.0f;
    pt->mvy          = 0.0f;
    pt->last_emit_ms = pt->now_ms;
    pt->pointer_in   = 1;
  }

  pt->mx           = x;
  pt->my           = y;
  pt->last_move_ms = pt->now_ms;
}

/* emit the pointer trail, carrying some of the pointer's velocity */
static void fireworks_trail(fireworks_task_t *pt)
{
  float emit_dt;
  int   n;

  if (!pt->pointer_in)
    return;

  emit_dt = (pt->now_ms - pt->last_emit_ms) / 1000.0f;
  n       = CLAMP((int) (emit_dt * FIREWORKS_TRAIL_RATE), 0,
                  FIREWORKS_TRAIL_MAX);
  if (n == 0)
    return;

  while (n-- > 0)
    create_particle(&pt->ps, FIREWORKS_PASTEL, pt->mx, pt->my,
                    pt->mvx * FIREWORKS_TRAIL_DAMPING,
                    pt->mvy * FIREWORKS_TRAIL_DAMPING);
  pt->last_emit_ms = pt->now_ms;
}

static result_t fireworks_mouse(wuss_mouse_action_t action,
                                int                 x,
                                int                 y,
                                wuss_button_t       button,
                                void               *task_data)
{
  fireworks_task_t *pt;

  pt = task_data;

  /* x,y arrive in virtual content space, as the particles are held */
  if (action == wuss_MOUSE_MOVE)
  {
    fireworks_track(pt, x, y);
    return result_OK;
  }

  if (action != wuss_MOUSE_DOWN)
    return result_OK;

  if (button & wuss_BUTTON_MENU)
  {
    pt->menu_x = x;
    pt->menu_y = y;

    wuss_menu_tick_item(&pt->base.menu, FIREWORKS_MENU_PAUSE, pt->paused);
    speedmenu_set(&pt->speeds, pt->base.menu_handle, pt->speeds.rate);
    wuss_menu_tick_exclusive(&pt->gravity_menu, pt->gravity);
    wuss_menu_tick_item(&pt->base.menu, FIREWORKS_MENU_WALLS,
                        !!(pt->ps.flags & PARTICLE_FLAG_WALLS));
    wuss_menu_tick_item(&pt->base.menu, FIREWORKS_MENU_MARKERS, pt->markers);

    return wuss_menu_open_at_pointer(pt->base.delegate, &pt->base.menu,
                                     &pt->base.menu_handle);
  }

  if (button & wuss_BUTTON_SELECT)
    create_explosion(&pt->ps, -1, x, y, 0.0f, 0.0f, FIREWORKS_BURST);
  else if (button & wuss_BUTTON_ADJUST)
    create_explosion(&pt->ps, FIREWORKS_FLECK, x, y, 0.0f, 0.0f,
                     FIREWORKS_BURST);

  return result_OK;
}

/* a Background pick sets the fill; a "Speed" pick sets the rate; a "Gravity"
 * pick sets the strength; an
 * "Add > Emitter" pick adds a steady smoke emitter, as Explosion's
 * playground sets up, at the menu's opening point; "Add > Repeller" and
 * "Add > Attractor" instead hover-open the shared Strength dialogue (see
 * fireworks_strength_apply_action), which adds a repeller there at the
 * applied strength, negated for an attractor */
/* A "Gravity" pick: rebuild the styles from scratch, then scale each one's
 * own gravity, so strengths never compound. Particles already in flight pick
 * up the change on the next physics step, as the engine reads gravity from
 * the style each step. */
static void fireworks_set_gravity(fireworks_task_t   *pt,
                                  const wuss_event_t *event)
{
  int i;

  pt->gravity = event->data.menu_select.index;

  fireworks_init_styles(pt->styles);
  for (i = 0; i < FIREWORKS_NSTYLES; i++)
    pt->styles[i].gravity *= fireworks_gravities[pt->gravity].scale;

  wuss_menu_tick_exclusive_live(pt->base.menu_handle, &pt->gravity_menu,
                                pt->gravity);
}

static result_t fireworks_menu_select(fireworks_task_t   *pt,
                                      const wuss_event_t *event)
{
  int index;

  if (wuss_colourlist_selected(&pt->colours, pt->base.wuss, event))
    return result_OK; /* the next idle tick repaints */

  if (speedmenu_selected(&pt->speeds, pt->base.menu_handle, event))
    return result_OK;

  if (event->data.menu_select.menu == &pt->gravity_menu)
  {
    fireworks_set_gravity(pt, event);
    return result_OK;
  }

  if (event->data.menu_select.menu != &pt->emitter_menu)
    return result_OK;

  index = event->data.menu_select.index;
  if (index < 0 || index >= NELEMS(fireworks_intensities))
    return result_OK;

  create_emitter(&pt->ps, pt->menu_x, pt->menu_y,
                 fireworks_intensities[index].rate,
                 0.5f, /* jitter */
                 0.0f, /* clump: none */
                 FIREWORKS_SMOKEY,
                 0); /* lifetime: forever */

  return result_OK;
}

/* advance the simulation by scale (at most 1.0) of a physics frame. The engine
 * pushes with its repellers' full strength on every update, however short, so
 * weaken them to match for the duration */
static void fireworks_step(fireworks_task_t *pt, float scale)
{
  int i;

  for (i = 0; i < pt->ps.repeller_count; i++)
    pt->ps.repellers[i].strength *= scale;

  pt->now_ms += (unsigned int) (1000 / PHYSICS_FPS * scale);
  update_particles(&pt->ps, scale / PHYSICS_FPS);

  for (i = 0; i < pt->ps.repeller_count; i++)
    pt->ps.repellers[i].strength /= scale;
}

static result_t fireworks_idle(void *task_data)
{
  fireworks_task_t *pt;
  double            scale;
  int               nsteps;
  int               i;

  pt = task_data;

  /* the proginfo dialogue is a second window on this same (autoclose)
   * delegate, so closing the main window alone never empties task->windows
   * and the task lingers until the dialogue closes too -- guard against the
   * dangling window in the meantime */
  if (pt->base.window == NULL)
    return result_OK;

  if (pt->paused)
    return result_OK;

  /* ps.width/height stay the fixed FIREWORKS_WIDTH/HEIGHT doc size set in
   * fireworks_create -- the window's own content box is only the current
   * (possibly scrolled/resized) viewport onto that doc, not the simulation
   * bounds particles die against. */

  /* ponytail: a fixed amount of physics per idle tick, so speed follows the
   * frame rate; feed a real clock's delta here if that ever matters. Fast
   * rates take several whole steps, not one long one, so that particles
   * follow the same paths */
  scale  = speedmenu_scale(&pt->speeds);
  nsteps = MAX((int) scale, 1);
  for (i = 0; i < nsteps; i++)
    fireworks_step(pt, (float) (scale / nsteps));
  fireworks_trail(pt);

  if (!is_active(&pt->ps) && pt->ps.width > 0 && pt->ps.height > 0)
    create_explosion(&pt->ps, -1,
                     (int) (fireworks_rand(16, pt) % pt->ps.width),
                     (int) (fireworks_rand(16, pt) % pt->ps.height),
                     0.0f, 0.0f, FIREWORKS_BURST);

  wuss_window_invalidate_visible(pt->base.window);

  return result_OK;
}

/* The "Pause" and "Walls" rows: Pause stops or restarts the idle animation;
 * Walls flips the engine's own flag, which takes effect on the next physics
 * step. An ADJUST pick keeps the menu open, so retick the
 * live row; a SELECT pick has already closed it. */
static result_t fireworks_toggle(fireworks_task_t   *pt,
                                 const wuss_event_t *event)
{
  int index;
  int ticked;

  index = event->data.menu_select.index;

  switch (index)
  {
  case FIREWORKS_MENU_PAUSE:
    pt->paused = !pt->paused;
    ticked = pt->paused;
    break;

  case FIREWORKS_MENU_WALLS:
    pt->ps.flags ^= PARTICLE_FLAG_WALLS;
    ticked = !!(pt->ps.flags & PARTICLE_FLAG_WALLS);
    break;

  case FIREWORKS_MENU_MARKERS:
    pt->markers = !pt->markers;
    ticked = pt->markers;
    wuss_window_invalidate_visible(pt->base.window); /* repaint if paused */
    break;

  default:
    return result_OK;
  }

  wuss_menu_tick_item_live(pt->base.menu_handle, &pt->base.menu, index, ticked);

  return result_OK;
}

/* drops every particle and emitter; repaint in case we're paused */
static void fireworks_clear(fireworks_task_t *pt)
{
  reset_particle_system(&pt->ps);
  wuss_window_invalidate_visible(pt->base.window);
}

static result_t fireworks_handle(wuss_window_t      *window,
                                 const wuss_event_t *event,
                                 void               *task_data)
{
  fireworks_task_t *pt;

  pt = task_data;

  switch (event->kind)
  {
  case wuss_EVENT_REDRAW:
    return fireworks_redraw(event, task_data);

  case wuss_EVENT_MOUSE:
    return fireworks_mouse(event->data.mouse.action,
                           event->data.mouse.point.x,
                           event->data.mouse.point.y,
                           event->data.mouse.button, task_data);

  case wuss_EVENT_IDLE:
    return fireworks_idle(task_data);

  case wuss_EVENT_POINTER_EXIT:
    if (window == pt->base.window)
      pt->pointer_in = 0;
    return result_OK;

  case wuss_EVENT_KEY:
  {
    result_t rc;

    if (!task_key_is_plain(pt->base.delegate, &pt->base.menu, event, &rc))
      return rc;

    if (speedmenu_key(&pt->speeds, pt->base.menu_handle, event->data.key.code))
      return result_OK;

    return result_WUSS_KEY_UNCLAIMED;
  }

  case wuss_EVENT_PRE_SUBMENU_OPEN:
  {
    result_t rc;

    /* Colours > Background: the shared colourmenu, set up per open */
    if (wuss_colourlist_pre_open(&pt->colours, pt->base.wuss, event, &rc))
      return rc;

    return result_OK;
  }

  case wuss_EVENT_ICON:
    if (window == wuss_dialogue_window(pt->strength_dialogue))
      return fireworks_strength_dialogue_icon(pt, event);
    return result_OK;

  case wuss_EVENT_MENU_SELECT:
    if (wuss_menu_select_is(event, &pt->base.menu, FIREWORKS_MENU_CLEAR))
    {
      fireworks_clear(pt);
      return result_OK;
    }
    if (event->data.menu_select.menu == &pt->base.menu)
      return fireworks_toggle(pt, event);
    return fireworks_menu_select(pt, event);

  case wuss_EVENT_CLOSE:
    wuss_dialogue_handle_close(pt->strength_dialogue, window);
    return result_OK;

  case wuss_EVENT_PRE_SHOW:
  {
    result_t rc;

    if (window == wuss_dialogue_window(pt->strength_dialogue))
    {
      pt->strength_which = event->data.pre_show.index;
      rc = wuss_dialogue_handle_pre_show(pt->strength_dialogue);
    }
    else
    {
      rc = result_OK;
    }
    if (rc != result_OK)
      return rc;
    if (event->data.pre_show.handle == NULL)
      return result_OK;
    return wuss_menu_open_window_now(event->data.pre_show.handle,
                                     event->data.pre_show.index);
  }

  case wuss_EVENT_QUIT:
    wuss_dialogue_destroy(pt->strength_dialogue);
    return result_OK;

  case wuss_EVENT_RELAYOUT:
    if (window != wuss_dialogue_window(pt->strength_dialogue))
      return result_OK;
    return fireworks_strength_relayout(pt);

  default:
    return result_OK;
  }
}

result_t fireworks_app_create(wuss_t *wuss)
{
  static const taskapp_desc_t desc =
  {
    .name          = "Fireworks",
    .purpose       = "Retro explosion particles",
    .instance_size = sizeof(fireworks_task_t),
    .window_size   = { FIREWORKS_WIDTH, FIREWORKS_HEIGHT },
    .init          = (taskapp_init_fn_t) fireworks_init,
    .handle        = fireworks_handle,
    .save_name     = "fireworks.png"
  };

  return taskapp_install(wuss, &desc);
}

#endif /* WUSS_APP */
