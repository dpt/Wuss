/* wuss/tasks/extracting/extracting.c -- tile from a photograph task */

#ifdef WUSS_APP

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef FORTIFY
#include "fortify/fortify.h"
#endif

#include "base/utils.h"
#include "framebuf/bitmap.h"
#include "framebuf/quadtile.h"
#include "geom/point.h"
#include "io/path.h"
#include "wuss/component/dialogue.h"
#include "wuss/component/saveas.h"
#include "wuss/component/scaleview.h"
#include "wuss/menu.h"
#include "wuss/window.h"

#include "../common/common.h"
#include "../common/confdlg.h"
#include "../common/displaymenu.h"

#include "../apps.h"
#include "../common/taskapp.h"

#define EXTRACTING_HANDLESZ 9 /* side of a handle, in screen pixels */
#define EXTRACTING_REACH    7 /* how far from its middle a press takes it */

/* What a drag moves. Below EXTRACTING_EDGE it is the corner of that number. */
enum
{
  EXTRACTING_NOTHING = -1,
  EXTRACTING_EDGE    = 4, /* + n: the corners n and n + 1 */
  EXTRACTING_PATCH   = 8  /* all four corners */
};

/* Main menu rows */
enum
{
  EXTRACTING_MENU_DISPLAY,
  EXTRACTING_MENU_SAVE,
  EXTRACTING_MENU_SIZE,
  EXTRACTING_MENU_CONFIG,
  EXTRACTING_MENU_RESET,
  EXTRACTING_MENU_SHOW,
  EXTRACTING_MENU_SHIFT,
  EXTRACTING_MENU__LIMIT
};

/* ----------------------------------------------------------------------- */

static const int extracting_sizes[] = { 64, 128, 256, 512, 1024 };
static const char *const extracting_size_names[] =
{
  "64 x 64", "128 x 128", "256 x 256", "512 x 512", "1024 x 1024"
};

static const quadtile_params_t extracting_defaults = { 50, 10, 0 };

/* The Configuration dialogue */
static const confdlg_row_t extracting_rows[] =
{
  { "Even light", 0, 100, 0, offsetof(quadtile_params_t, evenness) },
  { "Overlap", 0, quadtile_MAX_OVERLAP, 0,
    offsetof(quadtile_params_t, overlap) },
  { "Sharpness", 0, 100, 0, offsetof(quadtile_params_t, sharpness) }
};

/* ----------------------------------------------------------------------- */

/* Window's task: cuts a tile out of a photograph dropped on it (DataLoad),
 * with DPTLib's quadtile. The main window shows the photograph and the patch
 * to cut, whose corners, edges and inside drag. A second window shows the
 * tile. Save writes the tile as a PNG. */
typedef struct extracting_task
{
  taskapp_instance_t base;
  bitmap_t           photo; /* owned base: rgba8888; NULL base until the first
                             * DataLoad */
  char               path[DPTLIB_MAXPATH];
  char               name[TASKAPP_IMAGE_NAME_MAX]; /* leafname less the
                                                    * extension */
  int                photo_alpha; /* nonzero: photo has transparent pixels */

  point_t            corners[4]; /* of the patch, in photo pixels, as
                                  * quadtile_make takes them. Always valid. */
  int                dragging;   /* EXTRACTING_NOTHING unless SELECT is held */
  point_t            press;      /* where the drag began, in the document */
  point_t            start[4];   /* the corners then */

  wuss_window_t     *tile_window; /* NULL while closed */
  bitmap_t           tile;        /* owned base: rgba8888 */
  int                tile_alpha;
  int                stale; /* nonzero: the patch has moved since the tile was
                             * cut. Cutting takes too long to do at every
                             * move of a drag, so waits until it is needed. */
  int                side;  /* of the tile, in pixels */
  int                shift; /* nonzero: show the tile moved by half its size,
                             * so that its seams are in the middle */
  quadtile_params_t  config;
  confdlg_t          conf;

  screen_dither_t    dithering; /* how both are blitted to the screen */
  int                scale;     /* percent the photo is shown at */
  wuss_scaleview_t  *scaleview; /* borrowed: extracting_scaleview's */

  wuss_menu_item_t   size_items[NELEMS(extracting_sizes)];
  wuss_menu_t        size_menu;
  displaymenu_t      display; /* "Display" submenu */
  wuss_menu_item_t   menu_items[EXTRACTING_MENU__LIMIT];
}
extracting_task_t;

