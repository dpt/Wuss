/* wuss/tasks/texturing/texturing.c -- tileable procedural texture task */

#ifdef WUSS_APP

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
#include "datastruct/nodegraph.h"
#include "framebuf/bitmap.h"
#include "framebuf/colour.h"
#include "framebuf/screen.h"
#include "geom/box.h"
#include "io/filetype.h"
#include "io/path.h"
#include "utils/rng.h"
#include "wuss/component/colourramp.h"
#include "wuss/component/saveas.h"
#include "wuss/gadget/nodeview.h"
#include "wuss/menu.h"
#include "wuss/window.h"

#include "../apps.h"
#include "../common/common.h"
#include "../common/confdlg.h"
#include "../common/displaymenu.h"
#include "../common/effectstack.h"
#include "../common/promptbox.h"
#include "../common/snapshot.h"
#include "../common/taskapp.h"

#include "texturing-file.h"
#include "texturing-gen.h"

/* The window shows the texture repeated this many times each way, so that
 * any seam would show. */
#define TEXTURING_REPEAT 2

/* Arm length of the crosshair marking each tile's top-left. */
#define TEXTURING_CROSS 3

/* Fills the content area with a procedural texture that tiles seamlessly:
 * every noise lattice wraps at the tile edge. The texture is the output of a
 * node graph (see texturing-gen.h): generators and constant Fills feed Tone,
 * Curve, Relief, Warp, Move, Caustics, Erosion, Wind, Blend and Maths nodes,
 * whose values a Colourise node turns into an image in the scheme of the
 * Colours or Ramp node linked to it. A Ramp node's scheme is built from colour
 * stops in a colour ramp editor. Effects nodes each run their own effect stack
 * (see effectstack.h) over an image, so may be chained, and the one Output
 * node's image is what the window shows. Seed nodes hold the randomness: each
 * feeds the generators and other nodes linked to it, and a seed input left
 * unlinked reads as zero. A PNG or JPEG dropped on the graph window loads,
 * stretched to the tile, into the Picture node under the pointer or a new one
 * there, an image to feed Effects or the Output, by way of a Seamless node if
 * its edges do not meet. A Regions node varies each patch of an image, such as
 * a brick. A Normals node turns values into a normal map instead, for a 3D
 * program. An Expression node makes values by a formula that the user types
 * (see texturing-expr.h).
 *
 * A SELECT drag moves the tiles, a crosshair marking each tile's top-left;
 * ADJUST steps the colour scheme. Menu >
 * Graph opens the graph window; Menu > Save > Graph writes the graph, the
 * window's document, as JSON (see texturing-file.h), and Menu > Save > Image
 * exports a single tile as a PNG. A graph file opens in a new window;
 * Menu > Display > Dithering picks how the tile is dithered to the screen;
 * Menu > Presets replaces the graph with a chain of a generator, a Tone, a
 * Colourise and the Output, with a Seed and a Colours node; Menu > Mutate
 * (M) nudges the selected node's parameters, or every generator's; Menu >
 * Randomise picks a fresh seed, kind and scheme. Once a click has given the
 * window the input focus, Space reseeds, Left/Right step the colour scheme,
 * K steps the kind and G steps the grain through None, Light and Heavy
 * presets. The scheme stepped is the selected Colours node's, else the
 * first Colours node's.
 *
 * In the graph window, Menu > Add puts a node at the pointer, from
 * submenus by what the node does, or by it to clear the others. MENU over a
 * node selects it. Menu > Duplicate (Ctrl-D) copies the selected node, its
 * input links included, and Menu > Delete (Delete) removes it, though never
 * the Output; Menu > Delete disconnected removes every node the Output does
 * not depend on, and Menu > Mute has the selected node pass its input
 * through. MENU over a Colours node opens its list of schemes instead. A
 * double-click on a node opens its
 * parameters, or reseeds a Seed node, or opens an Effects node's stack,
 * whose own menu adds, edits and deletes effects and sets the level, or
 * opens a Ramp node's stops in the colour ramp editor, or asks for an
 * Expression node's formula. */

/* The seed of the first chain, and of any chain made without a Seed node to
 * take it from. */
#define TEXTURING_SEED 0x9E3779B9u

/* G steps the grain through these presets. */
static const int texturing_grain_presets[] = { 0, 48, 96 };

/* The names of each filter's inputs, by kind less TEXTURING_NKINDS and input.
 * Every generator has just a seed. */
static const char *const
  texturing_inputs[TEXTURING_NNODES - TEXTURING_NKINDS][nodegraph_MAX_INPUTS] =
{
  { "Input", "Seed" },             /* Tone */
  { "A", "B" },                    /* Blend */
  { NULL },                        /* Fill */
  { "A", "B" },                    /* Maths */
  { "Input" },                     /* Curve */
  { "Height", "Base" },            /* Relief */
  { "Input", "Seed", "Displace" }, /* Warp */
  { "Input" },                     /* Move */
  { "Height" },                    /* Caustics */
  { "Height", "Seed" },            /* Erosion */
  { "Input", "Seed" },             /* Wind */
  { "Image" },                     /* Seamless */
  { "Height" },                    /* Normals */
  { "Image", "Regions", "Seed" },  /* Regions */
  { "Image" },                     /* Output */
  { NULL },                        /* Colours */
  { NULL },                        /* Seed */
  { "Input", "Scheme" },           /* Colourise */
  { "Image" },                     /* Effects */
  { NULL },                        /* Picture */
  { NULL },                        /* Ramp */
  { "A", "B", "Seed" }             /* Expression */
};

typedef struct texturing_task texturing_task_t;

static result_t texturing_applied(texturing_task_t *task, int old);

#define TEXTURING_CONF(kind, nrows) \
  { texturing_rows[kind], nrows, texturing_defaults[kind], \
    sizeof(texturing_defaults[kind]), \
    (confdlg_applied_fn_t) texturing_applied }

static const confdlg_desc_t texturing_confs[TEXTURING_NCONFS] =
{
  TEXTURING_CONF(TEXTURING_KIND_CLOUDS, 4),
  TEXTURING_CONF(TEXTURING_KIND_MARBLE, 4),
  TEXTURING_CONF(TEXTURING_KIND_WOOD,   4),
  TEXTURING_CONF(TEXTURING_KIND_CELLS,  5),
  TEXTURING_CONF(TEXTURING_KIND_STONE,  5),
  TEXTURING_CONF(TEXTURING_KIND_WEAVE,  4),
  TEXTURING_CONF(TEXTURING_KIND_VEINS,  4),
  TEXTURING_CONF(TEXTURING_KIND_CHECKS, 3),
  TEXTURING_CONF(TEXTURING_KIND_GRADIENT, 4),
  TEXTURING_CONF(TEXTURING_KIND_STRIPES, 5),
  TEXTURING_CONF(TEXTURING_KIND_DOTS,   4),
  TEXTURING_CONF(TEXTURING_KIND_BRICKS, 4),
  TEXTURING_CONF(TEXTURING_KIND_SCATTER, 5),
  TEXTURING_CONF(TEXTURING_KIND_TILES,  5),
  TEXTURING_CONF(TEXTURING_KIND_TURBULENCE, 4),
  TEXTURING_CONF(TEXTURING_KIND_WATER,  5),
  TEXTURING_CONF(TEXTURING_KIND_SCRATCHES, 5),
  TEXTURING_CONF(TEXTURING_NODE_TONE,   2),
  TEXTURING_CONF(TEXTURING_NODE_BLEND,  1),
  TEXTURING_CONF(TEXTURING_NODE_FILL,   1),
  TEXTURING_CONF(TEXTURING_NODE_MATHS,  1),
  TEXTURING_CONF(TEXTURING_NODE_CURVE,  5),
  TEXTURING_CONF(TEXTURING_NODE_RELIEF, 4),
  TEXTURING_CONF(TEXTURING_NODE_WARP,   4),
  TEXTURING_CONF(TEXTURING_NODE_MOVE,   4),
  TEXTURING_CONF(TEXTURING_NODE_CAUSTICS, 3),
  TEXTURING_CONF(TEXTURING_NODE_EROSION, 4),
  TEXTURING_CONF(TEXTURING_NODE_WIND,   3),
  TEXTURING_CONF(TEXTURING_NODE_SEAMLESS, 3),
  TEXTURING_CONF(TEXTURING_NODE_NORMALS, 2),
  TEXTURING_CONF(TEXTURING_NODE_REGIONS, 4)
};

enum
{
  TEXTURING_MENU_SAVE = 0,
  TEXTURING_MENU_DISPLAY,
  TEXTURING_MENU_GRAPH,
  TEXTURING_MENU_PRESETS,
  TEXTURING_MENU_MUTATE,
  TEXTURING_MENU_RANDOMISE,
  TEXTURING_MENU__LIMIT
};

/* Menu > Save's formats. */
enum
{
  TEXTURING_SAVE_GRAPH = 0,
  TEXTURING_SAVE_IMAGE,
  TEXTURING_SAVE__LIMIT
};

/* The graph window's menu. */
enum
{
  TEXTURING_GRAPH_ADD = 0,
  TEXTURING_GRAPH_DUPLICATE,
  TEXTURING_GRAPH_DELETE,
  TEXTURING_GRAPH_DELETE_UNUSED,
  TEXTURING_GRAPH_MUTE,
  TEXTURING_GRAPH_SNAP,
  TEXTURING_GRAPH_TIDY,
  TEXTURING_GRAPH__LIMIT
};

