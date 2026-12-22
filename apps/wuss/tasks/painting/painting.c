/* wuss/tasks/painting/painting.c -- basic painting task */

#ifdef WUSS_APP

#include <limits.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#ifdef FORTIFY
#include "fortify/fortify.h"
#endif

#include "base/utils.h"
#include "framebuf/effects.h"
#include "framebuf/screen.h"
#include "geom/box.h"
#include "io/path.h"
#include "utils/rng.h"

#include "painting.h"
#include "painting-bars.h"
#include "painting-new.h"
#include "painting-tools.h"
#include "../common/taskapp.h"
#include "../common/common.h"

#define PAINTING_CANVAS_W 640
#define PAINTING_CANVAS_H 480
#define PAINTING_VIEW_W   400 /* initial visible size of the canvas window */
#define PAINTING_VIEW_H   300

#define PAINTING_ANTS_IDLES 6 /* idles between steps of the marching ants */
#define PAINTING_GRID_ZOOM  6 /* least zoom showing the pixel grid */

/* one "Scale view" dialogue for every instance */
static displaymenu_scale_t painting_scaleview;

static void painting_title(painting_task_t *pt);

/* the greatest scale in percent whose scaled stage and blitter offsets stay
 * within int range: each tile keeps off * 100 inside INT_MAX for
 * screen_copy_bitmap_scaled, and up to 3x3 tiles plus stage furniture fit
 * inside INT_MAX */
static int painting_max_scale(const painting_task_t *pt)
{
  const bitmap_t *bm;
  int             fixed_w, fixed_h;
  int             lim_w, lim_h;
  int64_t         max_w, max_h;
  int64_t         s;

  bm = paintingdoc_bitmap(pt->doc);
  stage_get_fixed(&pt->stagecfg, &fixed_w, &fixed_h);
  lim_w = MIN(INT_MAX / 100, (INT_MAX - fixed_w) / 3);
  lim_h = MIN(INT_MAX / 100, (INT_MAX - fixed_h) / 3);
  max_w = ((int64_t) lim_w * 100) / bm->size.w;
  max_h = ((int64_t) lim_h * 100) / bm->size.h;
  s     = MIN(max_w, max_h);

  return (int) CLAMP(s, (int64_t) wuss_SCALEVIEW_MIN,
                     (int64_t) wuss_SCALEVIEW_MAX);
}

/* lay out the stage around the canvas at scale into boxes, without mutating
 * pt. Rejects dimensions whose scaled tiles or stage would overflow int. */
static result_t painting_stage_layout(const painting_task_t *pt,
                                      int                    scale,
                                      stagebox_t            *boxes,
                                      size_t                *nboxes,
                                      point_t               *page,
                                      size2d_t              *out)
{
  const bitmap_t *bm;
  int             fixed_w, fixed_h;
  int             n;
  int64_t         tw, th;
  int64_t         cw, ch;
  size2d_t        sz;

  /* tiled, the content is the canvas with a copy on every side */
  bm = paintingdoc_bitmap(pt->doc);
  stage_get_fixed(&pt->stagecfg, &fixed_w, &fixed_h);
  n  = (pt->symmetry & (1u << PAINTING_SYM_TILED)) ? 3 : 1;
  tw = ((int64_t) bm->size.w * scale + 99) / 100;
  th = ((int64_t) bm->size.h * scale + 99) / 100;
  cw = tw * n;
  ch = th * n;
  if (tw > INT_MAX / 100 || th > INT_MAX / 100 ||
      cw > INT_MAX - fixed_w || ch > INT_MAX - fixed_h)
    return result_BAD_ARG;

  stage_generate(&pt->stagecfg, 0, 0, (int) cw, (int) ch,
                 &sz.w, &sz.h, boxes, nboxes);
  if (page != NULL)
    *page = POINT(boxes[0].box.x0 + (int) tw * (n / 2),
                  sz.h - boxes[0].box.y1 + (int) th * (n / 2)); /* content */
  *out = sz;

  return result_OK;
}

/* lay out the stage around the canvas, at its smallest, into boxes, noting
 * where the canvas lands. The stage lays out with y up, so flip it. Returns
 * the stage's size, the window's document */
static size2d_t painting_stage(painting_task_t *pt,
                               stagebox_t      *boxes,
                               size_t          *nboxes)
{
  size2d_t sz;

  sz      = SIZE2D(1, 1);
  *nboxes = 0;
  if (painting_stage_layout(pt, pt->scale, boxes, nboxes, &pt->page,
                            &sz) != result_OK)
    (void) painting_stage_layout(pt, painting_max_scale(pt), boxes,
                                 nboxes, &pt->page, &sz);

  return sz;
}

/* as painting_stage, for its size alone */
static size2d_t painting_stage_size(painting_task_t *pt)
{
  stagebox_t boxes[stage_MAX_BOXES];
  size_t     nboxes;

  return painting_stage(pt, boxes, &nboxes);
}

/* size the canvas window's document to the stage, shrinking the window to
 * it if that is smaller than the usual view */
static result_t painting_fit(painting_task_t *pt)
{
  result_t rc;
  int      max_scale;
  size2d_t size;
  int      w, h;

  max_scale = painting_max_scale(pt);
  if (pt->scale > max_scale)
  {
    pt->scale = max_scale;
    painting_title(pt);
    if (pt == painting_scaleview.owner)
      (void) wuss_scaleview_set_percent(pt->scaleview, pt->scale);
  }

  size = painting_stage_size(pt);

  rc = wuss_window_set_doc(pt->base.window, size);
  if (rc != result_OK)
    return rc;

  w = MIN(size.w, PAINTING_VIEW_W);
  h = MIN(size.h, PAINTING_VIEW_H);
  return wuss_window_resize(pt->base.window, SIZE2D(w, h));
}

/* ----------------------------------------------------------------------- */

/* title the canvas window "LEAF at N%: Painting", starred while edited */
static void painting_title(painting_task_t *pt)
{
  if (pt->base.window == NULL)
    return;

  task_set_doc_title(pt->base.window,
                     pt->base.path[0] ? path_leaf(pt->base.path) : "<Untitled>",
                     "Painting", paintingdoc_is_edited(pt->doc),
                     pt->scale);
}

/* the document is now the file at path */
static void painting_set_path(painting_task_t *pt, const char *path)
{
  taskapp_set_path(&pt->base, path);
}

/* wuss_saveas_save_fn_t: opaque is the painting_task_t */
static result_t painting_saveas_save(const char *path, void *opaque)
{
  result_t         rc;
  painting_task_t *pt;

  pt = opaque;

  rc = bitmap_save_png(NULL, paintingdoc_bitmap(pt->doc), path);
  if (rc != result_OK)
    return rc;

  painting_set_path(pt, path);
  paintingdoc_set_saved(pt->doc);
  painting_title(pt);

  return result_OK;
}

/* wuss_saveas_bitmap_fn_t: opaque is the painting_task_t; a copy for another
 * task, so the document stays unsaved */
static result_t painting_saveas_bitmap(bitmap_t **out, void *opaque)
{
  painting_task_t *pt;

  pt = opaque;

  return bitmap_convert(NULL, paintingdoc_bitmap(pt->doc), pixelfmt_rgba8888,
                        out);
}

/* taskapp_desc_t::modified: instance is the painting_task_t */
static bool painting_modified(void *instance)
{
  painting_task_t *pt;

  pt = instance;

  return pt->doc != NULL && paintingdoc_is_edited(pt->doc);
}

/* load the PNG or JPEG at path as the canvas, shrinking the window to the
 * image's stage if that is smaller than the usual view. A file that is no
 * image is tried as a .hex palette. A failure keeps the current canvas and
 * palette */
static result_t painting_load(painting_task_t *pt, const char *path)
{
  result_t rc;

  pt->held = 0; /* abandon any stroke in progress */

  /* ponytail: sniffs by trying both loaders rather than by extension, since
   * RISC OS leaves carry none. Match on filetype if more formats arrive */
  rc = paintingdoc_load(pt->doc, path);
  if (rc != result_OK)
    return painting_palette_load(pt, path) == result_OK ? result_OK : rc;

  painting_set_path(pt, path);
  painting_title(pt);
  painting_layers_changed(pt);

  return painting_fit(pt);
}

static wuss_scaleview_choice_fn_t painting_scaleview_choice;
static paintingnew_accept_fn_t    painting_resize_accept;
static promptbox_fill_fn_t        painting_feather_fill;
static promptbox_accept_fn_t      painting_feather_accept;

/* the Transform submenu's rows, in orient_t order */
static const char *const painting_xform_names[orient__LIMIT] =
{
  "Flip horizontally",
  "Flip vertically",
  "Rotate right",
  "Rotate left",
  "Rotate 180"
};

/* their shortcuts, as Aseprite's for the flips */
static const char *const painting_xform_keys[orient__LIMIT] =
{
  WUSS_MENU_SHIFT "H",
  WUSS_MENU_SHIFT "V",
  WUSS_MENU_SHIFT "R",
  WUSS_MENU_SHIFT "L",
  NULL
};

/* the Grid submenu's rows and their cells in canvas pixels, 0 for none */
static const char *const painting_grid_names[PAINTING_GRID__COUNT] =
{
  "Off", "8x8", "16x16", "32x32"
};
static const int painting_grid_sizes[PAINTING_GRID__COUNT] = { 0, 8, 16, 32 };

/* the View submenu's bar rows */
static const char *const painting_view_names[PAINTING_VIEW_GRID] =
{
  "Toolbox", "Size bar", "Option bar", "Layers bar"
};

/* the Channels submenu's rows and each one's bits in a bgra8888 pixel */
static const char *const painting_chan_names[PAINTING_CHAN__COUNT] =
{
  "Red", "Green", "Blue", "Alpha"
};
static const uint32_t painting_chan_bits[PAINTING_CHAN__COUNT] =
{
  0x00FF0000u, 0x0000FF00u, 0x000000FFu, 0xFF000000u
};

/* the Scale submenu's rows, as a percentage */
static const char *const painting_scale_names[PAINTING_SCALE__COUNT] =
{
  "50%", "200%", "300%", "400%"
};
static const int painting_scales[PAINTING_SCALE__COUNT] = { 50, 200, 300, 400 };

/* the canvas's size scaled by row of the Scale submenu, at least a pixel */
static size2d_t painting_scaled_size(painting_task_t *pt, int row)
{
  size2d_t size;

  size = paintingdoc_bitmap(pt->doc)->size;
  return SIZE2D(MAX(size.w * painting_scales[row] / 100, 1),
                MAX(size.h * painting_scales[row] / 100, 1));
}

/* the pixel clipboard, shared by every canvas so pixels copy between them,
 * and the number of canvases, the last of which empties it */
static paintingdoc_clip_t painting_clip;
static int                painting_docs;