/* one "Scale view" dialogue for every instance */
static displaymenu_scale_t extracting_scaleview;

/* ----------------------------------------------------------------------- */

/* Tick the current settings, and shade the row that opens the tile's window
 * while that is open, whether or not the menu is open. */
static void extracting_menu_update(extracting_task_t *task)
{
  int i;

  for (i = 0; extracting_sizes[i] != task->side; i++)
    ;
  wuss_menu_tick_exclusive_live(task->base.menu_handle, &task->size_menu, i);
  wuss_menu_tick_item_live(task->base.menu_handle, &task->base.menu,
                           EXTRACTING_MENU_SHIFT, task->shift);
  wuss_menu_disable_item_live(task->base.menu_handle, &task->base.menu,
                              EXTRACTING_MENU_SHOW, task->tile_window != NULL);
}

/* Name the windows and the file to save after the photograph. */
static void extracting_retitle(extracting_task_t *task)
{
  char leafname[TASKAPP_IMAGE_NAME_MAX + 16];

  snprintf(leafname, sizeof(leafname), "%s-tile.png", task->name);
  wuss_saveas_set_leafname(task->base.saveas, leafname);
  if (task->base.window != NULL)
    task_set_doc_title(task->base.window, path_leaf(task->path), "Extracting",
                       0, task->scale);
  if (task->tile_window != NULL)
    task_set_doc_title(task->tile_window, leafname, "Extracting", 0, 0);
}

/* Fit the main window to the photograph, opening it if need be. */
static result_t extracting_fit(extracting_task_t *task)
{
  return task_window_fit(task->base.delegate, &task->base.window, "Extracting",
                         wuss_WINDOW_DEFAULT | wuss_WINDOW_FOCUSABLE |
                         wuss_WINDOW_GRAB_SCROLL,
                         wuss_NO_BACKDROP, /* the photograph covers it all */
                         displaymenu_scaled_size(task->photo.size,
                                                 task->scale),
                         SIZE2D(0, 0));
}

/* Open the tile's window, if it is not open. */
static result_t extracting_open_tile(extracting_task_t *task)
{
  result_t     rc;
  wuss_place_t place;

  if (task->tile_window != NULL)
    return result_OK;

  place = task_place_after(task->base.window);
  rc = wuss_window_create_at(task->base.delegate, &place, task->tile.size,
                             "Extracting",
                             wuss_WINDOW_DEFAULT | wuss_WINDOW_FOCUSABLE |
                             wuss_WINDOW_GRAB_SCROLL,
                             wuss_NO_BACKDROP, /* the tile covers it all */
                             task->tile.size, SIZE2D(0, 0),
                             &task->tile_window);
  if (rc != result_OK)
    return rc;

  extracting_retitle(task);
  extracting_menu_update(task);

  return result_OK;
}

/* Cut the tile afresh. A failure keeps the current tile. */
static result_t extracting_cut(extracting_task_t *task)
{
  result_t rc;
  bitmap_t tile;

  tile.base = NULL;
  rc = bitmap_create(NULL, &tile, SIZE2D(task->side, task->side),
                     pixelfmt_rgba8888, NULL);
  if (rc == result_OK)
    rc = quadtile_make(NULL, &task->photo, task->corners, &task->config,
                       &tile);
  if (rc != result_OK)
  {
    free(tile.base);
    return rc;
  }

  free(task->tile.base);
  task->tile       = tile;
  task->tile_alpha = bitmap_has_transparency(&task->tile);
  task->stale      = 0;

  return result_OK;
}

/* Cut the tile afresh and fit its window, if open, to it. */
static result_t extracting_remake(extracting_task_t *task)
{
  result_t rc;
  int      was;

  was = task->tile.size.w;
  rc  = extracting_cut(task);
  if (rc != result_OK)
    return rc;

  extracting_menu_update(task);
  if (task->tile_window == NULL)
    return result_OK;

  if (task->tile.size.w != was)
  {
    rc = wuss_window_resize(task->tile_window, task->tile.size);
    if (rc == result_OK)
      rc = wuss_window_set_doc(task->tile_window, task->tile.size);
  }
  wuss_window_invalidate_visible(task->tile_window);

  return rc;
}