/* Menu > Add's submenus: the node kinds grouped by what they do. */
static const struct
{
  const char *name;
  int         nkinds;
  int         kinds[TEXTURING_NKINDS];
}
texturing_add_groups[] =
{
  { "Input",    5, { TEXTURING_NODE_FILL, TEXTURING_NODE_COLOURS,
                     TEXTURING_NODE_RAMP, TEXTURING_NODE_SEED,
                     TEXTURING_NODE_PICTURE } },
  { "Generate", TEXTURING_NKINDS,
    { TEXTURING_KIND_CLOUDS, TEXTURING_KIND_MARBLE, TEXTURING_KIND_WOOD,
      TEXTURING_KIND_CELLS, TEXTURING_KIND_STONE, TEXTURING_KIND_WEAVE,
      TEXTURING_KIND_VEINS, TEXTURING_KIND_CHECKS,
      TEXTURING_KIND_GRADIENT, TEXTURING_KIND_STRIPES, TEXTURING_KIND_DOTS,
      TEXTURING_KIND_BRICKS, TEXTURING_KIND_SCATTER, TEXTURING_KIND_TILES,
      TEXTURING_KIND_TURBULENCE, TEXTURING_KIND_WATER,
      TEXTURING_KIND_SCRATCHES } },
  { "Adjust",   8, { TEXTURING_NODE_TONE, TEXTURING_NODE_CURVE,
                     TEXTURING_NODE_RELIEF, TEXTURING_NODE_WARP,
                     TEXTURING_NODE_MOVE, TEXTURING_NODE_CAUSTICS,
                     TEXTURING_NODE_EROSION, TEXTURING_NODE_WIND } },
  { "Combine",  3, { TEXTURING_NODE_BLEND, TEXTURING_NODE_MATHS,
                     TEXTURING_NODE_EXPRESSION } },
  { "Image",    5, { TEXTURING_NODE_COLOURISE, TEXTURING_NODE_EFFECTS,
                     TEXTURING_NODE_SEAMLESS, TEXTURING_NODE_REGIONS,
                     TEXTURING_NODE_NORMALS } }
};

#define TEXTURING_NGROUPS ((int) NELEMS(texturing_add_groups))

/* Mutate nudges each slider by up to this percent of its range, and always
 * by at least a step. */
#define TEXTURING_MUTATE 15

/* Graph window's visible size; the gadget sets its document. */
#define TEXTURING_GRAPH_W 480
#define TEXTURING_GRAPH_H 248

/* The graph window's legend: TEXTURING_TYPE_VALUES, SCHEME, SEED and IMAGE. */
static const char *const texturing_type_names[TEXTURING_NTYPES] =
{
  "Values", "Colour scheme", "Seed", "Image"
};

/* How far down and right of a node its duplicate would like to be. */
#define TEXTURING_OFFSET 16

/* An Effects node's client: its own stack, in its own list window. */
typedef struct texturing_effects
{
  texturing_task_t *task;
  nodegraph_node_t  node;
  int               rechain; /* zero when only the level moved */
  effectstack_t     stack;
}
texturing_effects_t;

struct texturing_task
{
  taskapp_instance_t base;
  texturing_ctx_t    ctx;    /* pixels and hooks, shared by every node */
  rng_t              rng;    /* for Mutate, Randomise and new seeds */
  int                kind;   /* last kind chained, for K */
  nodegraph_t       *graph;
  nodegraph_node_t   output; /* the one Output node */
  nodegraph_node_t   colours; /* the Colours node the scheme menu sets */
  int                scratch[TEXTURING_NPARAMS]; /* dialogues on no node */
  confdlg_t          confs[TEXTURING_NCONFS]; /* see texturing_confs */
  bitmap_t           bm;     /* wraps pixels[] */
  pixelfmt_rgba8888_t pixels[TEXTURING_NPIXELS]; /* the Output's image */
  texturing_effects_t *effects_active; /* whose pane last opened a menu */
  wuss_colourramp_t *ramp;   /* a Ramp node's editor, made on first use */
  nodegraph_node_t   ramp_node; /* the Ramp node it edits, or none */
  promptbox_t       *prompt; /* asks for a formula; NULL until first use */
  nodegraph_node_t   prompt_node; /* the Expression node it is for, or none */
  char               prompt_text[TEXTURING_FORMULA_SIZE]; /* what it shows */
  screen_dither_t    dithering; /* how the tile is blitted to the screen */
  wuss_window_t     *graph_window;
  wuss_nodeview_t   *nodeview;
  colour_t           type_colours[TEXTURING_NTYPES]; /* ports and links */
  int                snap;   /* nodes in the graph window snap to its grid */
  point_t            add_at; /* where Menu > Add puts a node */
  point_t            origin; /* a tile's top-left, within one tile */
  point_t            grab;   /* pointer position at the last drag event */
  int                dragging; /* SELECT held: pointer moves drag origin */
  wuss_saveas_t     *png_saveas;  /* one tile; base.saveas is the graph's */
  wuss_saveas_t     *last_saveas; /* of those two, the last used, for F3 */
  wuss_menu_item_t   menu_items[TEXTURING_MENU__LIMIT];
  wuss_menu_item_t   save_items[TEXTURING_SAVE__LIMIT];
  wuss_menu_t        save_menu;
  wuss_menu_item_t   preset_items[16];
  wuss_menu_t        preset_menu;
  wuss_menu_item_t   scheme_items[TEXTURING_NSCHEMES]; /* stepped, smooth */
  wuss_menu_t        stepped_menu; /* the stepped run of scheme_items */
  wuss_menu_t        smooth_menu;  /* the smooth run of scheme_items */
  wuss_menu_item_t   depth_items[2];
  wuss_menu_t        scheme_menu;  /* Stepped and Smooth submenus */
  displaymenu_t       display;   /* "Display" submenu */
  wuss_menu_item_t   graph_items[TEXTURING_GRAPH__LIMIT];
  wuss_menu_t        graph_menu;
  wuss_menu_item_t   add_items[TEXTURING_NGROUPS];
  wuss_menu_t        add_menu;
  wuss_menu_item_t   group_items[TEXTURING_NGROUPS][TEXTURING_NKINDS];
  wuss_menu_t        group_menus[TEXTURING_NGROUPS]; /* Add's submenus */
  bool               modified; /* the graph changed since it was saved */
};

/* ----------------------------------------------------------------------- */

static int texturing_kind_of(texturing_task_t *task, nodegraph_node_t node)
{
  return texturing_node(task->graph, node)->kind;
}

/* The selected node, or nodegraph_NONE. */
static nodegraph_node_t texturing_selected(texturing_task_t *task)
{
  return task->nodeview ? wuss_nodeview_get_selected(task->nodeview)
                        : nodegraph_NONE;
}

/* The first node whose kind is in lo..hi-1, or nodegraph_NONE. */
static nodegraph_node_t texturing_find(texturing_task_t *task,
                                       int               lo,
                                       int               hi)
{
  nodegraph_node_t n;
  int              kind;

  for (n = nodegraph_next(task->graph, nodegraph_NONE); n != nodegraph_NONE;
       n = nodegraph_next(task->graph, n))
  {
    kind = texturing_kind_of(task, n);
    if (kind >= lo && kind < hi)
      return n;
  }
  return nodegraph_NONE;
}

/* The Colours node the scheme keys act on: the selected node if a Colours,
 * else the first, or nodegraph_NONE. */
static nodegraph_node_t texturing_colours_node(texturing_task_t *task)
{
  nodegraph_node_t n;

  n = texturing_selected(task);
  if (n != nodegraph_NONE &&
      texturing_kind_of(task, n) == TEXTURING_NODE_COLOURS)
    return n;
  return texturing_find(task, TEXTURING_NODE_COLOURS,
                        TEXTURING_NODE_COLOURS + 1);
}

/* That Colours node's scheme, else the first. */
static int texturing_scheme(texturing_task_t *task)
{
  nodegraph_node_t n;

  n = texturing_colours_node(task);
  return n != nodegraph_NONE ? texturing_node(task->graph, n)->params[0] : 0;
}

/* The Tone node G acts on: the selected node if a Tone, else the first. */
static nodegraph_node_t texturing_tone_node(texturing_task_t *task)
{
  nodegraph_node_t n;

  n = texturing_selected(task);
  if (n != nodegraph_NONE && texturing_kind_of(task, n) == TEXTURING_NODE_TONE)
    return n;
  return texturing_find(task, TEXTURING_NODE_TONE, TEXTURING_NODE_TONE + 1);
}

/* The first Seed node's seed, which a new chain keeps, or TEXTURING_SEED. */
static uint32_t texturing_seed(texturing_task_t *task)
{
  nodegraph_node_t n;

  n = texturing_find(task, TEXTURING_NODE_SEED, TEXTURING_NODE_SEED + 1);
  return n != nodegraph_NONE
       ? (uint32_t) texturing_node(task->graph, n)->params[0]
       : TEXTURING_SEED;
}

/* Give Seed node n a fresh seed, dirtying what it feeds. */
static void texturing_reroll(texturing_task_t *task, nodegraph_node_t n)
{
  texturing_node(task->graph, n)->params[0] =
    (int) rng_xorshift32(&task->rng);
  nodegraph_dirty(task->graph, n);
}

/* Give every Seed node a fresh seed. */
static void texturing_reroll_all(texturing_task_t *task)
{
  nodegraph_node_t n;

  for (n = nodegraph_next(task->graph, nodegraph_NONE); n != nodegraph_NONE;
       n = nodegraph_next(task->graph, n))
    if (texturing_kind_of(task, n) == TEXTURING_NODE_SEED)
      texturing_reroll(task, n);
}

/* Point dialogue conf at node's parameters, or at scratch for none. */
static void texturing_bind(texturing_task_t *task,
                           int               conf,
                           nodegraph_node_t  node)
{
  task->confs[conf].config = node != nodegraph_NONE
                           ? texturing_node(task->graph, node)->params
                           : task->scratch;
}

/* Point every dialogue at scratch, before nodes go. */
static void texturing_unbind_all(texturing_task_t *task)
{
  int k;

  for (k = 0; k < TEXTURING_NCONFS; k++)
    task->confs[k].config = task->scratch;
}

/* title the windows for their document, starred while modified */
static void texturing_title(texturing_task_t *task)
{
  const char *leaf;

  leaf = task->base.path[0] ? path_leaf(task->base.path) : "<Untitled>";

  if (task->base.window != NULL)
    task_set_doc_title(task->base.window, leaf, "Texturing", task->modified,
                       0);
  if (task->graph_window != NULL)
    task_set_doc_title(task->graph_window, leaf, "Texture graph",
                       task->modified, 0);
}