/* the canvas ran out of memory, and carries on without what it lacked */
static void painting_oom(void *opaque)
{
  wuss_oom(opaque);
}

/* build the canvas and its windows; on failure the caller reaps the task */
static result_t painting_build(painting_task_t            *task,
                               const paintingnew_params_t *params)
{
  result_t        rc;
  wuss_task_t    *delegate;
  const colour_t *desktop;
  int             ndesktop;
  colour_t        depth_pal[PAINTING_PALETTE_MAX];
  int             ndepth;
  wuss_place_t    place;
  size2d_t        stage;
  int             i;
  filetype_t      text;

  delegate = task->base.delegate;

  task->fg   = params->fg;
  task->bg   = params->bg;
  task->tool = painting_TOOL_PENCIL;
  rng_seed(&task->rng, 1);
  task->size       = 1; /* the pencil's */
  task->other_size = 3;
  task->density   = 20; /* about the old fixed dusting */
  task->rate      = 100;
  task->edge      = 100;
  task->wander    = 100;
  task->tolerance = 16;
  task->perfect   = 1;
  task->dithering = screen_DITHER_NEAREST; /* painted colours stay exact */
  task->scale     = 100;
  task->channels  = (1u << PAINTING_CHAN__COUNT) - 1;

  /* the palette starts as a copy of the desktop's, then is the document's */
  task->swatches.columns = OB_SWATCHES;
  task->swatches.gap     = OB_SWATCH_GAP;
  task->swatches.outline = 1;
  desktop = wuss_get_palette(task->base.wuss, &ndesktop);
  ndepth  = paintingdoc_depth_palette(params->depth, depth_pal);
  if (ndepth > 0)
    painting_palette_set(task, depth_pal, ndepth);
  else
    painting_palette_set(task, desktop, ndesktop);

  rc = paintingdoc_create_filled(params->size, params->bg, &task->doc);
  if (rc != result_OK)
    return rc;
  paintingdoc_set_depth(task->doc, params->depth);
  paintingdoc_set_oom(task->doc, painting_oom, task->base.wuss);
  painting_docs++;

  stageconfig_init(&task->stagecfg);
  task->stagecfg.pasteboard_min = 128;
  task->stagecfg.margin = 1;

  stage = painting_stage_size(task);

  /* room for the toolbox on the left and the option bar below, which share
   * the canvas's outline */
  place          = task_place;
  place.extra.x0 = TB_W + 1;
  place.extra.x1 = LB_W + 1;
  place.extra.y1 = OB_H + 1;
  /* painting_redraw draws the stage and the canvas on it over the whole
   * content area */
  rc = wuss_window_create_at(delegate,
                             &place,
                             SIZE2D(MIN(stage.w, PAINTING_VIEW_W),
                                    MIN(stage.h, PAINTING_VIEW_H)),
                             "Painting",
                             wuss_WINDOW_DEFAULT | wuss_WINDOW_FOCUSABLE,
                             wuss_NO_BACKDROP,
                             stage,
                             SIZE2D(0, 0),
                             &task->base.window);
  if (rc != result_OK)
    return rc;

  /* toolbars on the canvas's left and bottom edges: they move, stack, hide
   * and close with the canvas, and pass the input focus to it. The toolbox
   * is nothing but icons */
  place = task_place_after(task->base.window);
  rc = wuss_window_create_at(delegate,
                             &place,
                             SIZE2D(TB_W, TB_H),
                             NULL,
                             wuss_WINDOW_NO_TITLEBAR | wuss_WINDOW_NO_REDRAW,
                             wuss_BACKDROP_COLOUR(wuss_COLOUR_WINDOW),
                             SIZE2D(TB_W, TB_H),
                             SIZE2D(0, 0),
                             &task->toolbox);
  /* toolbars align against the content without its panes, so drop the
   * toolbox to share its top outline with the size bar's bottom edge */
  if (rc == result_OK)
    rc = wuss_window_attach(task->toolbox, task->base.window, wuss_EDGE_LEFT,
                            wuss_ALIGN_TOP, SB_H(task->base.wuss) + 1);
  if (rc == result_OK)
    rc = wuss_window_create_at(delegate,
                               &place,
                               SIZE2D(OB_W, OB_H),
                               NULL,
                               wuss_WINDOW_NO_TITLEBAR,
                               wuss_BACKDROP_COLOUR(wuss_COLOUR_WINDOW),
                               SIZE2D(OB_W, OB_H),
                               SIZE2D(0, 0),
                               &task->optionbar);
  if (rc == result_OK)
    rc = wuss_window_attach(task->optionbar, task->base.window,
                            wuss_EDGE_BOTTOM, wuss_ALIGN_LEFT, 0);
  /* the layers bar at the foot of the right edge. Its size and extent fit
   * the layers there are */
  if (rc == result_OK)
    rc = wuss_window_create_at(delegate,
                               &place,
                               SIZE2D(LB_W, LB_H(task->base.wuss, 1)),
                               NULL,
                               wuss_WINDOW_NO_TITLEBAR,
                               wuss_BACKDROP_COLOUR(wuss_COLOUR_WINDOW),
                               SIZE2D(LB_W, LB_H(task->base.wuss, 1)),
                               SIZE2D(0, 0),
                               &task->layerbar);
  if (rc == result_OK)
    rc = wuss_window_attach(task->layerbar, task->base.window,
                            wuss_EDGE_RIGHT, wuss_ALIGN_BOTTOM, 0);
  /* the size bar is a pane across the top of the canvas, which is then
   * resized so that the view keeps its size below it */
  if (rc == result_OK)
    rc = wuss_window_create_at(delegate,
                               &place,
                               SIZE2D(SB_W, SB_H(task->base.wuss)),
                               NULL,
                               wuss_WINDOW_NO_TITLEBAR |
                               wuss_WINDOW_NO_OUTLINE  |
                               wuss_WINDOW_NO_REDRAW,
                               wuss_BACKDROP_COLOUR(wuss_COLOUR_WINDOW),
                               SIZE2D(SB_W, SB_H(task->base.wuss)),
                               SIZE2D(0, 0),
                               &task->sizebar);
  if (rc == result_OK)
    rc = wuss_window_attach_pane(task->sizebar, task->base.window,
                                 wuss_EDGE_TOP);
  if (rc == result_OK)
    rc = wuss_window_resize(task->base.window,
                            SIZE2D(MIN(stage.w, PAINTING_VIEW_W),
                                   MIN(stage.h, PAINTING_VIEW_H)));
  if (rc != result_OK)
    return rc;

  rc = painting_toolbar_icons(task);
  if (rc != result_OK)
    return rc;
  painting_layers_changed(task);

  rc = displaymenu_scale_get(&painting_scaleview, task->base.wuss,
                             painting_scaleview_choice, &task->scaleview);
  if (rc != result_OK)
    return rc;

  task->feather_radius = 4;
  rc = promptbox_create(task->base.wuss,
                        &task->sel_items[PAINTING_SEL_FEATHER],
                        "Feather", "Feather", painting_feather_fill,
                        painting_feather_accept, task, &task->feather);
  if (rc != result_OK)
    return rc;

  displaymenu_init(&task->display, task->dithering);
  displaymenu_add_scale(&task->display,
                        wuss_scaleview_window(task->scaleview));

  for (i = 0; i < PAINTING_VIEW_GRID; i++)
    WUSS_MENU_ITEM(task->view_items, i, painting_view_names[i],
                   wuss_MENU_ITEM_TICKED);
  for (i = 0; i < PAINTING_GRID__COUNT; i++)
    WUSS_MENU_ITEM(task->grid_items, i, painting_grid_names[i],
                   wuss_MENU_ITEM_NONE);
  WUSS_MENU_TITLE(task->grid_menu, "Grid", task->grid_items,
                  NELEMS(task->grid_items));
  wuss_menu_tick_exclusive(&task->grid_menu, 0);
  WUSS_MENU_ITEM_MENU(task->view_items, PAINTING_VIEW_GRID, "Grid",
                      wuss_MENU_ITEM_DASHED, &task->grid_menu);
  WUSS_MENU_ITEM(task->view_items, PAINTING_VIEW_TILED, "Tiled",
                 wuss_MENU_ITEM_NONE);
  WUSS_MENU_ITEM_MENU(task->view_items, PAINTING_VIEW_DISPLAY, "Display",
                      wuss_MENU_ITEM_NONE, &task->display.menu);
  WUSS_MENU_TITLE(task->view_menu, "View", task->view_items,
                  NELEMS(task->view_items));
  WUSS_MENU_ITEM_MENU(task->menu_items, PAINTING_MENU_VIEW, "View",
                      wuss_MENU_ITEM_NONE, &task->view_menu);

  taskapp_save_row(&task->base, task->menu_items, PAINTING_MENU_SAVE,
                   wuss_MENU_ITEM_NONE);

  WUSS_MENU_ITEM_SHORTCUT(task->edit_items, PAINTING_EDIT_UNDO, "Undo",
                          wuss_MENU_ITEM_NONE, "F8");
  WUSS_MENU_ITEM_SHORTCUT(task->edit_items, PAINTING_EDIT_REDO, "Redo",
                          wuss_MENU_ITEM_NONE, "F9");
  WUSS_MENU_ITEM_SHORTCUT(task->edit_items, PAINTING_EDIT_CUT, "Cut",
                          wuss_MENU_ITEM_DASHED, "^X");
  WUSS_MENU_ITEM_SHORTCUT(task->edit_items, PAINTING_EDIT_COPY, "Copy",
                          wuss_MENU_ITEM_NONE, "^C");
  WUSS_MENU_ITEM_SHORTCUT(task->edit_items, PAINTING_EDIT_PASTE, "Paste",
                          wuss_MENU_ITEM_DASHED, "^V");
  WUSS_MENU_ITEM_SHORTCUT(task->edit_items, PAINTING_EDIT_FILL, "Fill",
                          wuss_MENU_ITEM_NONE, "F");
  WUSS_MENU_ITEM_SHORTCUT(task->edit_items, PAINTING_EDIT_CLEAR, "Clear",
                          wuss_MENU_ITEM_NONE, "DEL");
  WUSS_MENU_TITLE(task->edit_menu, "Edit", task->edit_items,
                  NELEMS(task->edit_items));
  WUSS_MENU_ITEM_MENU(task->menu_items, PAINTING_MENU_EDIT, "Edit",
                      wuss_MENU_ITEM_NONE, &task->edit_menu);

  WUSS_MENU_ITEM_SHORTCUT(task->sel_items, PAINTING_SEL_ALL, "Select all",
                          wuss_MENU_ITEM_NONE, "^A");
  WUSS_MENU_ITEM_SHORTCUT(task->sel_items, PAINTING_SEL_NONE,
                          "Clear selection", wuss_MENU_ITEM_NONE, "^Z");
  WUSS_MENU_ITEM_SHORTCUT(task->sel_items, PAINTING_SEL_INVERT, "Invert",
                          wuss_MENU_ITEM_NONE, "^I");
  WUSS_MENU_ITEM_WINDOW(task->sel_items, PAINTING_SEL_FEATHER, "Feather",
                        wuss_MENU_ITEM_PRE_OPEN,
                        promptbox_window(task->feather));
  WUSS_MENU_ITEM_SHORTCUT(task->sel_items, PAINTING_SEL_EDIT_MASK,
                          "Edit mask", wuss_MENU_ITEM_NONE, "T");
  WUSS_MENU_ITEM(task->sel_items, PAINTING_SEL_HARD, "Hard",
                 wuss_MENU_ITEM_DASHED | wuss_MENU_ITEM_TICKED);
  WUSS_MENU_ITEM(task->sel_items, PAINTING_SEL_SOFT, "Soft",
                 wuss_MENU_ITEM_NONE);
  WUSS_MENU_TITLE(task->sel_menu, "Selection", task->sel_items,
                  NELEMS(task->sel_items));
  WUSS_MENU_ITEM_MENU(task->menu_items, PAINTING_MENU_SELECTION, "Selection",
                      wuss_MENU_ITEM_NONE, &task->sel_menu);

  for (i = 0; i < PAINTING_CHAN__COUNT; i++)
    WUSS_MENU_ITEM(task->chan_items, i, painting_chan_names[i],
                   wuss_MENU_ITEM_TICKED);
  WUSS_MENU_TITLE(task->chan_menu, "Channels", task->chan_items,
                  NELEMS(task->chan_items));
  WUSS_MENU_ITEM_MENU(task->menu_items, PAINTING_MENU_CHANNELS, "Channels",
                      wuss_MENU_ITEM_NONE, &task->chan_menu);

  rc = paintingnew_create(&task->resize, task->base.wuss, "Canvas size",
                          "Resize", 0, painting_resize_accept, task);
  if (rc != result_OK)
    return rc;

  for (i = 0; i < orient__LIMIT; i++)
    WUSS_MENU_ITEM_SHORTCUT(task->xform_items, i, painting_xform_names[i],
                            wuss_MENU_ITEM_NONE, painting_xform_keys[i]);
  WUSS_MENU_ITEM(task->xform_items, PAINTING_XFORM_CROP, "Crop to selection",
                 wuss_MENU_ITEM_DASHED);
  WUSS_MENU_ITEM(task->xform_items, PAINTING_XFORM_TRIM, "Trim",
                 wuss_MENU_ITEM_NONE);
  for (i = 0; i < PAINTING_SCALE__COUNT; i++)
    WUSS_MENU_ITEM(task->scale_items, i, painting_scale_names[i],
                   wuss_MENU_ITEM_NONE);
  WUSS_MENU_TITLE(task->scale_menu, "Scale", task->scale_items,
                  NELEMS(task->scale_items));
  WUSS_MENU_ITEM_MENU(task->xform_items, PAINTING_XFORM_SCALE, "Scale",
                      wuss_MENU_ITEM_NONE, &task->scale_menu);
  WUSS_MENU_ITEM_WINDOW(task->xform_items, PAINTING_XFORM_SIZE, "Canvas size",
                        wuss_MENU_ITEM_PRE_OPEN,
                        paintingnew_window(task->resize));
  WUSS_MENU_TITLE(task->xform_menu, "Transform", task->xform_items,
                  NELEMS(task->xform_items));
  WUSS_MENU_ITEM_MENU(task->menu_items, PAINTING_MENU_TRANSFORM, "Transform",
                      wuss_MENU_ITEM_NONE, &task->xform_menu);

  text = filetype_from_riscos(filetype_RISCOS_TEXT);
  rc   = wuss_saveas_create(task->base.wuss, &text, "palette.hex",
                            painting_palette_save, task, &task->pal_saveas);
  if (rc != result_OK)
    return rc;

  WUSS_MENU_ITEM(task->pal_items, PAINTING_PAL_ADD, "Add foreground",
                 wuss_MENU_ITEM_NONE);
  WUSS_MENU_ITEM(task->pal_items, PAINTING_PAL_EDIT, "Edit colour",
                 wuss_MENU_ITEM_NONE);
  WUSS_MENU_ITEM(task->pal_items, PAINTING_PAL_REMOVE, "Remove colour",
                 wuss_MENU_ITEM_NONE);
  WUSS_MENU_ITEM(task->pal_items, PAINTING_PAL_DESKTOP, "Desktop palette",
                 wuss_MENU_ITEM_DASHED);

  /* the palettes bundled with the Palette task, a submenu per size. A
   * missing directory leaves the submenu empty */
  palette_groups_build(&task->pals, wuss_get_resources(task->base.wuss));
  for (i = 0; i < task->pals.ngroups; i++)
    WUSS_MENU_ITEM_MENU(task->pal_load_items, i, task->pals.groups[i].title,
                        wuss_MENU_ITEM_NONE, &task->pals.groups[i].menu);
  WUSS_MENU_TITLE(task->pal_load_menu, "Load", task->pal_load_items,
                  task->pals.ngroups);
  WUSS_MENU_ITEM_MENU(task->pal_items, PAINTING_PAL_LOAD, "Load palette",
                      task->pals.ngroups ? wuss_MENU_ITEM_NONE :
                      wuss_MENU_ITEM_DISABLED, &task->pal_load_menu);
  WUSS_MENU_ITEM(task->pal_items, PAINTING_PAL_SAVE, "Save palette",
                 wuss_MENU_ITEM_NONE);
  wuss_saveas_attach(task->pal_saveas, &task->pal_items[PAINTING_PAL_SAVE]);
  WUSS_MENU_TITLE(task->pal_menu, "Palette", task->pal_items,
                  NELEMS(task->pal_items));
  WUSS_MENU_ITEM_MENU(task->menu_items, PAINTING_MENU_PALETTE, "Palette",
                      wuss_MENU_ITEM_NONE, &task->pal_menu);

  WUSS_MENU_TITLE(task->base.menu, "Painting", task->menu_items,
                  NELEMS(task->menu_items));

  painting_title(task); /* "<Untitled>: Painting" */

  return result_OK;
}