/* confdlg_applied_fn_t */
static result_t extracting_applied(extracting_task_t *task, int old)
{
  NOT_USED(old);

  return task->photo.base != NULL ? extracting_remake(task) : result_OK;
}

static const confdlg_desc_t extracting_conf =
{
  extracting_rows, NELEMS(extracting_rows),
  &extracting_defaults, sizeof(extracting_defaults),
  (confdlg_applied_fn_t) extracting_applied
};

/* Put the patch in the middle of the photograph, half its size. */
static void extracting_reset(extracting_task_t *task)
{
  size2d_t size;
  int      x, y;

  size = task->photo.size;
  x    = size.w / 4;
  y    = size.h / 4;

  task->dragging   = EXTRACTING_NOTHING;
  task->corners[0] = POINT(x, y);
  task->corners[1] = POINT(size.w - x, y);
  task->corners[2] = POINT(size.w - x, size.h - y);
  task->corners[3] = POINT(x, size.h - y);
}

/* Set the view's scale to percent, clamped, refitting the window. */
static result_t extracting_scale(extracting_task_t *task, int percent)
{
  result_t             rc;
  displaymenu_anchor_t anchor;

  if (task->base.window == NULL)
    return result_OK;

  anchor      = displaymenu_anchor_get(task->base.wuss, task->base.window,
                                       POINT(0, 0), task->scale);
  task->scale = CLAMP(percent, wuss_SCALEVIEW_MIN, wuss_SCALEVIEW_MAX);
  task->dragging = EXTRACTING_NOTHING; /* its press was at the old scale */
  extracting_retitle(task);
  if (task == extracting_scaleview.owner)
    (void) wuss_scaleview_set_percent(task->scaleview, task->scale);

  rc = extracting_fit(task);
  displaymenu_anchor_restore(&anchor, task->base.window, POINT(0, 0),
                             task->scale);

  return rc;
}

/* Fit the view to the screen (to_screen non-zero) or to the window. */
static result_t extracting_fit_view(extracting_task_t *task, int to_screen)
{
  result_t rc;

  if (task->base.window == NULL)
    return result_OK;

  rc = extracting_scale(task, displaymenu_fit_percent(task->base.window,
                                                      to_screen,
                                                      task->photo.size));
  if (rc == result_OK && to_screen)
    (void) wuss_window_place(task->base.window, &displaymenu_fit_place);

  return rc;
}

/* ----------------------------------------------------------------------- */

/* wuss_saveas_save_fn_t: opaque is the extracting_task_t */
static result_t extracting_save(const char *path, void *opaque)
{
  result_t           rc;
  extracting_task_t *task;

  task = opaque;
  if (task->tile.base == NULL)
    return result_BAD_ARG;

  rc = task->stale ? extracting_cut(task) : result_OK;
  if (rc != result_OK)
    return rc;

  return bitmap_save_png(NULL, &task->tile, path);
}

/* taskapp_desc_t::bitmap: instance is the extracting_task_t */
static const bitmap_t *extracting_bitmap(void *instance)
{
  extracting_task_t *task;

  task = instance;
  if (task->stale && extracting_cut(task) != result_OK)
    return NULL;

  return task->tile.base != NULL ? &task->tile : NULL;
}

/* Cut from next, an rgba8888 bitmap whose pixels it takes, named path and
 * name. A failure keeps the current photograph. */
static result_t extracting_take(extracting_task_t *task,
                                const bitmap_t    *next,
                                const char        *path,
                                const char        *name)
{
  result_t rc;
  bitmap_t old;
  point_t  corners[4];

  old = task->photo;
  memcpy(corners, task->corners, sizeof(corners));

  task->photo = *next;
  extracting_reset(task);
  rc = extracting_remake(task);
  if (rc == result_OK)
    rc = extracting_fit(task);
  if (rc != result_OK)
  {
    free(task->photo.base);
    task->photo = old;
    memcpy(task->corners, corners, sizeof(corners));
    if (old.base != NULL)
      (void) extracting_remake(task);
    return rc;
  }

  free(old.base);
  task->photo_alpha = bitmap_has_transparency(&task->photo);
  snprintf(task->path, sizeof(task->path), "%s", path);
  snprintf(task->name, sizeof(task->name), "%s", name);
  extracting_retitle(task);
  wuss_window_invalidate_visible(task->base.window);

  return extracting_open_tile(task);
}