/* Tick and shade the graph menu's rows for the graph and its selection. Its
 * shortcuts skip shaded rows, so call this when either changes, not only
 * before the menu opens. */
static void texturing_graph_menu_update(texturing_task_t *task)
{
  wuss_menu_handle_t      handle;
  nodegraph_node_t        n;
  const texturing_node_t *node;
  int                     fixed;

  handle = task->base.menu_handle;
  n      = texturing_selected(task);
  node   = n != nodegraph_NONE ? texturing_node(task->graph, n) : NULL;
  fixed  = node == NULL || n == task->output;

  wuss_menu_disable_item_live(handle, &task->graph_menu,
                              TEXTURING_GRAPH_DUPLICATE, fixed);
  wuss_menu_disable_item_live(handle, &task->graph_menu,
                              TEXTURING_GRAPH_DELETE, fixed);
  wuss_menu_disable_item_live(handle, &task->graph_menu,
                              TEXTURING_GRAPH_DELETE_UNUSED,
                              texturing_mark_used(task->graph) == 0);
  wuss_menu_disable_item_live(handle, &task->graph_menu,
                              TEXTURING_GRAPH_MUTE,
                              node == NULL || !texturing_can_mute(node->kind));
  wuss_menu_tick_item_live(handle, &task->graph_menu, TEXTURING_GRAPH_MUTE,
                           node != NULL && node->muted);
  wuss_menu_tick_item_live(handle, &task->graph_menu, TEXTURING_GRAPH_SNAP,
                           task->snap);
}

/* Mark the graph changed since it was saved. */
static void texturing_touch(texturing_task_t *task)
{
  if (task->modified)
    return;
  task->modified = true;
  texturing_title(task);
}

/* Evaluate what changed and show it. Every change to the texture comes
 * through here, so it marks the graph modified. */
static result_t texturing_show(texturing_task_t *task)
{
  result_t rc;

  texturing_graph_menu_update(task);

  rc = nodegraph_evaluate(task->graph);
  if (task->base.window != NULL)
    wuss_window_invalidate_extent(task->base.window);
  texturing_touch(task);

  return rc;
}

/* As texturing_show, after settings changed, so the graph shows them too. */
static result_t texturing_update(texturing_task_t *task)
{
  if (task->nodeview != NULL)
    wuss_nodeview_refresh(task->nodeview);

  return texturing_show(task);
}

/* ----------------------------------------------------------------------- */

/* texturing_effect_fn_t: run an Effects node's stack over in into out. */
static result_t texturing_effect(void                      *client,
                                 const pixelfmt_rgba8888_t *in,
                                 pixelfmt_rgba8888_t       *out)
{
  result_t             rc;
  texturing_effects_t *fx;
  bitmap_t             src;

  fx = client;
  rc = bitmap_init(NULL, &src, SIZE2D(TEXTURING_SIZE, TEXTURING_SIZE),
                   pixelfmt_rgba8888, TEXTURING_SIZE * 4, NULL, (void *) in);
  if (rc == result_OK)
    rc = effectstack_run(&fx->stack, &src, NULL, fx->rechain);
  fx->rechain = 1; /* anything else that dirties the node changes in */
  if (rc != result_OK)
    return rc;

  memcpy(out, fx->stack.result.base, TEXTURING_NPIXELS * sizeof(*out));
  return result_OK;
}

/* effectstack_changed_fn_t: opaque is the texturing_effects_t */
static void texturing_effects_changed(void *opaque, int rechain)
{
  texturing_effects_t *fx;

  fx          = opaque;
  fx->rechain = rechain;
  nodegraph_dirty(fx->task->graph, fx->node);
  (void) texturing_update(fx->task);
}

/* texturing_forget_fn_t: an Effects node goes, so its stack does. At QUIT
 * the graph is detached first and the windows go by themselves. */
static void texturing_forget(void *client)
{
  texturing_effects_t *fx;

  fx = client;
  if (fx->task->effects_active == fx)
    fx->task->effects_active = NULL;
  if (fx->task->graph != NULL)
    effectstack_close(&fx->stack);
  effectstack_destroy(&fx->stack);
  free(fx);
}

/* Give new Effects node n of graph its stack. */
static result_t texturing_effects_attach(texturing_task_t *task,
                                         nodegraph_t      *graph,
                                         nodegraph_node_t  n)
{
  result_t             rc;
  texturing_effects_t *fx;

  fx = malloc(sizeof(*fx));
  if (fx == NULL)
    return result_OOM;

  fx->task    = task;
  fx->node    = n;
  fx->rechain = 1;
  rc = effectstack_init(&fx->stack, &task->base, texturing_effects_changed,
                        NULL, fx);
  if (rc != result_OK)
  {
    free(fx);
    return rc;
  }
  fx->stack.wrap = 1;

  texturing_node(graph, n)->client = fx;
  return result_OK;
}

/* texturing_effects_get_fn_t */
static void texturing_effects_get(void                    *client,
                                  texturing_effect_list_t *list)
{
  const effectstack_t *stack;

  stack           = &((texturing_effects_t *) client)->stack;
  list->elements  = stack->elements;
  list->nelements = stack->nelements;
  list->level     = stack->level;
}

/* texturing_effects_set_fn_t: opaque is the texturing_task_t */
static result_t texturing_effects_set(void                          *opaque,
                                      nodegraph_t                   *graph,
                                      nodegraph_node_t               n,
                                      const texturing_effect_list_t *list)
{
  result_t             rc;
  effectstack_t        from;
  texturing_effects_t *fx;

  rc = texturing_effects_attach(opaque, graph, n);
  if (rc != result_OK)
    return rc;

  /* what effectstack_copy reads */
  from.elements  = list->elements;
  from.nelements = list->nelements;
  from.level     = list->level;

  fx = texturing_node(graph, n)->client;
  return effectstack_copy(&fx->stack, &from);
}

/* Hand event to the Effects nodes' stacks: menu events only to the stack
 * whose pane opened the menu, the rest to each. Return non-zero when one
 * claimed it, with *rc set. */
static int texturing_effects_event(texturing_task_t   *task,
                                   wuss_window_t      *window,
                                   const wuss_event_t *event,
                                   result_t           *rc)
{
  texturing_effects_t *fx;
  nodegraph_node_t     n;

  *rc = result_OK;
  if (task->graph == NULL)
    return 0;

  if (event->kind == wuss_EVENT_MENU_SELECT ||
      event->kind == wuss_EVENT_PRE_SUBMENU_OPEN ||
      event->kind == wuss_EVENT_MENU_CLOSED)
  {
    fx = task->effects_active;
    return fx != NULL && effectstack_event(&fx->stack, window, event, rc);
  }

  for (n = nodegraph_next(task->graph, nodegraph_NONE); n != nodegraph_NONE;
       n = nodegraph_next(task->graph, n))
  {
    fx = texturing_node(task->graph, n)->client;
    if (fx == NULL)
      continue;
    if (effectstack_event(&fx->stack, window, event, rc))
    {
      /* a pane button may have opened a menu for this stack */
      if (event->kind == wuss_EVENT_ICON && window == fx->stack.pane)
        task->effects_active = fx;
      return 1;
    }
    /* the stack claims all but MENU, and its window has no menu */
    if (event->kind == wuss_EVENT_MOUSE && window != NULL &&
        window == fx->stack.list_window)
      return 1;
  }

  return 0;
}

/* Close every Effects node's list window. */
static void texturing_effects_close_all(texturing_task_t *task)
{
  texturing_effects_t *fx;
  nodegraph_node_t     n;

  for (n = nodegraph_next(task->graph, nodegraph_NONE); n != nodegraph_NONE;
       n = nodegraph_next(task->graph, n))
  {
    fx = texturing_node(task->graph, n)->client;
    if (fx != NULL)
      effectstack_close(&fx->stack);
  }
}

/* wuss_colourramp_changed_fn_t: copy the editor's stops into its Ramp
 * node */
static result_t texturing_ramp_changed(const colour_stop_t *stops,
                                       int                  nstops,
                                       colourspace_blend_t  blend,
                                       void                *opaque)
{
  texturing_task_t *task;
  texturing_node_t *n;

  task = opaque;
  if (task->ramp_node == nodegraph_NONE)
    return result_OK;

  n         = texturing_node(task->graph, task->ramp_node);
  n->nstops = MIN(nstops, TEXTURING_RAMP_MAX_STOPS);
  memcpy(n->stops, stops, (size_t) n->nstops * sizeof(*stops));
  n->blend  = blend;
  nodegraph_dirty(task->graph, task->ramp_node);

  return texturing_show(task);
}

/* Close the ramp editor and unbind it, as its node goes. */
static void texturing_ramp_close(texturing_task_t *task)
{
  if (task->ramp != NULL)
    wuss_colourramp_close(task->ramp);
  task->ramp_node = nodegraph_NONE;
}

/* Open Ramp node n's stops in the editor, binding it to n. */
static result_t texturing_ramp_open(texturing_task_t *task,
                                    nodegraph_node_t  n)
{
  result_t                rc;
  const texturing_node_t *node;

  if (task->ramp == NULL)
  {
    wuss_set_task_parent(task->base.wuss,
                         wuss_task_get_root(task->base.delegate));
    rc = wuss_colourramp_create(task->base.wuss, "Ramp",
                                texturing_ramp_changed, task, &task->ramp);
    wuss_set_task_parent(task->base.wuss, NULL);
    if (rc != result_OK)
      return rc;
  }

  node            = texturing_node(task->graph, n);
  task->ramp_node = n;
  return wuss_colourramp_open(task->ramp, node->stops, node->nstops,
                              node->blend);
}

/* promptbox_fill_fn_t: the formula, or the last one typed if that was wrong */
static void texturing_prompt_fill(char *text, size_t size, void *opaque)
{
  snprintf(text, size, "%s", ((texturing_task_t *) opaque)->prompt_text);
}

/* promptbox_accept_fn_t: give the node the formula in text. A wrong one stays
 * in the box for its next opening, to be put right. */