/* the New dialogue: made when first wanted, as a child of the app's task so
 * Quit takes it too, which also clears this */
static struct
{
  paintingnew_t *painting_new;
}
g;

static result_t painting_create(wuss_t *wuss, void **out);
static result_t painting_new_dialogue(wuss_t *wuss);
static wuss_window_fn_t painting_handle;

const taskapp_desc_t painting_desc =
{
  .name          = "Painting",
  .purpose       = "Basic painting",
  .create        = painting_create,
  .data_load     = (taskapp_data_load_fn_t) painting_load,
  .new_dialogue  = painting_new_dialogue,
  .instance_size = sizeof(painting_task_t),
  .handle        = painting_handle,
  .flags         = taskapp_desc_FLAG_ALL_WINDOWS, /* the toolbars take
                                                   * clicks too */
  .save_name     = "painting.png",
  .save          = painting_saveas_save,
  .save_bitmap   = painting_saveas_bitmap,
  .modified      = painting_modified,
  .edits         = taskapp_image_types
};

/* as painting_create, but with a canvas of the given size and colour */
static result_t painting_create_with(wuss_t                     *wuss,
                                     const paintingnew_params_t *params,
                                     void                      **out)
{
  result_t         rc;
  void            *instance;
  painting_task_t *task;

  rc = taskapp_instance_create(wuss, &painting_desc, &instance);
  if (rc != result_OK)
    return rc;

  task = instance;

  rc = painting_build(task, params);
  if (rc != result_OK)
  {
    wuss_task_destroy(task->base.delegate); /* its QUIT frees the block */
    return rc;
  }

  if (out)
    *out = task;

  return result_OK;
}

static result_t painting_create(wuss_t *wuss, void **out)
{
  paintingnew_params_t params;

  params.size = SIZE2D(PAINTING_CANVAS_W, PAINTING_CANVAS_H);
  params.bg   = colour_rgb(0xFF, 0xFF, 0xFF);
  params.fg   = colour_rgb(0x00, 0x00, 0x00);
  params.depth = 32;

  return painting_create_with(wuss, &params, out);
}

/* taskapp_spawn_fn_t: param is the dialogue's paintingnew_params_t */
static result_t painting_spawn_new(wuss_t *wuss, void *param, void **out)
{
  NOT_USED(out);

  return painting_create_with(wuss, param, NULL);
}

/* paintingnew_accept_fn_t: opaque is the wuss_t */
static result_t painting_accept_new(const paintingnew_params_t *params,
                                    void                       *opaque)
{
  return taskapp_spawn(opaque, &painting_desc, painting_spawn_new,
                       (void *) params, NULL);
}

static result_t painting_new_dialogue(wuss_t *wuss)
{
  result_t rc;

  if (g.painting_new == NULL)
  {
    rc = paintingnew_create(&g.painting_new, wuss, "New Painting", "Create",
                            1, painting_accept_new, wuss);
    if (rc != result_OK)
      return rc;
  }

  return paintingnew_open(g.painting_new);
}

result_t painting_app_create(wuss_t *wuss)
{
  return taskapp_install(wuss, &painting_desc);
}

/* ----------------------------------------------------------------------- */

/* the stage around the canvas: everything but its content box */
static void painting_redraw_stage(painting_task_t *pt,
                                  screen_t        *scr,
                                  const box_t     *bounds,
                                  int              ox,
                                  int              oy)
{
  stagebox_t boxes[stage_MAX_BOXES];
  size_t     nboxes;
  size2d_t   sz;
  size_t     i;
  colour_t   colour;
  box_t      b;
  int        rx, ry;

  sz = painting_stage(pt, boxes, &nboxes);

  for (i = 0; i < nboxes; i++)
  {
    switch (boxes[i].kind)
    {
    case stageboxkind_CONTENT:    continue;
    case stageboxkind_STROKE:     colour = colour_rgb(0, 0, 0);       break;
    case stageboxkind_SHADOW:     colour = colour_rgb(96, 96, 96);    break;
    case stageboxkind_MARGIN:     colour = colour_rgb(255, 255, 255); break;
    default:                      colour = colour_rgb(192, 192, 192); break;
    }

    b = (box_t) { ox + boxes[i].box.x0, oy + sz.h - boxes[i].box.y1,
                  ox + boxes[i].box.x1, oy + sz.h - boxes[i].box.y0 };
    screen_fill_rects(scr, &b, 1, colour);
  }

  /* if the window's content ever exceeds the stage, fill the excess strip
   * with pasteboard grey so wuss_NO_BACKDROP never leaves unpainted pixels */
  rx = ox + sz.w;
  if (rx < bounds->x1)
  {
    b = (box_t) { MAX(rx, bounds->x0), bounds->y0, bounds->x1, bounds->y1 };
    screen_fill_rects(scr, &b, 1, colour_rgb(192, 192, 192));
  }
  ry = oy + sz.h;
  if (ry < bounds->y1)
  {
    b = (box_t) { bounds->x0, MAX(ry, bounds->y0), bounds->x1, bounds->y1 };
    screen_fill_rects(scr, &b, 1, colour_rgb(192, 192, 192));
  }
}