/* Load the image at path and cut from it. */
static result_t extracting_show(extracting_task_t *task, const char *path)
{
  result_t rc;
  char     name[TASKAPP_IMAGE_NAME_MAX];
  bitmap_t next;

  rc = task_image_load(path, name, sizeof(name), &next, "extracting");
  if (rc != result_OK)
    return rc;

  /* an opaque image loads as rgbx8888, with its spare bytes already 0xFF */
  next.format = pixelfmt_rgba8888;

  return extracting_take(task, &next, path, name);
}

/* ----------------------------------------------------------------------- */

/* The windows open with the first photograph. */
static result_t extracting_init(extracting_task_t *task)
{
  result_t rc;
  int      i;

  task->dragging  = EXTRACTING_NOTHING;
  task->side      = 256;
  task->config    = extracting_defaults;
  task->dithering = screen_DITHER_BLUE_NOISE;
  task->scale     = 100;

  rc = displaymenu_scale_get(&extracting_scaleview, task->base.wuss,
                             (displaymenu_scale_fn_t) extracting_scale,
                             &task->scaleview);
  if (rc != result_OK)
    return rc;

  for (i = 0; i < NELEMS(extracting_sizes); i++)
    WUSS_MENU_ITEM(task->size_items, i, extracting_size_names[i],
                   wuss_MENU_ITEM_NONE);
  WUSS_MENU_TITLE(task->size_menu, "Tile size", task->size_items,
                  NELEMS(task->size_items));

  displaymenu_init(&task->display, task->dithering);
  displaymenu_add_scale(&task->display,
                        wuss_scaleview_window(task->scaleview));
  WUSS_MENU_ITEM_MENU(task->menu_items, EXTRACTING_MENU_DISPLAY, "Display",
                      wuss_MENU_ITEM_NONE, &task->display.menu);
  taskapp_save_row(&task->base, task->menu_items, EXTRACTING_MENU_SAVE,
                   wuss_MENU_ITEM_DASHED);
  WUSS_MENU_ITEM_MENU(task->menu_items, EXTRACTING_MENU_SIZE, "Tile size",
                      wuss_MENU_ITEM_DASHED, &task->size_menu);
  WUSS_MENU_ITEM(task->menu_items, EXTRACTING_MENU_CONFIG, "Configuration",
                 wuss_MENU_ITEM_BORROWED_SUBMENU | wuss_MENU_ITEM_PRE_OPEN);
  WUSS_MENU_ITEM_SHORTCUT(task->menu_items, EXTRACTING_MENU_RESET,
                          "Reset patch", wuss_MENU_ITEM_NONE, "R");
  WUSS_MENU_ITEM(task->menu_items, EXTRACTING_MENU_SHOW, "Show tile",
                 wuss_MENU_ITEM_DASHED);
  WUSS_MENU_ITEM(task->menu_items, EXTRACTING_MENU_SHIFT, "Shift tile",
                 wuss_MENU_ITEM_NONE);
  WUSS_MENU_TITLE(task->base.menu, "Extracting", task->menu_items,
                  EXTRACTING_MENU__LIMIT);

  rc = confdlg_create(&task->conf, &task->base, &extracting_conf,
                      &task->config);
  if (rc != result_OK)
    return rc;

  task->menu_items[EXTRACTING_MENU_CONFIG].window =
    wuss_dialogue_window(task->conf.dialogue);

  return result_OK;
}

/* ----------------------------------------------------------------------- */

/* Where handle i, a corner or EXTRACTING_EDGE + n, is in the document */
static point_t extracting_handle_at(const extracting_task_t *task, int i)
{
  const point_t *a, *b;

  /* a corner is halfway from itself to itself */
  a = &task->corners[i & 3];
  b = i < EXTRACTING_EDGE ? a : &task->corners[(i + 1) & 3];

  return POINT((int) ((int64_t) (a->x + b->x) * task->scale / 200),
               (int) ((int64_t) (a->y + b->y) * task->scale / 200));
}