static result_t texturing_prompt_accept(const char *text, void *opaque)
{
  texturing_task_t *task;
  const char       *bad;
  char              message[TEXTURING_FORMULA_SIZE + 96];

  task = opaque;
  snprintf(task->prompt_text, sizeof(task->prompt_text), "%s", text);

  if (texturing_formula_set(texturing_node(task->graph, task->prompt_node),
                            text, &bad) != result_OK)
  {
    if (*bad == '\0')
      snprintf(message, sizeof(message),
               "The formula is not complete. Double-click the node to finish "
               "it.");
    else
      snprintf(message, sizeof(message),
               "The formula is wrong at '%s'. Double-click the node to put it "
               "right.", bad);
    taskapp_report(task->base.wuss, "Texturing", message);
    return result_OK;
  }

  nodegraph_dirty(task->graph, task->prompt_node);
  return texturing_update(task);
}

/* Close the formula box and unbind it, as its node goes. */
static void texturing_prompt_close(texturing_task_t *task)
{
  promptbox_destroy(task->prompt);
  task->prompt      = NULL;
  task->prompt_node = nodegraph_NONE;
}

/* Ask for Expression node n's formula. */
static result_t texturing_prompt_open(texturing_task_t *task,
                                      nodegraph_node_t  n)
{
  result_t rc;

  if (task->prompt == NULL)
  {
    rc = promptbox_create(task->base.wuss, NULL, "Formula", "Set",
                          texturing_prompt_fill, texturing_prompt_accept, task,
                          &task->prompt);
    if (rc != result_OK)
      return rc;
  }

  if (task->prompt_node != n)
    strcpy(task->prompt_text, texturing_node(task->graph, n)->formula);
  task->prompt_node = n;
  return promptbox_open(task->prompt);
}

/* ponytail: any parameter change re-evaluates every node, as the dialogue
 * does not say which node it edited; dirty only that node if big graphs
 * lag */
static result_t texturing_refresh_all(texturing_task_t *task)
{
  texturing_dirty_all(task->graph);
  return texturing_update(task);
}

/* Replace the graph with a chain of a generator of kind, a Tone, a
 * Colourise and the Output, with a Seed node of the current seed and a
 * Colours node of scheme, or of the current scheme if negative. */
static result_t texturing_rechain(texturing_task_t       *task,
                                  int                     kind,
                                  const int              *params,
                                  const texturing_tone_t *tone,
                                  int                     scheme)
{
  result_t         rc;
  texturing_tone_t keep;
  nodegraph_node_t n;

  if (scheme < 0)
    scheme = texturing_scheme(task);

  if (tone == NULL)
  {
    /* keep the current Tone's grain and level */
    n    = texturing_tone_node(task);
    keep = n != nodegraph_NONE
         ? *(const texturing_tone_t *) texturing_node(task->graph, n)->params
         : *(const texturing_tone_t *) texturing_defaults[TEXTURING_NODE_TONE];
    tone = &keep;
  }

  texturing_unbind_all(task);
  texturing_ramp_close(task);
  texturing_prompt_close(task);
  task->kind = kind;
  task->colours = nodegraph_NONE;
  rc = texturing_chain(task->graph, &task->ctx, texturing_seed(task), kind,
                       params, tone, scheme);
  task->output = texturing_find(task, TEXTURING_NODE_OUTPUT,
                                TEXTURING_NODE_OUTPUT + 1);
  if (task->nodeview != NULL)
    wuss_nodeview_refresh(task->nodeview);
  if (rc != result_OK)
    return rc;

  return texturing_update(task);
}

/* ----------------------------------------------------------------------- */

/* Draw a small crosshair centred on p: black, with a white centre line, so
 * it shows on any texture. */
static void texturing_crosshair(screen_t *scr, point_t p)
{
  const int r = TEXTURING_CROSS;

  screen_fill_rect(scr, p.x - r, p.y - 1, SIZE2D(2 * r + 1, 3),
                   colour_rgb(0x00, 0x00, 0x00));
  screen_fill_rect(scr, p.x - 1, p.y - r, SIZE2D(3, 2 * r + 1),
                   colour_rgb(0x00, 0x00, 0x00));
  screen_fill_hline(scr, p.x - r + 1, p.y, 2 * r - 1,
                    colour_rgb(0xFF, 0xFF, 0xFF));
  screen_fill_rect(scr, p.x, p.y - r + 1, SIZE2D(1, 2 * r - 1),
                   colour_rgb(0xFF, 0xFF, 0xFF));
}

static result_t texturing_redraw(const wuss_event_t *event,
                                 texturing_task_t   *task)
{
  result_t     rc;
  const box_t *bounds;
  const box_t *content;
  point_t      base;
  int          x, y;

  bounds  = event->data.redraw.bounds;
  content = event->data.redraw.content;
  base    = POINT(bounds->x0 - event->data.redraw.scroll.x + task->origin.x,
                  bounds->y0 - event->data.redraw.scroll.y + task->origin.y);

  /* dithered, as the desktop is often 16 colours */
  rc = screen_copy_bitmap_tiled_dithered(event->data.redraw.scr, content,
                                         &task->bm, base, task->dithering);
  if (rc != result_OK)
    return rc;

  /* origin is within one tile, so the tile before base starts off the
   * content's top-left */
  for (y = base.y - TEXTURING_SIZE; y <= content->y1 + TEXTURING_CROSS;
       y += TEXTURING_SIZE)
    for (x = base.x - TEXTURING_SIZE; x <= content->x1 + TEXTURING_CROSS;
         x += TEXTURING_SIZE)
      texturing_crosshair(event->data.redraw.scr, POINT(x, y));

  return result_OK;
}

static result_t texturing_reseed(texturing_task_t *task)
{
  texturing_reroll_all(task);
  return texturing_update(task);
}

/* confdlg_applied_fn_t: a dialogue's Apply or Default changed a node */
static result_t texturing_applied(texturing_task_t *task, int old)
{
  NOT_USED(old);

  if (task->base.window == NULL)
    return result_OK; /* window closed while the dialogue lingers */

  return texturing_refresh_all(task);
}

/* Tick scheme in its Colours submenu and that submenu's row, unticking the
 * rest; handle is the open chain to redraw, or NULL. */
static void texturing_tick_scheme(texturing_task_t  *task,
                                  wuss_menu_handle_t handle,
                                  int                scheme)
{
  int stepped;

  stepped = scheme < TEXTURING_NSTEPPED;
  wuss_menu_tick_exclusive_live(handle, &task->scheme_menu, stepped ? 0 : 1);
  wuss_menu_tick_exclusive_live(handle, &task->stepped_menu,
                                stepped ? scheme : -1);
  wuss_menu_tick_exclusive_live(handle, &task->smooth_menu,
                                stepped ? -1 : scheme - TEXTURING_NSTEPPED);
}

/* Set Colours node n's scheme, keeping its Colours menu's ticks right if
 * that menu is open, whichever route the change came by. */
static result_t texturing_set_scheme(texturing_task_t *task,
                                     nodegraph_node_t  n,
                                     int               scheme)
{
  if (n == nodegraph_NONE || nodegraph_class(task->graph, n) == NULL)
    return result_OK;

  texturing_node(task->graph, n)->params[0] = scheme;
  nodegraph_dirty(task->graph, n);
  if (n == task->colours)
    texturing_tick_scheme(task, task->base.menu_handle, scheme);

  return texturing_update(task);
}

/* ADJUST, Left and Right: step the Colours node's scheme by delta. */
static result_t texturing_step_scheme(texturing_task_t *task, int delta)
{
  return texturing_set_scheme(task, texturing_colours_node(task),
                              (texturing_scheme(task) + delta +
                               TEXTURING_NSCHEMES) % TEXTURING_NSCHEMES);
}

/* MENU opens the menu, ADJUST steps the colour scheme and a SELECT drag
 * moves the tile origin. */
static result_t texturing_mouse(texturing_task_t   *task,
                                const wuss_event_t *event)
{
  point_t point;
  point_t at;

  point = event->data.mouse.point;

  if (event->data.mouse.action == wuss_MOUSE_UP)
  {
    task->dragging = 0;
  }
  else if (event->data.mouse.action == wuss_MOUSE_DOWN)
  {
    if (event->data.mouse.button & wuss_BUTTON_MENU)
    {
      wuss_get_pointer(task->base.wuss, &at);
      return wuss_menu_open_ticked(task->base.delegate, &task->base.menu, 0,
                                   at, &task->base.menu_handle);
    }
    if (event->data.mouse.button & wuss_BUTTON_SELECT)
    {
      task->dragging = 1;
      task->grab     = point;
    }
    if (event->data.mouse.button & wuss_BUTTON_ADJUST)
      return texturing_step_scheme(task, 1);
  }
  else if (task->dragging) /* wuss_MOUSE_MOVE */
  {
    /* the tile size is a power of two, so masking wraps both signs */
    task->origin.x = (task->origin.x + point.x - task->grab.x) &
                     (TEXTURING_SIZE - 1);
    task->origin.y = (task->origin.y + point.y - task->grab.y) &
                     (TEXTURING_SIZE - 1);
    task->grab     = point;
    wuss_window_invalidate_visible(task->base.window);
  }

  return result_OK;
}

/* G: step the Tone's grain to the next preset above it, wrapping. */
static result_t texturing_next_grain(texturing_task_t *task)
{
  nodegraph_node_t n;
  int             *grain;
  int              i;

  n = texturing_tone_node(task);
  if (n == nodegraph_NONE)
    return result_OK;

  grain = &texturing_node(task->graph, n)->params[0];
  for (i = 0; i < (int) NELEMS(texturing_grain_presets); i++)
    if (texturing_grain_presets[i] > *grain)
      break;
  *grain = i < (int) NELEMS(texturing_grain_presets) ?
           texturing_grain_presets[i] : texturing_grain_presets[0];

  return texturing_applied(task, 0);
}

/* Nudge *v by up to TEXTURING_MUTATE percent of the row's range, in whole
 * snap steps and at least one, keeping it within the range. A string set
 * row is a choice, not an amount, so it is left alone. */