/* a line along each edge between cells step canvas pixels square, laid from
 * the canvas's top left at scale percent, that falls in bounds */
static void painting_draw_grid(screen_t    *scr,
                               const box_t *bounds,
                               const box_t *canvas,
                               size2d_t     size,
                               int          step,
                               int          scale,
                               colour_t     colour)
{
  box_t clip;
  int   unit;
  int   dx0, dx1, i0, max_i, i1, i, x;
  int   dy0, dy1, y;

  if (box_intersection(bounds, canvas, &clip))
    return; /* none of the canvas is in bounds */

  unit  = step * scale;
  dx0   = clip.x0 - canvas->x0;
  dx1   = clip.x1 - 1 - canvas->x0;
  i0    = dx0 > 0 ? ((dx0 - 1) * 100) / unit + 1 : 1;
  max_i = (size.w - 1) / step;
  i1    = (dx1 * 100) / unit;
  i1    = MIN(i1, max_i);
  for (i = MAX(i0, 1); i <= i1; i++)
  {
    x = canvas->x0 + painting_to_view(i * step, scale);
    screen_draw_line(scr, x, clip.y0, x, clip.y1 - 1, colour);
  }

  dy0   = clip.y0 - canvas->y0;
  dy1   = clip.y1 - 1 - canvas->y0;
  i0    = dy0 > 0 ? ((dy0 - 1) * 100) / unit + 1 : 1;
  max_i = (size.h - 1) / step;
  i1    = (dy1 * 100) / unit;
  i1    = MIN(i1, max_i);
  for (i = MAX(i0, 1); i <= i1; i++)
  {
    y = canvas->y0 + painting_to_view(i * step, scale);
    screen_draw_line(scr, clip.x0, y, clip.x1 - 1, y, colour);
  }
}

static result_t painting_redraw(painting_task_t    *pt,
                                const wuss_event_t *event)
{
  result_t        rc;
  screen_t       *scr;
  const box_t    *bounds;
  int             ox, oy;
  const bitmap_t *bm;
  size2d_t        sz;
  screen_scale_t  scale;
  int             t, tx, ty;
  box_t           canvas;
  point_t         a, b;
  int             size;
  int             i;

  scr    = event->data.redraw.scr;
  bounds = event->data.redraw.bounds;
  ox     = bounds->x0 - event->data.redraw.scroll.x;
  oy     = bounds->y0 - event->data.redraw.scroll.y;

  painting_redraw_stage(pt, scr, bounds, ox, oy);

  /* from here on, draw relative to the canvas */
  ox        += pt->page.x;
  oy        += pt->page.y;
  bm         = paintingdoc_bitmap(pt->doc);
  sz         = displaymenu_scaled_size(bm->size, pt->scale);
  scale.xmul = scale.ymul = pt->scale;
  scale.xdiv = scale.ydiv = 100;

  /* the canvas, and tiled its copy on every side. the checks show through
   * wherever the canvas is transparent */
  for (t = 0; t < 9; t++)
  {
    if (t != 4 && !(pt->symmetry & (1u << PAINTING_SYM_TILED)))
      continue;

    tx     = ox + (t % 3 - 1) * sz.w;
    ty     = oy + (t / 3 - 1) * sz.h;
    canvas = (box_t) BOX_POS_SIZE(tx, ty, sz.w, sz.h);
    task_draw_checks(scr, &canvas, POINT(tx, ty));
    rc = screen_copy_bitmap_scaled_dithered(scr, &canvas, bm, &scale,
                                            pt->dithering);
    if (rc != result_OK)
      return rc;
  }

  canvas = (box_t) BOX_POS_SIZE(ox, oy, sz.w, sz.h);

  if (pt->scale >= PAINTING_GRID_ZOOM * 100)
    painting_draw_grid(scr, bounds, &canvas, bm->size, 1, pt->scale,
                       colour_rgb(0x80, 0x80, 0x80));
  if (pt->grid > 0 && pt->grid * pt->scale >= PAINTING_GRID_ZOOM * 100)
    painting_draw_grid(scr, bounds, &canvas, bm->size, pt->grid, pt->scale,
                       colour_rgb(0x00, 0x60, 0xFF));

  /* ponytail: the overlays are drawn at window resolution through zoomed
   * pixel centres, so zoomed they only approximate the result's edges */
  if (pt->held && painting_is_rubber_band(pt))
  {
    painting_band_ends(pt, &a, &b);
    a    = POINT(painting_pixel_centre(a.x, pt->scale) + ox,
                 painting_pixel_centre(a.y, pt->scale) + oy);
    b    = POINT(painting_pixel_centre(b.x, pt->scale) + ox,
                 painting_pixel_centre(b.y, pt->scale) + oy);
    size = pt->size * pt->scale / 100;
    size = MAX(size, 1);

    if (pt->tool == painting_TOOL_LINE)
      (void) paint_stroke(scr, a, b, size, painting_stroke_colour(pt));
    else if (pt->tool == painting_TOOL_GRADIENT)
      (void) paint_stroke(scr, a, b, 1, colour_rgb(0x00, 0x00, 0x00));
    else if (pt->tool == painting_TOOL_SELECT)
      (void) paint_rect(scr, a, b, 1, 0, colour_rgb(0x00, 0x00, 0x00));
    else if (pt->tool == painting_TOOL_SELECT_ELLIPSE)
      (void) paint_ellipse(scr, a, b, 1, 0, colour_rgb(0x00, 0x00, 0x00));
    else if (pt->tool == painting_TOOL_ELLIPSE ||
             pt->tool == painting_TOOL_ELLIPSE_FILL)
      (void) paint_ellipse(scr, a, b, size,
                           pt->tool == painting_TOOL_ELLIPSE_FILL,
                           painting_stroke_colour(pt));
    else
      (void) paint_rect(scr, a, b, size, pt->tool == painting_TOOL_RECT_FILL,
                        painting_stroke_colour(pt));
  }

  /* ponytail: a path is previewed as thin, open lines, as the lasso is;
   * draw it at its width, closed, if that misleads */
  if (pt->held && painting_collects_points(pt))
  {
    for (i = 1; i < pt->nlasso; i++)
      screen_draw_line(scr,
                       painting_pixel_centre(pt->lasso[i - 1].x, pt->scale) +
                       ox,
                       painting_pixel_centre(pt->lasso[i - 1].y, pt->scale) +
                       oy,
                       painting_pixel_centre(pt->lasso[i].x, pt->scale) + ox,
                       painting_pixel_centre(pt->lasso[i].y, pt->scale) + oy,
                       painting_is_path(pt) ? painting_stroke_colour(pt) :
                                              colour_rgb(0x00, 0x00, 0x00));
  }

  /* a mask edit shows the mask as a tint in place of the ants */
  if (paintingdoc_mask_editing(pt->doc))
    return painting_draw_mask(pt, scr, ox, oy);

  painting_draw_ants(pt, scr, ox, oy);

  return result_OK;
}

/* tiled, how far p lies off the canvas in whole canvases, else nothing */
static point_t painting_wrap(const painting_task_t *pt, point_t p)
{
  const bitmap_t *bm;

  if (!(pt->symmetry & (1u << PAINTING_SYM_TILED)))
    return POINT(0, 0);

  bm = paintingdoc_bitmap(pt->doc);
  return POINT(FLOOR_DIV(p.x, bm->size.w) * bm->size.w,
               FLOOR_DIV(p.y, bm->size.h) * bm->size.h);
}

/* the current layer is locked, so takes no paint */
static int painting_locked(const painting_task_t *pt)
{
  return paintingdoc_layer_get(pt->doc, paintingdoc_layer(pt->doc))->locked;
}

/* a MOVE always reports the SELECT button, hovering or not, so a stroke in
 * progress is tracked in pt->held instead */