/* What a press at p, in the document, would drag */
static int extracting_hit(const extracting_task_t *task, point_t p)
{
  int     i;
  point_t a, b;
  int64_t side;
  int     left, right;

  for (i = 0; i < EXTRACTING_PATCH; i++)
  {
    a = extracting_handle_at(task, i);
    if (abs(a.x - p.x) <= EXTRACTING_REACH &&
        abs(a.y - p.y) <= EXTRACTING_REACH)
      return i;
  }

  /* a point inside is on the same side of every edge */
  left  = 0;
  right = 0;
  for (i = 0; i < 4; i++)
  {
    a      = extracting_handle_at(task, i);
    b      = extracting_handle_at(task, (i + 1) & 3);
    side   = (int64_t) (b.x - a.x) * (p.y - a.y) -
             (int64_t) (b.y - a.y) * (p.x - a.x);
    left  |= side < 0;
    right |= side > 0;
  }

  return left && right ? EXTRACTING_NOTHING : EXTRACTING_PATCH;
}

/* Move what is being dragged to follow the pointer, at p in the document. It
 * stops at the photograph's edges, and where the patch would turn inside out. */
static void extracting_drag(extracting_task_t *task, point_t p)
{
  int     i;
  int     moves[4];
  int     dx, dy;
  point_t next[4];

  dx = (int) ((int64_t) (p.x - task->press.x) * 100 / task->scale);
  dy = (int) ((int64_t) (p.y - task->press.y) * 100 / task->scale);
  for (i = 0; i < 4; i++)
  {
    moves[i] = task->dragging == EXTRACTING_PATCH || task->dragging == i ||
               task->dragging == EXTRACTING_EDGE + i ||
               task->dragging == EXTRACTING_EDGE + ((i + 3) & 3);
    if (moves[i])
    {
      dx = CLAMP(dx, -task->start[i].x, task->photo.size.w - task->start[i].x);
      dy = CLAMP(dy, -task->start[i].y, task->photo.size.h - task->start[i].y);
    }
  }

  for (i = 0; i < 4; i++)
    next[i] = moves[i] ? POINT(task->start[i].x + dx, task->start[i].y + dy)
                       : task->start[i];
  if (!quadtile_valid(next) ||
      memcmp(next, task->corners, sizeof(next)) == 0)
    return;

  memcpy(task->corners, next, sizeof(next));
  task->stale = 1;
  wuss_window_invalidate_visible(task->base.window);
  if (task->tile_window != NULL)
    wuss_window_invalidate_visible(task->tile_window);
}

static result_t extracting_open_menu(extracting_task_t *task)
{
  result_t rc;

  rc = wuss_scaleview_set_percent(task->scaleview, task->scale);
  if (rc != result_OK)
    return rc;
  extracting_scaleview.owner = task;
  extracting_menu_update(task);

  return wuss_menu_open_at_pointer(task->base.delegate, &task->base.menu,
                                   &task->base.menu_handle);
}

/* MENU opens the menu. In the main window SELECT drags the patch, and any
 * other drag there or in the tile's window scrolls. */
static result_t extracting_mouse(extracting_task_t  *task,
                                 wuss_window_t      *window,
                                 const wuss_event_t *event)
{
  point_t point;

  if (window != task->base.window && window != task->tile_window)
    return result_OK;

  point = event->data.mouse.point;

  if (event->data.mouse.action == wuss_MOUSE_DOWN)
  {
    if (event->data.mouse.button & wuss_BUTTON_MENU)
      return extracting_open_menu(task);

    if (window == task->base.window &&
        (event->data.mouse.button & wuss_BUTTON_SELECT))
      task->dragging = extracting_hit(task, point);
    if (task->dragging == EXTRACTING_NOTHING)
      return wuss_drag_start_grab(window);

    task->press = point;
    memcpy(task->start, task->corners, sizeof(task->start));
  }

  if (window != task->base.window)
    return result_OK;

  if (event->data.mouse.action == wuss_MOUSE_UP)
    task->dragging = EXTRACTING_NOTHING;
  else if (event->data.mouse.action == wuss_MOUSE_MOVE &&
           task->dragging != EXTRACTING_NOTHING)
    extracting_drag(task, point);

  wuss_window_set_pointer(window, task->dragging != EXTRACTING_NOTHING ||
                                  extracting_hit(task, point) !=
                                  EXTRACTING_NOTHING
                                  ? wuss_POINTER_SHAPE_GRAB
                                  : wuss_POINTER_SHAPE_ARROW);

  return result_OK;
}

/* ----------------------------------------------------------------------- */