static void texturing_nudge(texturing_task_t    *task,
                            const confdlg_row_t *row,
                            int                 *v)
{
  int unit, d, nv;

  if (row->strings != NULL)
    return;

  unit = row->step ? row->step : 1;
  d    = MAX(1, (row->max - row->min) / unit * TEXTURING_MUTATE / 100);
  /* draw once: CLAMP evaluates its first argument more than once */
  nv   = *v + (rng_range(&task->rng, 2 * d + 1) - d) * unit;
  *v   = CLAMP(nv, row->min, row->max);
}

static void texturing_nudge_node(texturing_task_t *task, nodegraph_node_t n)
{
  texturing_node_t *node;
  int               i;

  node = texturing_node(task->graph, n);
  if (node->kind >= TEXTURING_NCONFS)
    return; /* the Output has no parameters */

  for (i = 0; i < texturing_confs[node->kind].nrows; i++)
    texturing_nudge(task, &texturing_rows[node->kind][i], &node->params[i]);
}

/* Mutate: nudge the selected node's parameters, or every generator's; the
 * seed and scheme are left alone. An open dialogue shows the new values
 * when next opened. */
static result_t texturing_mutate(texturing_task_t *task)
{
  nodegraph_node_t n;

  n = texturing_selected(task);
  if (n != nodegraph_NONE)
  {
    texturing_nudge_node(task, n);
  }
  else
  {
    for (n = nodegraph_next(task->graph, nodegraph_NONE);
         n != nodegraph_NONE; n = nodegraph_next(task->graph, n))
      if (texturing_kind_of(task, n) < TEXTURING_NKINDS)
        texturing_nudge_node(task, n);
  }

  return texturing_applied(task, 0);
}

/* Take on a preset's chain and scheme, keeping the seed. */
static result_t texturing_preset(texturing_task_t *task, int preset)
{
  return texturing_rechain(task, texturing_presets[preset].kind,
                           texturing_presets[preset].params,
                           &texturing_presets[preset].tone,
                           texturing_presets[preset].scheme);
}

/* Randomise: fresh seeds, kind and scheme. Shared by the menu row and its
 * Ctrl-R shortcut. */
static result_t texturing_randomise(texturing_task_t *task)
{
  int kind, scheme;

  texturing_reroll_all(task);
  kind   = rng_range(&task->rng, TEXTURING_NKINDS);
  scheme = rng_range(&task->rng, TEXTURING_NSCHEMES);

  return texturing_rechain(task, kind, NULL, NULL, scheme);
}

/* ----------------------------------------------------------------------- */

/* wuss_nodeview_activate_fn_t: open the node's dialogue by the pointer, or
 * reroll a Seed node, or open an Effects node's stack or a Ramp node's
 * editor, or ask for an Expression node's formula */
static result_t texturing_activate(wuss_nodeview_t *nodeview,
                                   nodegraph_node_t node,
                                   void            *opaque)
{
  texturing_task_t    *task;
  int                  conf;
  texturing_effects_t *fx;
  wuss_window_t       *win;
  wuss_place_t         place;

  NOT_USED(nodeview);

  task = opaque;
  conf = texturing_kind_of(task, node);
  if (conf == TEXTURING_NODE_EFFECTS)
  {
    fx = texturing_node(task->graph, node)->client;
    if (fx == NULL)
      return result_OK;
    return effectstack_open(&fx->stack, task->graph_window);
  }
  if (conf == TEXTURING_NODE_SEED)
  {
    texturing_reroll(task, node);
    return texturing_update(task);
  }
  if (conf == TEXTURING_NODE_RAMP)
    return texturing_ramp_open(task, node);
  if (conf == TEXTURING_NODE_EXPRESSION)
    return texturing_prompt_open(task, node);
  if (conf >= TEXTURING_NCONFS)
    return result_OK; /* the Output's settings are the Display menu; a
                       * Colours node's scheme menu opens on MENU */

  texturing_bind(task, conf, node);
  win = wuss_dialogue_window(task->confs[conf].dialogue);
  (void) wuss_window_set_hidden(win, 1); /* so showing refills it */
  /* centred on the pointer, kept within the safe area */
  place       = task_place;
  place.flags = wuss_PLACE_POINTER;
  (void) wuss_window_place(win, &place);
  (void) wuss_window_set_hidden(win, 0);
  wuss_window_restack(win, wuss_ZORDER_FRONT); /* shows where it last was */

  return result_OK;
}

/* wuss_nodeview_changed_fn_t: a link was made or broken */
static result_t texturing_changed(wuss_nodeview_t *nodeview, void *opaque)
{
  NOT_USED(nodeview);

  /* the gadget has repainted the link itself */
  return texturing_show(opaque);
}

/* wuss_nodeview_describe_fn_t: a line per input, naming it, then one per
 * dialogue row, a Colours node's scheme, a Ramp node's stop count, a Seed
 * node's seed or as much of an Expression's formula as fits. A Picture has
 * none of these, so names its output. A muted node's settings do nothing, so
 * are left blank, and its first input's line says "Muted". */
static int texturing_describe(wuss_nodeview_t *nodeview,
                              nodegraph_node_t node,
                              int              line,
                              char            *label,
                              char            *value,
                              size_t           size,
                              void            *opaque)
{
  texturing_task_t       *task;
  const texturing_node_t *n;
  const confdlg_row_t    *row;
  int                     ninputs;
  int                     v;

  NOT_USED(nodeview);

  task     = opaque;
  n        = texturing_node(task->graph, node);
  label[0] = '\0';
  value[0] = '\0';

  /* only a node with an input can be muted */
  if (n->muted && line == 0)
    snprintf(value, size, "Muted");

  ninputs = nodegraph_class(task->graph, node)->ninputs;
  if (line < ninputs)
  {
    snprintf(label, size, "%s", n->kind < TEXTURING_NKINDS ? "Seed" :
             texturing_inputs[n->kind - TEXTURING_NKINDS][line]);
    return 1;
  }
  line -= ninputs;

  if (line == 0)
  {
    switch (n->kind)
    {
    case TEXTURING_NODE_COLOURS:
      snprintf(label, size, "Scheme");
      snprintf(value, size, "%s", texturing_schemes[n->params[0]].name);
      return 1;

    case TEXTURING_NODE_SEED:
      snprintf(label, size, "Seed");
      snprintf(value, size, "%08X", (unsigned int) n->params[0]);
      return 1;

    case TEXTURING_NODE_RAMP:
      snprintf(label, size, "Stops");
      snprintf(value, size, "%d", n->nstops);
      return 1;

    case TEXTURING_NODE_PICTURE:
      snprintf(value, size, "Image");
      return 1;

    case TEXTURING_NODE_EXPRESSION:
      /* as the label, whose start shows when it is too long */
      if (!n->muted)
        snprintf(label, size, "%s", n->formula);
      return 1;

    default:
      break;
    }
  }

  if (n->kind >= TEXTURING_NCONFS || line >= texturing_confs[n->kind].nrows)
    return 0;
  if (n->muted)
    return 1;

  row = &texturing_rows[n->kind][line];
  v   = *(const int *) ((const char *) n->params + row->offset);
  snprintf(label, size, "%s", row->label);
  if (row->strings != NULL)
    snprintf(value, size, "%s", row->strings[v - row->min]);
  else
    snprintf(value, size, "%d", v);
  return 1;
}

static result_t texturing_open_graph(texturing_task_t *task)
{
  result_t     rc;
  wuss_place_t place;

  if (task->graph_window != NULL)
    return result_OK;

  place = task_place_after(task->base.window);
  rc = wuss_window_create_at(task->base.delegate, &place,
                             SIZE2D(TEXTURING_GRAPH_W, TEXTURING_GRAPH_H),
                             "Texture graph",
                             wuss_WINDOW_DEFAULT | wuss_WINDOW_FOCUSABLE,
                             wuss_NO_BACKDROP,
                             SIZE2D(TEXTURING_GRAPH_W, TEXTURING_GRAPH_H),
                             SIZE2D(0, 0), &task->graph_window);
  if (rc != result_OK)
    return rc;
  texturing_title(task);

  rc = wuss_nodeview_create(task->graph_window, task->graph,
                            texturing_activate, texturing_changed, task,
                            &task->nodeview);
  if (rc != result_OK)
    return rc;

  /* PICO-8 colours, so they stay exact on the app's 16-colour screen */
  task->type_colours[TEXTURING_TYPE_VALUES] = colour_rgb(0x29, 0xAD, 0xFF);
  task->type_colours[TEXTURING_TYPE_SCHEME] = colour_rgb(0x7E, 0x25, 0x53);
  task->type_colours[TEXTURING_TYPE_SEED]   = colour_rgb(0xFF, 0xA3, 0x00);
  task->type_colours[TEXTURING_TYPE_IMAGE]  = colour_rgb(0x00, 0x87, 0x51);
  wuss_nodeview_set_type_colours(task->nodeview, task->type_colours,
                                 TEXTURING_NTYPES);
  wuss_nodeview_set_legend(task->nodeview, texturing_type_names,
                           TEXTURING_NTYPES);
  wuss_nodeview_set_describe(task->nodeview, texturing_describe);
  wuss_nodeview_set_snap(task->nodeview, task->snap);
  texturing_graph_menu_update(task);
  return result_OK;
}

/* Make new node n, an Effects node if from is, a copy of from, with the same
 * input links. */
static result_t texturing_copy(texturing_task_t *task,
                               nodegraph_node_t  n,
                               nodegraph_node_t  from)
{
  result_t                   rc;
  texturing_node_t          *node;
  const texturing_node_t    *old;
  texturing_effects_t       *fx;
  const texturing_effects_t *old_fx;
  nodegraph_node_t           source;
  int                        i;

  node = texturing_node(task->graph, n);
  old  = texturing_node(task->graph, from);
  texturing_node_copy(node, old);

  if (node->kind == TEXTURING_NODE_EFFECTS)
  {
    fx     = node->client;
    old_fx = old->client;
    rc     = effectstack_copy(&fx->stack, &old_fx->stack);
    if (rc != result_OK)
      return rc;
  }

  for (i = 0; i < nodegraph_class(task->graph, from)->ninputs; i++)
  {
    source = nodegraph_source(task->graph, from, i);
    if (source == nodegraph_NONE)
      continue;
    rc = nodegraph_link(task->graph, source, n, i);
    if (rc != result_OK)
      return rc;
  }
  return result_OK;
}