static result_t painting_mouse(painting_task_t    *pt,
                               const wuss_event_t *event)
{
  box_t           dirty = BOX_INIT;
  int             dx, dy;
  const bitmap_t *bm;
  size2d_t        tile;
  int             tx_off, ty_off;
  point_t         p;
  colour_t        colour;
  box_t           old;
  point_t         d;
  int             i;

  dx = event->data.mouse.point.x - pt->page.x;
  dy = event->data.mouse.point.y - pt->page.y;
  if (pt->symmetry & (1u << PAINTING_SYM_TILED))
  {
    bm     = paintingdoc_bitmap(pt->doc);
    tile   = displaymenu_scaled_size(bm->size, pt->scale);
    tx_off = FLOOR_DIV(dx, tile.w);
    ty_off = FLOOR_DIV(dy, tile.h);
    p      = POINT(painting_from_view(dx - tx_off * tile.w, pt->scale) +
                   tx_off * bm->size.w,
                   painting_from_view(dy - ty_off * tile.h, pt->scale) +
                   ty_off * bm->size.h);
  }
  else
  {
    p = POINT(painting_from_view(dx, pt->scale),
              painting_from_view(dy, pt->scale));
  }

  /* tiled, a stroke pressed on a copy of the canvas lands on the canvas, and
   * keeps the same shift as it runs on over the edges. hovering follows the
   * pointer, so the preview tracks a change of tiling or canvas size */
  if (!pt->held)
    pt->wrap = painting_wrap(pt, p);
  p = POINT(p.x - pt->wrap.x, p.y - pt->wrap.y);

  switch (event->data.mouse.action)
  {
  case wuss_MOUSE_DOWN:
    /* a second button pressed mid-stroke is ignored, so it can't restart
     * the stroke and strand what is drawn so far */
    if (pt->held ||
        !(event->data.mouse.button & (wuss_BUTTON_SELECT | wuss_BUTTON_ADJUST)))
      return result_OK;

    /* a locked layer takes no paint: only the tools that select or pick act
     * on it */
    if (painting_locked(pt) && pt->tool != painting_TOOL_PICK &&
        pt->tool != painting_TOOL_WAND && !painting_is_selector(pt))
      return result_OK;

    pt->held   = (event->data.mouse.button & wuss_BUTTON_SELECT) ?
                 wuss_BUTTON_SELECT : wuss_BUTTON_ADJUST;
    pt->anchor = p;
    pt->last   = p;
    pt->mods   = event->data.mouse.modifiers;
    painting_steady_reset(pt, p);

    switch (pt->tool)
    {
    case painting_TOOL_PICK:
      pt->held = 0; /* a click, not a stroke */
      if (!paintingdoc_pick(pt->doc, p, &colour))
        return result_OK;

      if (event->data.mouse.button & wuss_BUTTON_SELECT)
        pt->fg = colour;
      else
        pt->bg = colour;
      wuss_window_invalidate_visible(pt->optionbar);
      return result_OK;

    case painting_TOOL_WAND:
      pt->held = 0; /* a click, not a stroke */
      old      = paintingdoc_selection_bounds(pt->doc);
      (void) paintingdoc_select_similar(pt->doc, p, pt->tolerance,
                                        painting_selop(pt));
      if (paintingdoc_mask(pt->doc) != NULL)
        wuss_window_invalidate_visible(pt->base.window);
      painting_invalidate_box(pt, &old);
      old = paintingdoc_selection_bounds(pt->doc);
      painting_invalidate_box(pt, &old);
      return result_OK;

    case painting_TOOL_MOVE:
      /* a drag anywhere moves the selection, as long as there is one. a
       * SELECT drag carries on the lift that earlier drags or nudges left,
       * so it can bring back pixels dragged off the canvas; an ADJUST drag
       * commits that and copies afresh */
      if (pt->held == wuss_BUTTON_SELECT &&
          paintingdoc_lifted(pt->doc, &d))
      {
        pt->anchor = POINT(p.x - d.x, p.y - d.y);
        return result_OK;
      }
      if (paintingdoc_lift(pt->doc) != result_OK)
        pt->held = 0;
      return result_OK;

    case painting_TOOL_FILL:
      dirty    = painting_fill(pt, p);
      pt->held = 0; /* a click, not a stroke */
      break;

    case painting_TOOL_LASSO:
    case painting_TOOL_PATH:
    case painting_TOOL_PATH_FILL:
      pt->nlasso = 0;
      painting_lasso_add(pt, p);
      dirty = painting_span_box(pt, p, p);
      break;

    case painting_TOOL_SPRAY:
      if (paintingdoc_checkpoint(pt->doc) != result_OK)
      {
        pt->held = 0;
        return result_OK;
      }
      pt->spray_tick = 100 - pt->rate; /* the press always sprays */
      dirty          = painting_spray(pt, p);
      break;

    case painting_TOOL_PENCIL:
    case painting_TOOL_PAINTBRUSH:
    case painting_TOOL_WOBBLE:
    case painting_TOOL_ERASER:
      if (paintingdoc_checkpoint(pt->doc) != result_OK)
      {
        pt->held = 0; /* no undo step, so no stroke */
        return result_OK;
      }
      pt->wobble.seed = rng_xorshift32(&pt->rng); /* a fresh wobble */
      pt->wobble.step = 0;
      for (i = 0; i < PAINTING_COPIES; i++)
        pt->trail[i].n = 0;
      pt->pot.seed    = rng_xorshift32(&pt->rng); /* a refilled pot */
      pt->pot.load    = pt->dry ? PAINTING_POT_STAMPS / pt->dry : 0;
      pt->pot.left    = pt->pot.load;
      dirty = painting_stroke_segment(pt, p, p);
      break;

    default:
      dirty = painting_band_box(pt);
      break;
    }
    break;

  case wuss_MOUSE_MOVE:
    if (!pt->held)
      return result_OK;

    /* a freehand stroke follows the stabilised pointer, and has nothing new
     * to draw until that moves. the spray still counts the move */
    if (painting_is_stabilised(pt))
    {
      p = painting_steady(pt, p);
      if (p.x == pt->last.x && p.y == pt->last.y &&
          pt->tool != painting_TOOL_SPRAY)
        return result_OK;
    }

    if (painting_collects_points(pt))
    {
      painting_lasso_add(pt, p);
      dirty    = painting_span_box(pt, pt->last, p);
      pt->last = p;
    }
    else if (painting_is_rubber_band(pt))
    {
      old = painting_band_box(pt);
      painting_invalidate_box(pt, &old);
      pt->last = p;
      pt->mods = event->data.mouse.modifiers;
      dirty    = painting_band_box(pt);
    }
    else if (pt->tool == painting_TOOL_SPRAY)
    {
      dirty    = painting_spray(pt, p);
      pt->last = p;
    }
    else if (pt->tool == painting_TOOL_MOVE)
    {
      dirty = painting_place(pt, p);
    }
    else
    {
      dirty    = painting_stroke_segment(pt, pt->last, p);
      pt->last = p;
    }
    break;

  case wuss_MOUSE_UP:
    /* only releasing the button that began the stroke ends it */
    if (!(event->data.mouse.button & pt->held))
      return result_OK;

    /* a freehand stroke ends where the stabilised pointer had got to */
    if (painting_is_stabilised(pt))
      p = pt->last;

    if (painting_is_selector(pt))
    {
      painting_select_commit(pt, p);
    }
    else if (pt->tool == painting_TOOL_MOVE)
    {
      /* moved pixels stay lifted until committed; a copy lands now */
      dirty = painting_place(pt, p);
      if (pt->held == wuss_BUTTON_ADJUST)
        paintingdoc_drop(pt->doc);
    }
    else if (painting_is_path(pt))
    {
      painting_lasso_add(pt, p);

      /* the preview is no longer drawn over the canvas */
      old = painting_points_box(pt);
      painting_invalidate_box(pt, &old);

      dirty      = painting_path_commit(pt);
      pt->nlasso = 0;
    }
    else if (painting_is_rubber_band(pt))
    {
      /* the band is no longer drawn over the canvas */
      old = painting_band_box(pt);
      painting_invalidate_box(pt, &old);

      pt->last = p;
      pt->mods = event->data.mouse.modifiers;
      dirty    = painting_band_commit(pt);
    }

    pt->held = 0;
    break;

  default:
    return result_OK;
  }

  painting_invalidate_box(pt, &dirty);

  painting_title(pt);

  return result_OK;
}

/* shade Edit's Undo and Redo when there is nothing to undo or redo, Clear
 * selection, Cut, Copy, Fill and Clear when nothing is selected and Paste
 * when nothing is copied, also on the menu if it is open (an ADJUST pick
 * keeps it open). A shaded Fill lets its F shortcut through to pick the Fill
 * tool */
static void painting_menu_shade(painting_task_t *pt);

/* shade Add when the palette is full, Edit colour when no swatch is
 * selected and Remove colour then or when one colour is left */
static void painting_palette_shade(painting_task_t *pt)
{
  int disable[PAINTING_PAL_DESKTOP];
  int i;

  disable[PAINTING_PAL_ADD]    = pt->npalette == PAINTING_PALETTE_MAX;
  disable[PAINTING_PAL_EDIT]   = pt->swatches.selected < 0;
  disable[PAINTING_PAL_REMOVE] = pt->swatches.selected < 0 ||
                                 pt->npalette == 1;

  for (i = 0; i < PAINTING_PAL_DESKTOP; i++)
    wuss_menu_disable_item_live(pt->base.menu_handle, &pt->pal_menu, i,
                                disable[i]);
}

static void painting_menu_shade(painting_task_t *pt)
{
  int      no_sel;
  int      disable[PAINTING_EDIT__COUNT];
  int      i;
  size2d_t size;
  int      big;

  no_sel = !paintingdoc_has_selection(pt->doc);

  disable[PAINTING_EDIT_UNDO]  = !paintingdoc_can_undo(pt->doc);
  disable[PAINTING_EDIT_REDO]  = !paintingdoc_can_redo(pt->doc);
  disable[PAINTING_EDIT_CUT]   = no_sel;
  disable[PAINTING_EDIT_COPY]  = no_sel;
  disable[PAINTING_EDIT_PASTE] = painting_clip.mask == NULL;
  disable[PAINTING_EDIT_FILL]  = no_sel;
  disable[PAINTING_EDIT_CLEAR] = no_sel;

  for (i = 0; i < PAINTING_EDIT__COUNT; i++)
    wuss_menu_disable_item_live(pt->base.menu_handle, &pt->edit_menu, i,
                                disable[i]);

  wuss_menu_disable_item_live(pt->base.menu_handle, &pt->sel_menu,
                              PAINTING_SEL_NONE, no_sel);
  wuss_menu_disable_item_live(pt->base.menu_handle, &pt->sel_menu,
                              PAINTING_SEL_FEATHER, no_sel);
  wuss_menu_tick_item_live(pt->base.menu_handle, &pt->sel_menu,
                           PAINTING_SEL_EDIT_MASK,
                           paintingdoc_mask_editing(pt->doc));
  wuss_menu_tick_exclusive_live(pt->base.menu_handle, &pt->sel_menu,
                                pt->soft ? PAINTING_SEL_SOFT :
                                           PAINTING_SEL_HARD);
  wuss_menu_disable_item_live(pt->base.menu_handle, &pt->xform_menu,
                              PAINTING_XFORM_CROP, no_sel);

  /* a scale is shaded if it would outgrow the New dialogue's limit */
  for (i = 0; i < PAINTING_SCALE__COUNT; i++)
  {
    size = painting_scaled_size(pt, i);
    big  = size.w > PAINTINGNEW_SIZE_MAX || size.h > PAINTINGNEW_SIZE_MAX;
    wuss_menu_disable_item_live(pt->base.menu_handle, &pt->scale_menu, i, big);
  }

  painting_palette_shade(pt);
}

/* redraw dirty after a change that may have resized the canvas from was,
 * refitting the window to the new size if so */
static result_t painting_changed(painting_task_t *pt,
                                 size2d_t         was,
                                 box_t           *dirty)
{
  result_t rc;
  size2d_t now;

  rc  = result_OK;
  now = paintingdoc_bitmap(pt->doc)->size;
  if (now.w != was.w || now.h != was.h)
  {
    rc = painting_fit(pt);
    wuss_window_invalidate_visible(pt->base.window);
  }
  else
  {
    painting_invalidate_box(pt, dirty);
  }

  painting_layers_changed(pt);
  painting_menu_shade(pt);
  painting_title(pt);

  return rc;
}

/* undo, or if redo, redo the last step undone */
static result_t painting_undo(painting_task_t *pt, int redo)
{
  size2d_t was;
  box_t    dirty;

  pt->held = 0; /* abandon any stroke in progress */

  was   = paintingdoc_bitmap(pt->doc)->size;
  dirty = redo ? paintingdoc_redo(pt->doc) : paintingdoc_undo(pt->doc);

  return painting_changed(pt, was, &dirty);
}