/* Draw the patch's outline and handles over the photograph, whose top left is
 * at origin. White on black shows on any photograph. */
static void extracting_draw_patch(const extracting_task_t *task,
                                  screen_t                *scr,
                                  point_t                  origin)
{
  static const int widths[] = { 3, 1 };

  colour_t colours[2];
  point_t  at[EXTRACTING_PATCH];
  int      i, k;
  int      size;

  colours[0] = colour_rgb(0x00, 0x00, 0x00);
  colours[1] = colour_rgb(0xFF, 0xFF, 0xFF);

  for (i = 0; i < EXTRACTING_PATCH; i++)
  {
    at[i]    = extracting_handle_at(task, i);
    at[i].x += origin.x;
    at[i].y += origin.y;
  }

  for (k = 0; k < 2; k++)
    for (i = 0; i < 4; i++)
      screen_draw_thick_line(scr, at[i].x, at[i].y, at[(i + 1) & 3].x,
                             at[(i + 1) & 3].y, widths[k], colours[k]);

  for (k = 0; k < 2; k++)
    for (i = 0; i < EXTRACTING_PATCH; i++)
    {
      size = EXTRACTING_HANDLESZ - k * 2;
      screen_fill_square(scr, at[i].x - size / 2, at[i].y - size / 2, size,
                         colours[k]);
    }
}

/* Draw the tile, or four of it if it is shifted, with its top left at
 * origin. */
static result_t extracting_draw_tile(const extracting_task_t *task,
                                     screen_t                *scr,
                                     point_t                  origin)
{
  result_t rc;
  int      n;
  int      x, y;

  n = task->shift ? 2 : 1;
  if (task->shift)
  {
    origin.x -= task->side / 2;
    origin.y -= task->side / 2;
  }

  rc = result_OK;
  for (y = 0; rc == result_OK && y < n; y++)
    for (x = 0; rc == result_OK && x < n; x++)
      rc = screen_copy_bitmap_dithered(scr, origin.x + x * task->side,
                                       origin.y + y * task->side, &task->tile,
                                       task->dithering);

  return rc;
}

static result_t extracting_redraw(extracting_task_t  *task,
                                  wuss_window_t      *window,
                                  const wuss_event_t *event)
{
  result_t     rc;
  int          is_tile;
  const box_t *bounds;
  screen_t    *scr;
  point_t      origin;

  is_tile = window == task->tile_window;
  if ((!is_tile && window != task->base.window) || task->photo.base == NULL)
    return result_OK;

  if (is_tile && task->stale)
  {
    rc = extracting_cut(task);
    if (rc != result_OK)
      return rc;
  }

  bounds = event->data.redraw.bounds;
  scr    = event->data.redraw.scr;
  origin = POINT(bounds->x0 - event->data.redraw.scroll.x,
                 bounds->y0 - event->data.redraw.scroll.y);
  if (is_tile ? task->tile_alpha : task->photo_alpha)
    task_draw_checks(scr, bounds, origin);
  if (is_tile)
    return extracting_draw_tile(task, scr, origin);

  rc = displaymenu_draw(scr, origin.x, origin.y, &task->photo, task->scale,
                        task->dithering);
  extracting_draw_patch(task, scr, origin);

  return rc;
}

/* ----------------------------------------------------------------------- */

static result_t extracting_menu_select(extracting_task_t  *task,
                                       const wuss_event_t *event)
{
  const wuss_menu_t *menu;
  int                index;

  menu  = event->data.menu_select.menu;
  index = event->data.menu_select.index;

  /* display only: the tile itself is unchanged */
  if (menu == &task->display.dithering)
  {
    task->dithering = displaymenu_select(&task->display,
                                         task->base.menu_handle, index);
    wuss_window_invalidate_visible(task->base.window);
    if (task->tile_window != NULL)
      wuss_window_invalidate_visible(task->tile_window);
    return result_OK;
  }

  if (menu == &task->display.menu && (index == DISPLAYMENU_FIT_SCREEN ||
                                      index == DISPLAYMENU_FIT_WINDOW))
    return extracting_fit_view(task, index == DISPLAYMENU_FIT_SCREEN);

  if (menu == &task->size_menu)
  {
    task->side = extracting_sizes[index];
    return extracting_remake(task);
  }

  if (menu != &task->base.menu)
    return result_OK;

  switch (index)
  {
  case EXTRACTING_MENU_RESET:
    extracting_reset(task);
    wuss_window_invalidate_visible(task->base.window);
    return extracting_remake(task);

  case EXTRACTING_MENU_SHOW:
    return extracting_open_tile(task);

  case EXTRACTING_MENU_SHIFT:
    task->shift = !task->shift;
    extracting_menu_update(task);
    if (task->tile_window != NULL)
      wuss_window_invalidate_visible(task->tile_window);
    return result_OK;

  default:
    return result_OK;
  }
}