/* Add a node of kind by at, clear of the others, and select it. It copies
 * from, a node of that kind, unless that is nodegraph_NONE. */
static result_t texturing_add(texturing_task_t *task,
                              int               kind,
                              point_t           at,
                              nodegraph_node_t  from)
{
  result_t         rc;
  nodegraph_node_t n;

  rc = texturing_node_add(task->graph, &task->ctx, kind, NULL,
                          at.x, at.y, &n);
  if (rc != result_OK)
    return rc;

  if (kind == TEXTURING_NODE_EFFECTS)
    rc = texturing_effects_attach(task, task->graph, n);
  if (rc == result_OK && from != nodegraph_NONE)
    rc = texturing_copy(task, n, from);
  if (rc == result_OK)
    rc = wuss_nodeview_place(task->nodeview, n);
  if (rc != result_OK)
  {
    (void) nodegraph_remove(task->graph, n);
    return rc;
  }

  wuss_nodeview_select(task->nodeview, n);
  wuss_nodeview_refresh(task->nodeview);

  return texturing_update(task);
}

/* Duplicate the selected node, bar the Output, beside itself. */
static result_t texturing_duplicate(texturing_task_t *task)
{
  nodegraph_node_t n;
  point_t          at;

  n = texturing_selected(task);
  if (n == nodegraph_NONE || n == task->output)
    return result_OK;

  /* down and right of it, so the nearest clear place is on that side */
  (void) nodegraph_get_pos(task->graph, n, &at.x, &at.y);
  return texturing_add(task, texturing_kind_of(task, n),
                       POINT(at.x + TEXTURING_OFFSET, at.y + TEXTURING_OFFSET),
                       n);
}

/* Mute the selected node, or unmute it. */
static result_t texturing_mute(texturing_task_t *task)
{
  nodegraph_node_t     n;
  texturing_node_t    *node;
  texturing_effects_t *fx;

  n = texturing_selected(task);
  if (n == nodegraph_NONE)
    return result_OK;
  node = texturing_node(task->graph, n);
  if (!texturing_can_mute(node->kind))
    return result_OK;

  node->muted = !node->muted;
  if (node->kind == TEXTURING_NODE_EFFECTS)
  {
    /* its stack missed whatever its input did while muted */
    fx          = node->client;
    fx->rechain = 1;
  }
  nodegraph_dirty(task->graph, n);
  return texturing_update(task);
}

/* Remove node n, letting go of whatever edits it. */
static void texturing_remove(texturing_task_t *task, nodegraph_node_t n)
{
  const int *params;
  int        k;

  params = texturing_node(task->graph, n)->params;
  for (k = 0; k < TEXTURING_NCONFS; k++)
    if (task->confs[k].config == params)
      task->confs[k].config = task->scratch;
  if (n == task->ramp_node)
    texturing_ramp_close(task);
  if (n == task->prompt_node)
    texturing_prompt_close(task);

  (void) nodegraph_remove(task->graph, n);
}

static result_t texturing_delete(texturing_task_t *task)
{
  nodegraph_node_t n;

  n = texturing_selected(task);
  if (n == nodegraph_NONE || n == task->output)
    return result_OK;

  texturing_remove(task, n);
  return texturing_update(task);
}

/* Delete every node that the Output does not depend on. */
static result_t texturing_delete_unused(texturing_task_t *task)
{
  nodegraph_node_t n, next;

  if (texturing_mark_used(task->graph) == 0)
    return result_OK;

  for (n = nodegraph_next(task->graph, nodegraph_NONE); n != nodegraph_NONE;
       n = next)
  {
    next = nodegraph_next(task->graph, n);
    if (!texturing_node(task->graph, n)->used)
      texturing_remove(task, n);
  }
  return texturing_update(task);
}

/* A file dropped on the texture: open it in a window of its own, as this one
 * may hold unsaved work. A file that is no graph is reported from there. */
static result_t texturing_drop(texturing_task_t *task, const char *path)
{
  NOT_USED(task);

  return taskapp_open("Texturing", path);
}

/* A PNG or JPEG dropped on the graph window: load it into the Picture node
 * under the pointer, or into a new one there. A new node whose load fails
 * goes again. A graph is opened as texturing_drop does. */
static result_t texturing_graph_drop(texturing_task_t *task,
                                     const char       *path)
{
  result_t         rc;
  box_t            content;
  point_t          scroll;
  point_t          p;
  nodegraph_node_t n;
  int              added;

  if (filetype_from_path(path).riscos == filetype_RISCOS_TEXTURE)
    return texturing_drop(task, path);

  wuss_window_get_content_bounds(task->graph_window, &content);
  wuss_window_get_scroll(task->graph_window, &scroll);
  wuss_get_pointer(task->base.wuss, &p);
  p.x = p.x - content.x0 + scroll.x;
  p.y = p.y - content.y0 + scroll.y;

  n     = wuss_nodeview_node_at(task->nodeview, p);
  added = n == nodegraph_NONE ||
          texturing_kind_of(task, n) != TEXTURING_NODE_PICTURE;
  if (added)
  {
    rc = texturing_add(task, TEXTURING_NODE_PICTURE, p, nodegraph_NONE);
    if (rc != result_OK)
      return rc;
    n = texturing_selected(task);
  }

  rc = texturing_picture_load(texturing_node(task->graph, n), path);
  if (rc != result_OK)
  {
    logf_warning("texturing: cannot load \"%s\" (rc=0x%X)", path, rc);
    if (added)
    {
      (void) nodegraph_remove(task->graph, n);
      wuss_nodeview_refresh(task->nodeview);
      texturing_graph_menu_update(task);
    }
    return rc;
  }

  nodegraph_dirty(task->graph, n);
  wuss_nodeview_select(task->nodeview, n);
  wuss_nodeview_refresh(task->nodeview);
  return texturing_update(task);
}

/* MENU selects the node under it, for the menu's rows to act on. Over a
 * Colours node it opens the scheme menu, elsewhere the graph menu. */
static result_t texturing_graph_mouse(texturing_task_t   *task,
                                      const wuss_event_t *event)
{
  result_t         rc;
  nodegraph_node_t n;
  point_t          from, to;

  if (task->nodeview == NULL)
    return result_OK;

  n = texturing_selected(task);
  if (n != nodegraph_NONE)
    (void) nodegraph_get_pos(task->graph, n, &from.x, &from.y);
  if (wuss_nodeview_handle_event(task->nodeview, event, &rc))
  {
    if (event->data.mouse.action == wuss_MOUSE_DOWN)
      texturing_graph_menu_update(task); /* for the selection */

    /* a drag moves the selected node, and has no callback */
    if (n != nodegraph_NONE && n == texturing_selected(task))
    {
      (void) nodegraph_get_pos(task->graph, n, &to.x, &to.y);
      if (to.x != from.x || to.y != from.y)
        texturing_touch(task);
    }
    return rc;
  }

  if (event->data.mouse.action != wuss_MOUSE_DOWN ||
      !(event->data.mouse.button & wuss_BUTTON_MENU))
    return result_OK;

  n = wuss_nodeview_node_at(task->nodeview, event->data.mouse.point);
  if (n != nodegraph_NONE)
    wuss_nodeview_select(task->nodeview, n);
  texturing_graph_menu_update(task);

  if (n != nodegraph_NONE &&
      texturing_kind_of(task, n) == TEXTURING_NODE_COLOURS)
  {
    task->colours = n;
    texturing_tick_scheme(task, NULL,
                          texturing_node(task->graph, n)->params[0]);
    return wuss_menu_open_at_pointer(task->base.delegate, &task->scheme_menu,
                                     &task->base.menu_handle);
  }

  task->add_at = event->data.mouse.point;
  return wuss_menu_open_at_pointer(task->base.delegate, &task->graph_menu,
                                   &task->base.menu_handle);
}

/* ----------------------------------------------------------------------- */

static result_t texturing_key(texturing_task_t *task, int code)
{
  switch (code)
  {
  case ' ':
    return texturing_reseed(task);

  case 'k':
  case 'K':
    return texturing_rechain(task, (task->kind + 1) % TEXTURING_NKINDS, NULL,
                             NULL, -1);

  case 'g':
  case 'G':
    return texturing_next_grain(task);

  case wuss_KEY_LEFT:
    return texturing_step_scheme(task, -1);

  case wuss_KEY_RIGHT:
    return texturing_step_scheme(task, 1);

  default:
    return result_WUSS_KEY_UNCLAIMED;
  }
}