/* flip or turn the whole canvas */
static result_t painting_transform(painting_task_t *pt, int xform)
{
  size2d_t was;
  box_t    dirty;

  pt->held = 0; /* abandon any stroke in progress */

  was = paintingdoc_bitmap(pt->doc)->size;
  if (xform == PAINTING_XFORM_SIZE || xform == PAINTING_XFORM_SCALE)
    return result_OK; /* a leaf's own row: its dialogue or menu does it */
  if (xform == PAINTING_XFORM_CROP)
    dirty = paintingdoc_resize(pt->doc, paintingdoc_selection_bounds(pt->doc),
                               pt->bg);
  else if (xform == PAINTING_XFORM_TRIM)
    dirty = paintingdoc_resize(pt->doc, paintingdoc_trim_bounds(pt->doc),
                               pt->bg);
  else if (paintingdoc_has_selection(pt->doc) && painting_locked(pt))
    return result_OK; /* the selection's pixels are on a locked layer */
  else if (paintingdoc_has_selection(pt->doc))
    dirty = paintingdoc_transform_selection(pt->doc, (orient_t) xform, pt->bg);
  else
    dirty = paintingdoc_transform(pt->doc, (orient_t) xform);

  return painting_changed(pt, was, &dirty);
}

/* paintingnew_accept_fn_t: opaque is the painting_task_t. the canvas grows
 * or shrinks about its centre, any new area taking the chosen background */
static result_t painting_resize_accept(const paintingnew_params_t *params,
                                       void                       *opaque)
{
  painting_task_t *pt;
  size2d_t         was;
  box_t            box;
  box_t            dirty;

  pt = opaque;
  if (pt->doc == NULL)
    return result_OK;

  pt->held = 0;

  was    = paintingdoc_bitmap(pt->doc)->size;
  box.x0 = (was.w - params->size.w) / 2;
  box.y0 = (was.h - params->size.h) / 2;
  box.x1 = box.x0 + params->size.w;
  box.y1 = box.y0 + params->size.h;
  dirty  = paintingdoc_resize(pt->doc, box, params->bg);

  return painting_changed(pt, was, &dirty);
}

/* Set the scale in percent, keeping the canvas point at the viewport's
 * centre steady. A stroke in progress is abandoned, as its points are in the
 * old scale's canvas. */
static result_t painting_set_scale(painting_task_t *pt, int scale)
{
  result_t   rc;
  box_t      content;
  int        vw, vh;
  point_t    scroll;
  size2d_t   old_doc;
  stagebox_t boxes[stage_MAX_BOXES];
  size_t     nboxes;
  point_t    new_page;
  size2d_t   size;
  int        nw, nh;
  point_t    cur;
  double     cx, cy;
  point_t    desired;

  scale = CLAMP(scale, wuss_SCALEVIEW_MIN, painting_max_scale(pt));
  if (scale == pt->scale)
  {
    if (pt == painting_scaleview.owner)
      (void) wuss_scaleview_set_percent(pt->scaleview, scale);
    return result_OK;
  }

  wuss_window_get_content_bounds(pt->base.window, &content);
  vw = content.x1 - content.x0;
  vh = content.y1 - content.y0;
  wuss_window_get_scroll(pt->base.window, &scroll);
  wuss_window_get_doc(pt->base.window, &old_doc);

  rc = painting_stage_layout(pt, scale, boxes, &nboxes, &new_page, &size);
  if (rc != result_OK)
    return rc;

  rc = wuss_window_set_doc(pt->base.window, size);
  if (rc != result_OK)
    return rc;

  nw = MAX(vw, PAINTING_VIEW_W);
  nh = MAX(vh, PAINTING_VIEW_H);
  nw = MIN(size.w, nw);
  nh = MIN(size.h, nh);
  rc = wuss_window_resize(pt->base.window, SIZE2D(nw, nh));
  if (rc != result_OK)
  {
    (void) wuss_window_set_doc(pt->base.window, old_doc);
    wuss_window_get_scroll(pt->base.window, &cur);
    wuss_window_scroll_by(pt->base.window,
                          POINT(scroll.x - cur.x, scroll.y - cur.y));
    return rc;
  }

  cx = (double) (scroll.x + vw / 2 - pt->page.x) * 100.0 / pt->scale;
  cy = (double) (scroll.y + vh / 2 - pt->page.y) * 100.0 / pt->scale;

  pt->held  = 0;
  pt->scale = scale;
  pt->page  = new_page;
  painting_title(pt);
  if (pt == painting_scaleview.owner)
    (void) wuss_scaleview_set_percent(pt->scaleview, scale);

  wuss_window_get_content_bounds(pt->base.window, &content);
  vw = content.x1 - content.x0;
  vh = content.y1 - content.y0;
  wuss_window_get_scroll(pt->base.window, &cur);
  desired = POINT(pt->page.x + (int) floor(cx * scale / 100.0 + 0.5) - vw / 2,
                  pt->page.y + (int) floor(cy * scale / 100.0 + 0.5) - vh / 2);
  wuss_window_scroll_by(pt->base.window,
                        POINT(desired.x - cur.x, desired.y - cur.y));

  wuss_window_invalidate_visible(pt->base.window);
  return result_OK;
}

/* toggle a Channels menu row: whether drawing may change that channel */
static void painting_toggle_channel(painting_task_t *pt, int row)
{
  uint32_t mask;
  int      i;

  pt->channels ^= 1u << row;
  wuss_menu_tick_item_live(pt->base.menu_handle, &pt->chan_menu, row,
                           (pt->channels >> row) & 1);

  mask = 0;
  for (i = 0; i < PAINTING_CHAN__COUNT; i++)
    if (pt->channels & (1u << i))
      mask |= painting_chan_bits[i];
  paintingdoc_set_channels(pt->doc, mask);
}

/* Toggle the View menu's Tiled row. Tiling changes the stage, so as for a
 * zoom a stroke in progress is abandoned. */
static result_t painting_toggle_tiled(painting_task_t *pt)
{
  result_t rc;
  point_t  was;

  pt->symmetry ^= 1u << PAINTING_SYM_TILED;
  wuss_menu_tick_item_live(pt->base.menu_handle, &pt->view_menu,
                           PAINTING_VIEW_TILED,
                           (pt->symmetry >> PAINTING_SYM_TILED) & 1);

  pt->held = 0;
  was      = pt->page;
  wuss_window_invalidate_visible(pt->base.window);
  rc = wuss_window_set_doc(pt->base.window, painting_stage_size(pt));
  if (rc != result_OK)
    return rc;

  /* keep the canvas where it was in the window */
  wuss_window_scroll_by(pt->base.window,
                        POINT(pt->page.x - was.x, pt->page.y - was.y));

  return result_OK;
}

/* Step the scale to the next entry in zooms beyond pt->scale in direction
 * step (+1 or -1), preserving pt->scale if already beyond the table ends */
static result_t painting_zoom(painting_task_t *pt, int step)
{
  static const int zooms[] =
  {
    25, 33, 50, 67, 100, 150, 200, 300, 400, 600,
    800, 1200, 1600, 2400, 3200, 4800, 6400
  };

  int n;
  int i;

  n = (int) NELEMS(zooms);
  for (i = 0; i < n; i++)
  {
    if (step > 0 && zooms[i] > pt->scale)
      return painting_set_scale(pt, zooms[i]);
    if (step < 0 && zooms[n - 1 - i] < pt->scale)
      return painting_set_scale(pt, zooms[n - 1 - i]);
  }

  return result_OK;
}

/* The greatest scale in percent at which the stage fits avail */
static int painting_fit_scale(const painting_task_t *pt, size2d_t avail)
{
  int             fixed_w, fixed_h;
  int             n;
  int             cw, ch;
  const bitmap_t *bm;
  int             sw, sh, s;

  stage_get_fixed(&pt->stagecfg, &fixed_w, &fixed_h);
  n  = (pt->symmetry & (1u << PAINTING_SYM_TILED)) ? 3 : 1;
  cw = (avail.w - fixed_w) / n;
  ch = (avail.h - fixed_h) / n;
  if (cw <= 0 || ch <= 0)
    return wuss_SCALEVIEW_MIN;

  bm = paintingdoc_bitmap(pt->doc);
  sw = cw * 100 / bm->size.w;
  sh = ch * 100 / bm->size.h;
  s  = MIN(sw, sh);

  return CLAMP(s, wuss_SCALEVIEW_MIN, wuss_SCALEVIEW_MAX);
}

/* Fit the view to the screen (to_screen non-zero) or to the window */
static result_t painting_fit_view(painting_task_t *pt, int to_screen)
{
  result_t     rc;
  wuss_place_t place;
  size2d_t     avail;
  box_t        visible;
  box_t        content;
  point_t      cur;

  if (to_screen)
  {
    place = displaymenu_fit_place;
    if (pt->toolbox != NULL &&
        !(pt->hidden_bars & (1u << PAINTING_VIEW_TOOLBOX)))
      place.extra.x0 = TB_W + 1;
    if (pt->layerbar != NULL &&
        !(pt->hidden_bars & (1u << PAINTING_VIEW_LAYERBAR)))
      place.extra.x1 = LB_W + 1;
    if (pt->optionbar != NULL &&
        !(pt->hidden_bars & (1u << PAINTING_VIEW_OPTIONBAR)))
      place.extra.y1 = OB_H + 1;

    wuss_window_get_max_content(pt->base.window, &avail);
    avail.w -= place.extra.x0 + place.extra.x1;
    avail.h -= place.extra.y0 + place.extra.y1;

    /* a resize stops at the screen's edge, so start from its top left (with
     * room for any visible outer toolbars), then open the window to the stage
     * and place it for its new size */
    wuss_window_get_visible_bounds(pt->base.window, &visible);
    wuss_window_get_content_bounds(pt->base.window, &content);
    wuss_window_move(pt->base.window,
                     POINT(place.extra.x0 + (content.x0 - visible.x0),
                           place.extra.y0 + (content.y0 - visible.y0)));

    rc = painting_set_scale(pt, painting_fit_scale(pt, avail));
    if (rc != result_OK)
      return rc;

    rc = wuss_window_resize(pt->base.window, painting_stage_size(pt));
    if (rc != result_OK)
      return rc;

    (void) wuss_window_place(pt->base.window, &place);
    wuss_window_get_scroll(pt->base.window, &cur);
    wuss_window_scroll_by(pt->base.window, POINT(-cur.x, -cur.y));
    return result_OK;
  }

  wuss_window_get_content_bounds(pt->base.window, &content);
  avail = SIZE2D(content.x1 - content.x0, content.y1 - content.y0);

  return painting_set_scale(pt, painting_fit_scale(pt, avail));
}

/* The "Scale view" dialogue's choice */
static result_t painting_scaleview_choice(int percent, void *opaque)
{
  painting_task_t *pt;

  pt = ((displaymenu_scale_t *) opaque)->owner;
  if (pt == NULL || pt->base.window == NULL)
    return result_OK;

  return painting_set_scale(pt, percent);
}

/* move the selection's pixels one pixel in the arrow key's direction, or
 * eight with Shift, leaving the background colour behind. unclaimed with no
 * selection */