static result_t extracting_key(extracting_task_t  *task,
                               wuss_window_t      *window,
                               const wuss_event_t *event)
{
  result_t rc;
  int      percent;

  if (window != task->base.window && window != task->tile_window)
    return result_WUSS_KEY_UNCLAIMED;
  if (!task_key_is_plain(task->base.delegate, &task->base.menu, event, &rc))
    return rc;

  percent = displaymenu_zoom_key(event->data.key.code,
                                 event->data.key.modifiers, task->scale);
  if (window != task->base.window || percent == 0)
    return result_WUSS_KEY_UNCLAIMED;

  return extracting_scale(task, percent);
}

static result_t extracting_handle(wuss_window_t      *window,
                                  const wuss_event_t *event,
                                  void               *task_data)
{
  extracting_task_t *task;
  int                percent;

  task = task_data;

  switch (event->kind)
  {
  case wuss_EVENT_REDRAW:
    return extracting_redraw(task, window, event);

  case wuss_EVENT_MOUSE:
    return extracting_mouse(task, window, event);

  case wuss_EVENT_SCROLL:
    if (window != task->base.window)
      return result_OK;
    percent = displaymenu_zoom_wheel(event, task->scale);
    return percent > 0 ? extracting_scale(task, percent) : result_OK;

  case wuss_EVENT_KEY:
    return extracting_key(task, window, event);

  case wuss_EVENT_MENU_SELECT:
    return extracting_menu_select(task, event);

  case wuss_EVENT_MESSAGE:
    if (window == NULL ||
        (window != task->base.window && window != task->tile_window))
      return result_OK;
    return taskapp_window_data_load(task->base.wuss, task->base.delegate, task,
                                    (taskapp_data_load_fn_t) extracting_show,
                                    event->data.message);

  case wuss_EVENT_CLOSE_ADJUST:
    if (window != task->base.window)
      return result_OK;
    return task_close_adjust(task->base.wuss, task->base.delegate, window,
                             task->path, event);

  case wuss_EVENT_CLOSE:
    if (window == task->tile_window)
    {
      task->tile_window = NULL;
      extracting_menu_update(task);
    }
    else if (window == task->base.window)
    {
      if (task->tile_window != NULL)
        wuss_window_destroy(task->tile_window);
      if (extracting_scaleview.owner == task)
        extracting_scaleview.owner = NULL;
    }
    return confdlg_event(&task->conf, window, event);

  case wuss_EVENT_QUIT:
    displaymenu_scale_put(&extracting_scaleview, task, &task->scaleview);
    free(task->tile.base);
    free(task->photo.base);
    return confdlg_event(&task->conf, window, event);

  case wuss_EVENT_ICON:
  case wuss_EVENT_PRE_SHOW:
  case wuss_EVENT_RELAYOUT:
    return confdlg_event(&task->conf, window, event);

  default:
    return result_OK;
  }
}

const taskapp_desc_t extracting_desc =
{
  .name             = "Extracting",
  .purpose          = "Tiles from photographs",
  .data_load        = (taskapp_data_load_fn_t) extracting_show,
  .flags            = taskapp_desc_FLAG_DROP_ONLY |
                      taskapp_desc_FLAG_ALL_WINDOWS,
  .instance_size    = sizeof(extracting_task_t),
  .init             = (taskapp_init_fn_t) extracting_init,
  .handle           = extracting_handle,
  .save             = extracting_save,
  .bitmap           = extracting_bitmap,
  .data_load_bitmap = taskapp_take_bitmap,
  .take_image       = (taskapp_take_image_fn_t) extracting_take,
  .edits            = taskapp_image_types
};

result_t extracting_app_create(wuss_t *wuss)
{
  return taskapp_install(wuss, &extracting_desc);
}

#endif /* WUSS_APP */