static result_t texturing_menu_select(texturing_task_t   *task,
                                      const wuss_event_t *event)
{
  result_t rc;
  int      g;
  int      scheme;

  for (g = 0; g < TEXTURING_NGROUPS; g++)
    if (event->data.menu_select.menu == &task->group_menus[g])
      return texturing_add(task, texturing_add_groups[g].kinds
                                 [event->data.menu_select.index],
                           task->add_at, nodegraph_NONE);

  if (event->data.menu_select.menu == &task->display.dithering)
  {
    /* display only: the texture itself is unchanged */
    task->dithering = displaymenu_select(&task->display,
                                         task->base.menu_handle,
                                         event->data.menu_select.index);
    wuss_window_invalidate_visible(task->base.window);
    rc = result_OK;
  }
  else if (event->data.menu_select.menu == &task->stepped_menu ||
           event->data.menu_select.menu == &task->smooth_menu)
  {
    scheme = event->data.menu_select.index;
    if (event->data.menu_select.menu == &task->smooth_menu)
      scheme += TEXTURING_NSTEPPED;
    rc = texturing_set_scheme(task, task->colours, scheme);
  }
  else if (event->data.menu_select.menu == &task->preset_menu)
  {
    rc = texturing_preset(task, event->data.menu_select.index);
  }
  else if (wuss_menu_select_is(event, &task->graph_menu,
                               TEXTURING_GRAPH_DELETE))
  {
    rc = texturing_delete(task);
  }
  else if (wuss_menu_select_is(event, &task->graph_menu,
                               TEXTURING_GRAPH_DELETE_UNUSED))
  {
    rc = texturing_delete_unused(task);
  }
  else if (wuss_menu_select_is(event, &task->graph_menu,
                               TEXTURING_GRAPH_DUPLICATE))
  {
    rc = texturing_duplicate(task);
  }
  else if (wuss_menu_select_is(event, &task->graph_menu,
                               TEXTURING_GRAPH_MUTE))
  {
    rc = texturing_mute(task);
  }
  else if (wuss_menu_select_is(event, &task->graph_menu,
                               TEXTURING_GRAPH_SNAP))
  {
    task->snap = !task->snap;
    wuss_nodeview_set_snap(task->nodeview, task->snap);
    texturing_graph_menu_update(task);
    rc = result_OK;
  }
  else if (wuss_menu_select_is(event, &task->graph_menu,
                               TEXTURING_GRAPH_TIDY))
  {
    rc = wuss_nodeview_tidy(task->nodeview);
    texturing_touch(task);
  }
  else if (wuss_menu_select_is(event, &task->base.menu, TEXTURING_MENU_SAVE))
  {
    rc = wuss_saveas_open(task->last_saveas); /* F3 */
  }
  else if (wuss_menu_select_is(event, &task->base.menu,
                               TEXTURING_MENU_MUTATE))
  {
    rc = texturing_mutate(task);
  }
  else if (wuss_menu_select_is(event, &task->base.menu,
                               TEXTURING_MENU_RANDOMISE))
  {
    rc = texturing_randomise(task);
  }
  else if (wuss_menu_select_is(event, &task->base.menu, TEXTURING_MENU_GRAPH))
  {
    rc = texturing_open_graph(task);
  }
  else
  {
    return result_OK;
  }

  return rc;
}

static result_t texturing_handle(wuss_window_t      *window,
                                 const wuss_event_t *event,
                                 void               *task_data)
{
  result_t          rc;
  texturing_task_t *task;
  int               k;
  nodegraph_t      *graph;

  task = task_data;

  if (event->kind != wuss_EVENT_QUIT &&
      texturing_effects_event(task, window, event, &rc))
    return rc;

  switch (event->kind)
  {
  case wuss_EVENT_CLOSE:
    if (window == task->base.window)
    {
      /* the graph and the effects are meaningless without their texture;
       * their own CLOSEs tear down the gadgets */
      if (task->graph_window != NULL)
        wuss_window_destroy(task->graph_window);
      texturing_effects_close_all(task);
      /* the editor is on a task of its own, so would outlive the window */
      wuss_colourramp_destroy(task->ramp);
      task->ramp      = NULL;
      task->ramp_node = nodegraph_NONE;
      texturing_prompt_close(task); /* likewise */
    }
    else if (window == task->graph_window)
    {
      wuss_nodeview_destroy(task->nodeview);
      task->nodeview     = NULL;
      task->graph_window = NULL;
    }
    /* each dialogue ignores what is not its own window's */
    for (k = 0; k < TEXTURING_NCONFS; k++)
    {
      rc = confdlg_event(&task->confs[k], window, event);
      if (rc != result_OK)
        return rc;
    }
    return result_OK;

  case wuss_EVENT_QUIT:
    wuss_colourramp_destroy(task->ramp);
    task->ramp = NULL;
    texturing_prompt_close(task);
    wuss_nodeview_destroy(task->nodeview);
    task->nodeview = NULL;
    /* detached first, so texturing_forget leaves the windows be */
    graph       = task->graph;
    task->graph = NULL;
    nodegraph_destroy(graph);
    wuss_saveas_destroy(task->png_saveas);
    task->png_saveas = NULL;
    /* FALLTHROUGH */

  case wuss_EVENT_ICON:
  case wuss_EVENT_RELAYOUT:
  case wuss_EVENT_MENU_CLOSED:
    for (k = 0; k < TEXTURING_NCONFS; k++)
    {
      rc = confdlg_event(&task->confs[k], window, event);
      if (rc != result_OK)
        return rc;
    }
    return result_OK;

  case wuss_EVENT_PRE_SHOW:
    /* only one dialogue may answer, as answering opens the menu row */
    for (k = 0; k < TEXTURING_NCONFS; k++)
      if (window == wuss_dialogue_window(task->confs[k].dialogue))
        break;
    if (k == TEXTURING_NCONFS)
      return result_OK;
    return confdlg_event(&task->confs[k], window, event);

  case wuss_EVENT_REDRAW:
    if (window == task->graph_window)
    {
      /* a REDRAW calls no callback, so nothing to fail */
      (void) wuss_nodeview_handle_event(task->nodeview, event, &rc);
      return result_OK;
    }
    return texturing_redraw(event, task);

  case wuss_EVENT_MOUSE:
    if (window == task->graph_window)
      return texturing_graph_mouse(task, event);
    if (window != task->base.window)
      return result_OK;
    return texturing_mouse(task, event);

  case wuss_EVENT_KEY:
    if (window == task->graph_window)
    {
      if (!task_key_is_plain(task->base.delegate, &task->graph_menu, event,
                             &rc))
        return rc;
      return result_WUSS_KEY_UNCLAIMED;
    }
    if (window != task->base.window)
      return result_WUSS_KEY_UNCLAIMED;
    if (!task_key_is_plain(task->base.delegate, &task->base.menu, event, &rc))
      return rc;

    return texturing_key(task, event->data.key.code);

  case wuss_EVENT_MENU_SELECT:
    /* a dialogue's string set ignores every menu but its own */
    for (k = 0; k < TEXTURING_NCONFS; k++)
    {
      rc = confdlg_event(&task->confs[k], window, event);
      if (rc != result_OK)
        return rc;
    }
    return texturing_menu_select(task, event);

  case wuss_EVENT_MESSAGE:
    if (window == NULL ||
        (window != task->graph_window && window != task->base.window))
      return result_OK;
    return taskapp_window_data_load(task->base.wuss, task->base.delegate, task,
                                    (taskapp_data_load_fn_t)
                                    (window == task->graph_window
                                       ? texturing_graph_drop
                                       : texturing_drop),
                                    event->data.message);

  default:
    return result_OK;
  }
}

/* wuss_saveas_save_fn_t: opaque is the texturing_task_t; writes the graph,
 * which is the document */
static result_t texturing_save_graph(const char *path, void *opaque)
{
  result_t          rc;
  texturing_task_t *task;

  task = opaque;

  rc = texturing_save(task->graph, texturing_effects_get, path);
  if (rc != result_OK)
    return rc;

  task->last_saveas = task->base.saveas;
  taskapp_set_path(&task->base, path);
  task->modified = false;
  texturing_title(task);

  return result_OK;
}

/* wuss_saveas_save_fn_t: opaque is the texturing_task_t; writes one tile, an
 * export that leaves the document as it was */
static result_t texturing_save_png(const char *path, void *opaque)
{
  result_t          rc;
  texturing_task_t *task;

  task = opaque;

  rc = bitmap_save_png(NULL, &task->bm, path);
  if (rc == result_OK)
    task->last_saveas = task->png_saveas;

  return rc;
}

/* wuss_saveas_bitmap_fn_t: opaque is the texturing_task_t; sends one tile */
static result_t texturing_send_bitmap(bitmap_t **out, void *opaque)
{
  return bitmap_convert(NULL, &((texturing_task_t *) opaque)->bm,
                        pixelfmt_rgba8888, out);
}

/* taskapp_data_load_fn_t: open the graph at path in new instance task, in
 * place of its first one. Its graph window is not open yet. */
static result_t texturing_open(texturing_task_t *task, const char *path)
{
  result_t     rc;
  nodegraph_t *graph;
  nodegraph_t *old;
  char         message[DPTLIB_MAXPATH + 96];

  rc = texturing_load(path, &task->ctx, texturing_effects_set, task, &graph);
  if (rc == result_OK)
  {
    texturing_unbind_all(task);
    texturing_ramp_close(task);
    texturing_prompt_close(task);
    old           = task->graph;
    task->graph   = graph;
    task->colours = nodegraph_NONE;
    task->output  = texturing_find(task, TEXTURING_NODE_OUTPUT,
                                   TEXTURING_NODE_OUTPUT + 1);
    nodegraph_destroy(old);
    rc = texturing_update(task);
  }
  if (rc != result_OK)
  {
    snprintf(message, sizeof(message), "'%s' will not open: %s.",
             path_leaf(path), wuss_result_string(rc));
    taskapp_report(task->base.wuss, "Texturing", message);
    wuss_task_destroy(task->base.delegate);
    return rc;
  }

  taskapp_set_path(&task->base, path);
  task->modified = false;
  texturing_title(task);

  return result_OK;
}

/* taskapp_desc_t::modified: instance is the texturing_task_t */
static bool texturing_modified(void *instance)
{
  return ((texturing_task_t *) instance)->modified;
}