static result_t painting_nudge(painting_task_t *pt, int code, int mods)
{
  int   step;
  int   dx, dy;
  box_t dirty;

  if (!paintingdoc_has_selection(pt->doc))
    return result_WUSS_KEY_UNCLAIMED;
  if (pt->held || painting_locked(pt))
    return result_OK; /* a drag is moving it already, or it may not move */

  step  = (mods & wuss_KEY_MOD_SHIFT) ? 8 : 1;
  dx    = code == wuss_KEY_LEFT ? -step : code == wuss_KEY_RIGHT ? step : 0;
  dy    = code == wuss_KEY_UP   ? -step : code == wuss_KEY_DOWN  ? step : 0;
  dirty = paintingdoc_nudge(pt->doc, dx, dy, &pt->bg);
  painting_invalidate_box(pt, &dirty);
  painting_title(pt);

  return result_OK;
}

/* B, H, E, L, R, X, C, D, N, M, F, G, P, S, O, W and I pick the matching
 * tool, T starts or ends a mask edit, [ and ] step the size down and up, + and
 * - zoom, 1 to 9 set the zoom to that many times actual size, Space held lets a drag pan, Return commits moved pixels,
 * Escape puts them back or else drops the selection and the arrow keys
 * nudge it. Anything else is passed back unclaimed */
static result_t painting_selection_op(painting_task_t *pt, int op);

static result_t painting_key(painting_task_t *pt, int code, int mods)
{
  painting_tool_t tool;
  box_t           box;
  point_t         d;

  switch (code)
  {
  case 'b': case 'B': tool = painting_TOOL_PENCIL;       break;
  case 'h': case 'H': tool = painting_TOOL_PAINTBRUSH;   break;
  case 'k': case 'K': tool = painting_TOOL_WOBBLE;       break;
  case 'e': case 'E': tool = painting_TOOL_ERASER;       break;
  case 'l': case 'L': tool = painting_TOOL_LINE;         break;
  case 'r': case 'R': tool = painting_TOOL_RECT;         break;
  case 'x': case 'X': tool = painting_TOOL_RECT_FILL;    break;
  case 'c': case 'C': tool = painting_TOOL_ELLIPSE;      break;
  case 'd': case 'D': tool = painting_TOOL_ELLIPSE_FILL; break;
  case 'n': case 'N': tool = painting_TOOL_PATH;         break;
  case 'm': case 'M': tool = painting_TOOL_PATH_FILL;    break;
  case 'f': case 'F': tool = painting_TOOL_FILL;         break;
  case 'g': case 'G': tool = painting_TOOL_GRADIENT;     break;
  case 'p': case 'P': tool = painting_TOOL_SPRAY;        break;
  case 's': case 'S': tool = painting_TOOL_SELECT;       break;
  case 'q': case 'Q': tool = painting_TOOL_SELECT_ELLIPSE; break;
  case 'o': case 'O': tool = painting_TOOL_LASSO;        break;
  case 'w': case 'W': tool = painting_TOOL_WAND;         break;
  case 'i': case 'I': tool = painting_TOOL_PICK;         break;
  case 'v': case 'V': tool = painting_TOOL_MOVE;         break;
  case 't': case 'T':
    return painting_selection_op(pt, PAINTING_SEL_EDIT_MASK);
  case '[':           painting_step_size(pt, -1);        return result_OK;
  case ']':           painting_step_size(pt, +1);        return result_OK;
  case '=': case '+': return painting_zoom(pt, +1);
  case '-':           return painting_zoom(pt, -1);
  case '1': case '2': case '3': case '4': case '5': case '6': case '7':
  case '8': case '9': return painting_set_scale(pt, (code - '0') * 100);
  case wuss_KEY_RETURN:
    paintingdoc_commit(pt->doc);
    return result_OK;
  case wuss_KEY_ESCAPE:
    if (pt->held)
      return result_OK;
    /* a mask edit ends, keeping the mask */
    if (paintingdoc_mask_editing(pt->doc))
      return painting_selection_op(pt, PAINTING_SEL_EDIT_MASK);
    /* lifted pixels go back where they were lifted from, still selected */
    if (paintingdoc_lifted(pt->doc, &d) == 1)
    {
      box = paintingdoc_place(pt->doc, 0, 0, &pt->bg);
      paintingdoc_commit(pt->doc);
      painting_invalidate_box(pt, &box);
      painting_title(pt);
      return result_OK;
    }
    return painting_selection_op(pt, PAINTING_SEL_NONE);
  case wuss_KEY_LEFT:
  case wuss_KEY_RIGHT:
  case wuss_KEY_UP:
  case wuss_KEY_DOWN:
    return painting_nudge(pt, code, mods);
  default:            return result_WUSS_KEY_UNCLAIMED;
  }

  return painting_set_tool(pt, tool);
}

/* paint the whole selection with colour, as one undo step */
static void painting_selection_fill(painting_task_t *pt, colour_t colour)
{
  box_t box;

  if (!paintingdoc_has_selection(pt->doc))
    return;

  box = paintingdoc_selection_bounds(pt->doc);
  box = paintingdoc_rect(pt->doc, POINT(box.x0, box.y0),
                         POINT(box.x1 - 1, box.y1 - 1), 1, 1, colour);
  painting_invalidate_box(pt, &box);
  painting_title(pt);
}

/* apply an Edit menu row. a paste lands where its pixels were copied from,
 * kept on the canvas, and picks the Move tool to drag it into place */
static void painting_edit(painting_task_t *pt, int op)
{
  size2d_t size;
  point_t  p;
  box_t    old;
  box_t    now;

  /* only Copy leaves a locked layer be */
  if (op != PAINTING_EDIT_COPY && painting_locked(pt))
    return;

  switch (op)
  {
  case PAINTING_EDIT_CUT:
  case PAINTING_EDIT_COPY:
    if (paintingdoc_copy(pt->doc, &painting_clip) == result_OK &&
        op == PAINTING_EDIT_CUT)
      painting_selection_fill(pt, pt->bg);
    break;

  case PAINTING_EDIT_PASTE:
    size = paintingdoc_bitmap(pt->doc)->size;
    p.x  = CLAMP(painting_clip.at.x, 0,
                 MAX(size.w - painting_clip.bm.size.w, 0));
    p.y  = CLAMP(painting_clip.at.y, 0,
                 MAX(size.h - painting_clip.bm.size.h, 0));
    old  = paintingdoc_selection_bounds(pt->doc);
    now  = paintingdoc_paste(pt->doc, &painting_clip, p);
    painting_invalidate_box(pt, &old);
    painting_invalidate_box(pt, &now);
    painting_title(pt);
    (void) painting_set_tool(pt, painting_TOOL_MOVE);
    break;

  default:
    painting_selection_fill(pt, op == PAINTING_EDIT_FILL ? pt->fg : pt->bg);
    break;
  }

  painting_menu_shade(pt);
}

/* apply a Selection menu row, redrawing where the selection was and is: the
 * whole canvas if a mask, which reaches past the selection, was or is shown */
static result_t painting_selection_op(painting_task_t *pt, int op)
{
  result_t rc;
  int      masked;
  box_t    old, now;

  masked = paintingdoc_mask(pt->doc) != NULL;
  old    = paintingdoc_selection_bounds(pt->doc);
  rc     = result_OK;

  switch (op)
  {
  case PAINTING_SEL_ALL:    rc = paintingdoc_select_all(pt->doc);    break;
  case PAINTING_SEL_NONE:   paintingdoc_select_none(pt->doc);        break;
  case PAINTING_SEL_INVERT: rc = paintingdoc_select_invert(pt->doc); break;
  case PAINTING_SEL_EDIT_MASK:
    rc = paintingdoc_mask_edit(pt->doc,
                               !paintingdoc_mask_editing(pt->doc));
    pt->soft = 1; /* a mask edit makes levels */
    break;
  case PAINTING_SEL_HARD:
    pt->soft = 0;
    paintingdoc_mask_drop(pt->doc);
    break;
  case PAINTING_SEL_SOFT:
    pt->soft = 1;
    break;
  default:
    break;
  }

  if (masked || paintingdoc_mask(pt->doc) != NULL)
  {
    wuss_window_invalidate_visible(pt->base.window);
  }
  else
  {
    now = paintingdoc_selection_bounds(pt->doc);
    painting_invalidate_box(pt, &old);
    painting_invalidate_box(pt, &now);
  }
  painting_menu_shade(pt);

  return rc;
}

/* promptbox_fill_fn_t: the radius last used. opaque is the
 * painting_task_t */
static void painting_feather_fill(char *text, size_t size, void *opaque)
{
  const painting_task_t *pt = opaque;

  (void) snprintf(text, size, "%d", pt->feather_radius);
}

/* promptbox_accept_fn_t: feather the selection by the radius in text,
 * making it soft. opaque is the painting_task_t */
static result_t painting_feather_accept(const char *text, void *opaque)
{
  result_t         rc;
  painting_task_t *pt = opaque;

  pt->feather_radius = CLAMP(atoi(text), effects_blur_MIN_AMOUNT,
                             effects_blur_MAX_AMOUNT);
  rc = paintingdoc_feather(pt->doc, pt->feather_radius);
  if (rc == result_BAD_ARG)
    return result_OK; /* nothing selected: nothing to feather */
  if (rc == result_OK)
    pt->soft = 1;

  wuss_window_invalidate_visible(pt->base.window);
  painting_menu_shade(pt);
  painting_title(pt);

  return rc;
}

/* a View menu row's bar, or NULL if the row has none or it is closed */
static wuss_window_t *painting_view_bar(painting_task_t *pt, int row)
{
  switch (row)
  {
  case PAINTING_VIEW_TOOLBOX:   return pt->toolbox;
  case PAINTING_VIEW_SIZEBAR:   return pt->sizebar;
  case PAINTING_VIEW_OPTIONBAR: return pt->optionbar;
  case PAINTING_VIEW_LAYERBAR:  return pt->layerbar;
  default:                      return NULL;
  }
}

/* hide or show a View menu row's bar, flipping its tick. the toolbox and
 * layers bar drop below the size bar only while it shows */
static result_t painting_view_toggle(painting_task_t *pt, int row)
{
  result_t       rc;
  wuss_window_t *bar;
  int            shown;

  bar = painting_view_bar(pt, row);
  if (bar == NULL)
    return result_OK;

  pt->hidden_bars ^= 1u << row;
  shown            = !(pt->hidden_bars & (1u << row));
  wuss_menu_tick_item_live(pt->base.menu_handle, &pt->view_menu, row, shown);
  rc = wuss_window_set_hidden(bar, !shown);
  if (rc == result_OK && row == PAINTING_VIEW_SIZEBAR)
    rc = painting_sizebar_relayout(pt);

  return rc;
}

/* hide every bar if any shows, remembering which showed, else show the bars
 * Tab last hid, or all of them if it has hidden none */
static result_t painting_view_all(painting_task_t *pt)
{
  result_t     rc;
  unsigned int shown;
  unsigned int flip;
  int          row;

  shown = 0;
  for (row = PAINTING_VIEW_TOOLBOX; row <= PAINTING_VIEW_LAYERBAR; row++)
    if (painting_view_bar(pt, row) != NULL &&
        !(pt->hidden_bars & (1u << row)))
      shown |= 1u << row;

  if (shown)
    flip = pt->tab_bars = shown;
  else
    flip = pt->tab_bars ? pt->tab_bars : ~0u;

  rc = result_OK;
  for (row = PAINTING_VIEW_TOOLBOX;
       rc == result_OK && row <= PAINTING_VIEW_LAYERBAR;
       row++)
    if (flip & (1u << row))
      rc = painting_view_toggle(pt, row);

  return rc;
}

/* a MENU click on the canvas opens the menu, with Undo greyed out when
 * there is nothing to undo and Clear selection when there is nothing
 * selected */
static result_t painting_menu_open(painting_task_t *pt)
{
  result_t rc;

  painting_menu_shade(pt);
  paintingnew_set_size(pt->resize, paintingdoc_bitmap(pt->doc)->size);

  rc = wuss_scaleview_set_percent(pt->scaleview, pt->scale);
  if (rc != result_OK)
    return rc;
  painting_scaleview.owner = pt;

  return wuss_menu_open_at_pointer(pt->base.delegate, &pt->base.menu,
                                   &pt->base.menu_handle);
}

static result_t painting_handle(wuss_window_t      *window,
                                const wuss_event_t *event,
                                void               *task_data)
{
  painting_task_t *pt;

  pt = task_data;

  switch (event->kind)
  {
  case wuss_EVENT_REDRAW:
    if (window == pt->optionbar)
      return painting_optionbar_redraw(pt, event);
    if (window == pt->layerbar)
      return painting_layerbar_redraw(pt, event);
    return painting_redraw(pt, event);

  case wuss_EVENT_MOUSE:
    if (event->data.mouse.action == wuss_MOUSE_DOWN &&
        (event->data.mouse.button & wuss_BUTTON_MENU))
      return window == pt->base.window ? painting_menu_open(pt) : result_OK;

    if (window == pt->optionbar)
      return painting_optionbar_mouse(pt, event);
    if (window == pt->layerbar)
    {
      result_t rc;
      box_t    dirty;

      rc = painting_layerbar_mouse(pt, event, &dirty);
      if (rc == result_OK && !box_is_empty(&dirty))
        rc = painting_changed(pt, paintingdoc_bitmap(pt->doc)->size, &dirty);
      return rc;
    }
    if (window != pt->base.window)
      return result_OK; /* between the bars' buttons, or on the tone editor */
    return painting_mouse(pt, event);

  case wuss_EVENT_ICON:
    if (window == pt->layerbar)
    {
      result_t rc;
      box_t    dirty;

      rc = painting_layerbar_icon(pt, event, &dirty);
      if (rc == result_OK && !box_is_empty(&dirty))
        rc = painting_changed(pt, paintingdoc_bitmap(pt->doc)->size, &dirty);
      return rc;
    }
    if (pt->tone_editor != NULL &&
        window == wuss_dialogue_window(toneedit_dialogue(pt->tone_editor)))
      return toneedit_icon(pt->tone_editor, event);
    return painting_toolbar_icon(pt, event);

  case wuss_EVENT_RELAYOUT:
    if (window == pt->base.window && pt->sizebar != NULL)
      return painting_sizebar_relayout(pt);
    return result_OK;

  case wuss_EVENT_KEY:
  {
    result_t rc;

    painting_menu_shade(pt); /* the selection tools leave the shading stale */
    if (!task_key_is_plain(pt->base.delegate, &pt->base.menu, event, &rc))
      return rc;
    if (event->data.key.code == wuss_KEY_TAB)
      return painting_view_all(pt);

    return painting_key(pt, event->data.key.code,
                        event->data.key.modifiers);
  }

  case wuss_EVENT_MENU_CLOSED:
  {
    result_t rc;

    if (pt->sizebar_set != NULL)
      (void) wuss_stringset_handle_event(pt->sizebar_set, event, &rc);
    return result_OK;
  }

  case wuss_EVENT_MENU_SELECT:
  {
    result_t rc;

    if (pt->sizebar_set != NULL &&
        wuss_stringset_handle_event(pt->sizebar_set, event, &rc))
      return rc;
  }
    if (event->data.menu_select.menu == &pt->edit_menu)
    {
      if (event->data.menu_select.index == PAINTING_EDIT_UNDO ||
          event->data.menu_select.index == PAINTING_EDIT_REDO)
        return painting_undo(pt, event->data.menu_select.index ==
                                 PAINTING_EDIT_REDO);
      painting_edit(pt, event->data.menu_select.index);
      return result_OK;
    }
    if (event->data.menu_select.menu == &pt->sel_menu)
      return painting_selection_op(pt, event->data.menu_select.index);
    if (event->data.menu_select.menu == &pt->chan_menu)
    {
      painting_toggle_channel(pt, event->data.menu_select.index);
      return result_OK;
    }
    if (event->data.menu_select.menu == &pt->xform_menu)
      return painting_transform(pt, event->data.menu_select.index);
    if (event->data.menu_select.menu == &pt->pal_menu)
    {
      result_t rc;

      rc = painting_palette_op(pt, event->data.menu_select.index);
      painting_palette_shade(pt);
      return rc;
    }
    if (palette_groups_find(&pt->pals, event->data.menu_select.menu) >= 0)
    {
      result_t    rc;
      int         group;
      const char *path;

      group = palette_groups_find(&pt->pals, event->data.menu_select.menu);
      path  = pathf("%s/resources/wuss-tasks/palettes/%s.hex",
                    wuss_get_resources(pt->base.wuss),
                    pt->pals.names[pt->pals.groups[group].start +
                                   event->data.menu_select.index]);
      rc    = painting_palette_load(pt, path);
      painting_palette_shade(pt);
      return rc;
    }
    if (event->data.menu_select.menu == &pt->scale_menu)
    {
      size2d_t was;
      box_t    dirty;

      pt->held = 0;
      was      = paintingdoc_bitmap(pt->doc)->size;
      dirty    = paintingdoc_scale(pt->doc, painting_scaled_size(pt,
                                     event->data.menu_select.index));
      return painting_changed(pt, was, &dirty);
    }
    if (event->data.menu_select.menu == &pt->grid_menu)
    {
      pt->grid = painting_grid_sizes[event->data.menu_select.index];
      wuss_menu_tick_exclusive_live(pt->base.menu_handle, &pt->grid_menu,
                                    event->data.menu_select.index);
      wuss_window_invalidate_visible(pt->base.window);
      return result_OK;
    }
    if (event->data.menu_select.menu == &pt->display.dithering)
    {
      pt->dithering = displaymenu_select(&pt->display, pt->base.menu_handle,
                                         event->data.menu_select.index);
      wuss_window_invalidate_visible(pt->base.window);
      return result_OK;
    }
    if (event->data.menu_select.menu == &pt->display.menu)
    {
      if (event->data.menu_select.index == DISPLAYMENU_FIT_SCREEN)
        return painting_fit_view(pt, 1);
      if (event->data.menu_select.index == DISPLAYMENU_FIT_WINDOW)
        return painting_fit_view(pt, 0);
      return result_OK;
    }
    if (event->data.menu_select.menu == &pt->view_menu &&
        event->data.menu_select.index == PAINTING_VIEW_TILED)
      return painting_toggle_tiled(pt);
    if (event->data.menu_select.menu == &pt->view_menu)
      return painting_view_toggle(pt, event->data.menu_select.index);
    return result_OK;

  case wuss_EVENT_MESSAGE:
    if (pt->base.window == NULL || window != pt->base.window)
      return result_OK;
    return taskapp_window_data_load(pt->base.wuss, pt->base.delegate, pt,
                                    (taskapp_data_load_fn_t) painting_load,
                                    event->data.message);

  case wuss_EVENT_IDLE:
    if (pt->base.window == NULL)
      return result_OK;

    /* the spray keeps building while the button is held still */
    if (pt->held && pt->tool == painting_TOOL_SPRAY)
    {
      box_t dirty;

      dirty = painting_spray(pt, pt->last);
      painting_invalidate_box(pt, &dirty);
      painting_title(pt);
    }

    if (!paintingdoc_has_selection(pt->doc))
      return result_OK;

    if (++pt->ants_tick >= PAINTING_ANTS_IDLES)
    {
      pt->ants_tick  = 0;
      pt->ants_phase = (pt->ants_phase + 1) & 7;
      painting_invalidate_ants(pt);
    }
    return result_OK;

  case wuss_EVENT_CLOSE_ADJUST:
    if (window != pt->base.window)
      return result_OK;
    return task_close_adjust(pt->base.wuss, pt->base.delegate, window,
                             pt->base.path, event);

  case wuss_EVENT_CLOSE:
    if (pt->tone_editor != NULL &&
        window == wuss_dialogue_window(toneedit_dialogue(pt->tone_editor)))
    {
      wuss_dialogue_handle_close(toneedit_dialogue(pt->tone_editor), window);
      return result_OK;
    }
    /* the toolbars and pane belong to the canvas, so they close with it */
    pt->base.window = NULL;
    pt->toolbox     = NULL;
    pt->optionbar   = NULL;
    pt->sizebar     = NULL;
    pt->layerbar    = NULL;
    /* the picker is on a task of its own, so would outlive the canvas */
    wuss_colourpicker_destroy(pt->picker);
    pt->picker      = NULL;
    wuss_colourramp_destroy(pt->ramp_editor);
    pt->ramp_editor = NULL;
    wuss_stringset_destroy(pt->sizebar_set);
    pt->sizebar_set = NULL;
    toneedit_destroy(pt->tone_editor);
    pt->tone_editor = NULL;
    return result_OK;

  case wuss_EVENT_QUIT:
    wuss_colourpicker_destroy(pt->picker);
    wuss_colourramp_destroy(pt->ramp_editor);
    wuss_stringset_destroy(pt->sizebar_set);
    toneedit_destroy(pt->tone_editor);
    tonemap_destroy(pt->tone);
    displaymenu_scale_put(&painting_scaleview, pt, &pt->scaleview);
    paintingnew_destroy(pt->resize);
    promptbox_destroy(pt->feather);
    wuss_saveas_destroy(pt->pal_saveas);
    free(pt->lasso);
    if (pt->doc != NULL && --painting_docs == 0)
      paintingdoc_clip_free(&painting_clip);
    paintingdoc_destroy(pt->doc);
    return result_OK;

  default:
    return result_OK;
  }
}

#endif /* WUSS_APP */