static result_t texturing_init(texturing_task_t *task)
{
  result_t       rc;
  int            i, g;
  filetype_t     type;
  wuss_window_t *win;

  task->ctx.pixels = task->pixels;
  task->ctx.effect = texturing_effect;
  task->ctx.forget = texturing_forget;
  rng_seed(&task->rng, TEXTURING_SEED);
  task->dithering   = screen_DITHER_BLUE_NOISE;
  task->output      = nodegraph_NONE;
  task->colours     = nodegraph_NONE;
  task->ramp_node   = nodegraph_NONE;
  task->prompt_node = nodegraph_NONE;
  task->snap        = 1;

  rc = bitmap_init(NULL, &task->bm, SIZE2D(TEXTURING_SIZE, TEXTURING_SIZE),
                   pixelfmt_rgba8888, TEXTURING_SIZE * 4, NULL,
                   task->pixels);
  if (rc != result_OK)
    return rc;

  rc = nodegraph_create(NULL, &task->graph);
  if (rc != result_OK)
    return rc;

  rc = texturing_rechain(task, TEXTURING_KIND_CLOUDS, NULL,
                         (const texturing_tone_t *)
                         texturing_defaults[TEXTURING_NODE_TONE],
                         TEXTURING_SCHEME_SKY);
  if (rc != result_OK)
    return rc;

  rc = task_window_create(task->base.delegate,
                          SIZE2D(TEXTURING_SIZE * TEXTURING_REPEAT,
                                 TEXTURING_SIZE * TEXTURING_REPEAT),
                          "Texturing", &task->base.window);
  if (rc != result_OK)
    return rc;

  /* see texturing_mouse */
  wuss_window_set_pointer(task->base.window, wuss_POINTER_SHAPE_GRAB);

  /* Save, View's Display, then the texture's own rows (Graph, Presets,
   * Mutate, Randomise): mostly commands, so divided off, as
   * menu-standard.md has it */
  type = filetype_from_riscos(filetype_RISCOS_TEXTURE);
  wuss_saveas_set_filetype(task->base.saveas, &type);
  rc = snapshot_saveas_create(task->base.wuss, "texture.png",
                              texturing_save_png, task, &task->png_saveas);
  if (rc != result_OK)
    return rc;
  wuss_saveas_set_bitmap_fn(task->png_saveas, texturing_send_bitmap);
  task->last_saveas = task->base.saveas;

  WUSS_MENU_ITEM(task->save_items, TEXTURING_SAVE_GRAPH, "Graph",
                 wuss_MENU_ITEM_NONE);
  wuss_saveas_attach(task->base.saveas,
                     &task->save_items[TEXTURING_SAVE_GRAPH]);
  WUSS_MENU_ITEM(task->save_items, TEXTURING_SAVE_IMAGE, "Image",
                 wuss_MENU_ITEM_NONE);
  wuss_saveas_attach(task->png_saveas,
                     &task->save_items[TEXTURING_SAVE_IMAGE]);
  WUSS_MENU_TITLE(task->save_menu, "Save", task->save_items,
                  TEXTURING_SAVE__LIMIT);
  WUSS_MENU_ITEM_MENU(task->menu_items, TEXTURING_MENU_SAVE, "Save",
                      wuss_MENU_ITEM_NONE, &task->save_menu);
  task->menu_items[TEXTURING_MENU_SAVE].shortcut = "F3";

  displaymenu_init(&task->display, task->dithering);
  WUSS_MENU_ITEM_MENU(task->menu_items, TEXTURING_MENU_DISPLAY, "Display",
                      wuss_MENU_ITEM_NONE, &task->display.menu);

  WUSS_MENU_ITEM(task->menu_items, TEXTURING_MENU_GRAPH, "Graph",
                 wuss_MENU_ITEM_DASHED);

  for (i = 0; i < TEXTURING_NSCHEMES; i++)
    WUSS_MENU_ITEM(task->scheme_items, i, texturing_schemes[i].name,
                   wuss_MENU_ITEM_NONE);
  WUSS_MENU_TITLE(task->stepped_menu, "Stepped", task->scheme_items,
                  TEXTURING_NSTEPPED);
  WUSS_MENU_TITLE(task->smooth_menu, "Smooth",
                  task->scheme_items + TEXTURING_NSTEPPED,
                  TEXTURING_NSCHEMES - TEXTURING_NSTEPPED);
  WUSS_MENU_ITEM_MENU(task->depth_items, 0, "Stepped", wuss_MENU_ITEM_NONE,
                      &task->stepped_menu);
  WUSS_MENU_ITEM_MENU(task->depth_items, 1, "Smooth", wuss_MENU_ITEM_NONE,
                      &task->smooth_menu);
  WUSS_MENU_TITLE(task->scheme_menu, "Colours", task->depth_items, 2);

  for (i = 0; i < texturing_npresets; i++)
    WUSS_MENU_ITEM(task->preset_items, i, texturing_presets[i].name,
                   wuss_MENU_ITEM_NONE);
  WUSS_MENU_TITLE(task->preset_menu, "Presets", task->preset_items,
                  texturing_npresets);
  WUSS_MENU_ITEM_MENU(task->menu_items, TEXTURING_MENU_PRESETS, "Presets",
                      wuss_MENU_ITEM_NONE, &task->preset_menu);

  WUSS_MENU_ITEM_SHORTCUT(task->menu_items, TEXTURING_MENU_MUTATE, "Mutate",
                          wuss_MENU_ITEM_NONE, "M");

  WUSS_MENU_ITEM_SHORTCUT(task->menu_items, TEXTURING_MENU_RANDOMISE,
                          "Randomise", wuss_MENU_ITEM_NONE, "^R");

  WUSS_MENU_TITLE(task->base.menu, "Texturing", task->menu_items,
                  NELEMS(task->menu_items));

  for (g = 0; g < TEXTURING_NGROUPS; g++)
  {
    for (i = 0; i < texturing_add_groups[g].nkinds; i++)
      WUSS_MENU_ITEM(task->group_items[g], i,
                     texturing_node_names[texturing_add_groups[g].kinds[i]],
                     wuss_MENU_ITEM_NONE);
    WUSS_MENU_TITLE(task->group_menus[g], texturing_add_groups[g].name,
                    task->group_items[g], texturing_add_groups[g].nkinds);
    WUSS_MENU_ITEM_MENU(task->add_items, g, texturing_add_groups[g].name,
                        wuss_MENU_ITEM_NONE, &task->group_menus[g]);
  }
  WUSS_MENU_TITLE(task->add_menu, "Add", task->add_items, TEXTURING_NGROUPS);
  WUSS_MENU_ITEM_MENU(task->graph_items, TEXTURING_GRAPH_ADD, "Add",
                      wuss_MENU_ITEM_NONE, &task->add_menu);
  WUSS_MENU_ITEM_SHORTCUT(task->graph_items, TEXTURING_GRAPH_DUPLICATE,
                          "Duplicate", wuss_MENU_ITEM_NONE, "^D");
  WUSS_MENU_ITEM_SHORTCUT(task->graph_items, TEXTURING_GRAPH_DELETE,
                          "Delete", wuss_MENU_ITEM_NONE, "DEL");
  WUSS_MENU_ITEM_SHORTCUT(task->graph_items, TEXTURING_GRAPH_DELETE_UNUSED,
                          "Delete disconnected", wuss_MENU_ITEM_NONE, "^DEL");
  WUSS_MENU_ITEM_SHORTCUT(task->graph_items, TEXTURING_GRAPH_MUTE,
                          "Mute", wuss_MENU_ITEM_DASHED, "M");
  WUSS_MENU_ITEM_SHORTCUT(task->graph_items, TEXTURING_GRAPH_SNAP,
                          "Snap to grid", wuss_MENU_ITEM_DASHED, "S");
  WUSS_MENU_ITEM_SHORTCUT(task->graph_items, TEXTURING_GRAPH_TIDY,
                          "Tidy", wuss_MENU_ITEM_NONE, "T");
  WUSS_MENU_TITLE(task->graph_menu, "Graph", task->graph_items,
                  TEXTURING_GRAPH__LIMIT);

  for (i = 0; i < TEXTURING_NCONFS; i++)
  {
    rc = confdlg_create(&task->confs[i], &task->base, &texturing_confs[i],
                        task->scratch);
    if (rc != result_OK)
      return rc;
  }

  win = wuss_dialogue_window(task->confs[TEXTURING_NODE_TONE].dialogue);
  wuss_window_set_title(win, "Tone");
  win = wuss_dialogue_window(task->confs[TEXTURING_NODE_BLEND].dialogue);
  wuss_window_set_title(win, "Blend");
  win = wuss_dialogue_window(task->confs[TEXTURING_NODE_FILL].dialogue);
  wuss_window_set_title(win, "Fill");
  win = wuss_dialogue_window(task->confs[TEXTURING_NODE_MATHS].dialogue);
  wuss_window_set_title(win, "Maths");
  win = wuss_dialogue_window(task->confs[TEXTURING_NODE_CURVE].dialogue);
  wuss_window_set_title(win, "Curve");
  win = wuss_dialogue_window(task->confs[TEXTURING_NODE_RELIEF].dialogue);
  wuss_window_set_title(win, "Relief");
  win = wuss_dialogue_window(task->confs[TEXTURING_NODE_WARP].dialogue);
  wuss_window_set_title(win, "Warp");
  win = wuss_dialogue_window(task->confs[TEXTURING_NODE_MOVE].dialogue);
  wuss_window_set_title(win, "Move");
  win = wuss_dialogue_window(task->confs[TEXTURING_NODE_CAUSTICS].dialogue);
  wuss_window_set_title(win, "Caustics");
  win = wuss_dialogue_window(task->confs[TEXTURING_NODE_EROSION].dialogue);
  wuss_window_set_title(win, "Erosion");
  win = wuss_dialogue_window(task->confs[TEXTURING_NODE_WIND].dialogue);
  wuss_window_set_title(win, "Wind");
  win = wuss_dialogue_window(task->confs[TEXTURING_NODE_SEAMLESS].dialogue);
  wuss_window_set_title(win, "Seamless");
  win = wuss_dialogue_window(task->confs[TEXTURING_NODE_NORMALS].dialogue);
  wuss_window_set_title(win, "Normals");
  win = wuss_dialogue_window(task->confs[TEXTURING_NODE_REGIONS].dialogue);
  wuss_window_set_title(win, "Regions");

  /* the starting texture is no change */
  task->modified = false;
  texturing_title(task);

  return result_OK;
}

result_t texturing_app_create(wuss_t *wuss)
{
  static const unsigned short opens[] = { filetype_RISCOS_TEXTURE, 0 };

  static const taskapp_desc_t desc =
  {
    .name          = "Texturing",
    .purpose       = "Tileable procedural textures",
    .data_load     = (taskapp_data_load_fn_t) texturing_open,
    .opens         = opens,
    .instance_size = sizeof(texturing_task_t),
    .init          = (taskapp_init_fn_t) texturing_init,
    .handle        = texturing_handle,
    .flags         = taskapp_desc_FLAG_ALL_WINDOWS, /* the graph window takes
                                                     * clicks and keys too */
    .save_name     = "untitled.texture",
    .save          = texturing_save_graph,
    .modified      = texturing_modified
  };

  return taskapp_install(wuss, &desc);
}

#endif /* WUSS_APP */
