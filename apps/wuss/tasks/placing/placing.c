/* wuss/tasks/placing/placing.c -- image placing task */

#ifdef WUSS_APP

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef FORTIFY
#include "fortify/fortify.h"
#endif

#include "base/debug.h"
#include "base/utils.h"
#include "framebuf/bitmap.h"
#include "framebuf/screen.h"
#include "geom/box.h"
#include "geom/inset.h"
#include "geom/stage.h"
#include "text/numfmt.h"
#include "utils/array.h"
#include "wuss/component/info.h"
#include "wuss/gadget/rubberband.h"
#include "wuss/menu.h"
#include "wuss/message.h"
#include "wuss/window.h"

#include "../apps.h"
#include "../common/taskapp.h"
#include "../common/common.h"
#include "../common/displaymenu.h"
#include "../painting/painting-new.h"
#include "placing-arrange.h"
#include "placing-history.h"

/* ----------------------------------------------------------------------- */

#define PLACING_PAGE_W     640 /* to start with */
#define PLACING_PAGE_H     480
#define PLACING_PASTEBOARD 64 /* least space beside the page, both sides */
#define PLACING_KEEP       16 /* pixels of an image that stay on the page */
#define PLACING_CASCADE    16 /* offset of an image dropped on another */

/* rows of the menu */
enum
{
  PLACING_MENU_INFO,
  PLACING_MENU_SAVE,
  PLACING_MENU_EDIT,
  PLACING_MENU_DISPLAY,
  PLACING_MENU_CANVAS,
  PLACING_MENU_OBJECT,
  PLACING_MENU__LIMIT
};

/* rows of the Edit submenu */
enum
{
  PLACING_EDIT_UNDO,
  PLACING_EDIT_REDO,
  PLACING_EDIT_DELETE,
  PLACING_EDIT_SELECT_ALL,
  PLACING_EDIT_CLEAR_SELECTION,
  PLACING_EDIT__LIMIT
};

/* rows of the Object submenu */
enum
{
  PLACING_OBJECT_FRONT,
  PLACING_OBJECT_BACK,
  PLACING_OBJECT_ARRANGE,
  PLACING_OBJECT__LIMIT
};

/* window's task: a page on a stage, holding images dropped on it at their
 * native size. An image can overhang the page's edges. */
typedef struct placing_task
{
  taskapp_instance_t   base;
  stageconfig_t        stagecfg;
  placing_doc_t        doc;
  placing_history_t    history;
  screen_dither_t      dithering;
  wuss_rubberband_t    band;
  int                  pressed;  /* a selected image is held: moves drag it */
  int                  dragging; /* that press has passed the drag threshold */
  point_t              press;    /* where, in the work area */
  point_t              dragged;  /* how far the selection has moved since */
  int                  menu_selected; /* the selection is an image that MENU
                                       * selected, for as long as its menu is
                                       * open */
  paintingnew_t       *canvas; /* owned: the Canvas dialogue */
  wuss_info_t         *info;   /* owned: the Info box */
  placing_arrangedlg_t arrange;
  displaymenu_t        display;
  wuss_menu_item_t     menu_items[PLACING_MENU__LIMIT];
  wuss_menu_t          edit_menu;
  wuss_menu_item_t     edit_items[PLACING_EDIT__LIMIT];
  wuss_menu_t          object_menu;
  wuss_menu_item_t     object_items[PLACING_OBJECT__LIMIT];
}
placing_task_t;

/* ----------------------------------------------------------------------- */

/* Lay out the stage in a work area of size area. Returns the document's
 * size. */
static size2d_t placing_stage(const placing_task_t *task,
                              size2d_t              area,
                              stagebox_t           *boxes,
                              size_t               *nboxes)
{
  size2d_t sz;

  stage_generate(&task->stagecfg, area.w, area.h, task->doc.page.w,
                 task->doc.page.h, &sz.w, &sz.h, boxes, nboxes);
  return sz;
}

/* The page's top left in the work area. The stage lays out with y up, so flip
 * it. */
static point_t placing_origin(const placing_task_t *task)
{
  box_t      content;
  stagebox_t boxes[stage_MAX_BOXES];
  size_t     nboxes;
  size2d_t   sz;

  wuss_window_get_content_bounds(task->base.window, &content);
  sz = placing_stage(task, box_size(&content), boxes, &nboxes);

  /* the content box is always first */
  return POINT(boxes[0].box.x0, sz.h - boxes[0].box.y1);
}

/* An item's box, for a page whose top left is at origin */
static box_t placing_item_box(const placing_item_t *item, point_t origin)
{
  box_t box = BOX_POS_SIZE(origin.x + item->pos.x, origin.y + item->pos.y,
                           item->bitmap.size.w, item->bitmap.size.h);

  return box;
}

/* Redraw an item and its selection outline */
static void placing_invalidate(const placing_task_t *task,
                               const placing_item_t *item)
{
  box_t box;

  box = placing_item_box(item, placing_origin(task));
  box_grow(&box, 1);
  wuss_window_invalidate(task->base.window, &box);
}

/* The frontmost item at p in the work area, or -1 */
static int placing_hit(const placing_task_t *task, point_t p)
{
  point_t origin;
  int     i;
  box_t   box;

  origin = placing_origin(task);
  for (i = task->doc.nitems - 1; i >= 0; i--)
  {
    box = placing_item_box(&task->doc.items[i], origin);
    if (box_contains_point(&box, p.x, p.y))
      break;
  }

  return i;
}

/* Limit a move of delta so that some of item stays on the page, and so in
 * reach */
static point_t placing_limit(const placing_task_t *task,
                             const placing_item_t *item,
                             point_t               delta)
{
  int keep_w, keep_h;

  keep_w  = MIN(PLACING_KEEP, MIN(item->bitmap.size.w, task->doc.page.w));
  keep_h  = MIN(PLACING_KEEP, MIN(item->bitmap.size.h, task->doc.page.h));
  delta.x = CLAMP(delta.x, keep_w - item->bitmap.size.w - item->pos.x,
                  task->doc.page.w - keep_w - item->pos.x);
  delta.y = CLAMP(delta.y, keep_h - item->bitmap.size.h - item->pos.y,
                  task->doc.page.h - keep_h - item->pos.y);

  return delta;
}

/* ----------------------------------------------------------------------- */

static int placing_nselected(const placing_task_t *task)
{
  int n;
  int i;

  n = 0;
  for (i = 0; i < task->doc.nitems; i++)
    n += task->doc.items[i].selected;

  return n;
}

/* Shade the menu's rows for the items and selection */
static void placing_menu_update(placing_task_t *task)
{
  wuss_menu_handle_t h;
  int                n;

  h = task->base.menu_handle;
  n = placing_nselected(task);
  wuss_menu_disable_item_live(h, &task->edit_menu, PLACING_EDIT_UNDO,
                              task->history.nundo == 0);
  wuss_menu_disable_item_live(h, &task->edit_menu, PLACING_EDIT_REDO,
                              task->history.nundo == task->history.nsteps);
  wuss_menu_disable_item_live(h, &task->edit_menu, PLACING_EDIT_DELETE,
                              n == 0);
  wuss_menu_disable_item_live(h, &task->edit_menu, PLACING_EDIT_SELECT_ALL,
                              n == task->doc.nitems);
  wuss_menu_disable_item_live(h, &task->edit_menu,
                              PLACING_EDIT_CLEAR_SELECTION, n == 0);
  wuss_menu_disable_item_live(h, &task->object_menu, PLACING_OBJECT_FRONT,
                              n == 0);
  wuss_menu_disable_item_live(h, &task->object_menu, PLACING_OBJECT_BACK,
                              n == 0);
  wuss_menu_disable_item_live(h, &task->object_menu, PLACING_OBJECT_ARRANGE,
                              n == 0);
  wuss_menu_tick_exclusive_live(h, &task->display.dithering,
                                (int) task->dithering);
}

/* Refill the Info box for the page and its images */
static result_t placing_info_update(placing_task_t *task)
{
  wuss_info_row_t    rows[3];
  char               page[32];
  char               images[numfmt_GROUPED_MAX];
  char               memory[numfmt_GROUPED_MAX + 6]; /* and " bytes" */
  unsigned long long bytes;
  int                i;
  const bitmap_t    *bm;
  char               n[numfmt_GROUPED_MAX];

  bytes = 0;
  for (i = 0; i < task->doc.nitems; i++)
  {
    bm     = &task->doc.items[i].bitmap;
    bytes += (unsigned long long) bm->rowbytes * bm->size.h;
  }

  snprintf(page, sizeof(page), "%d x %d pixels", task->doc.page.w,
           task->doc.page.h);
  snprintf(memory, sizeof(memory), "%s bytes", numfmt_grouped(bytes, n));

  rows[0].label = "Dimensions";
  rows[0].value = page;
  rows[1].label = "Images";
  rows[1].value = numfmt_grouped((unsigned long long) task->doc.nitems,
                                 images);
  rows[2].label = "Memory";
  rows[2].value = memory;

  if (task->info == NULL)
    return wuss_info_create(task->base.delegate, "Canvas information", rows,
                            NELEMS(rows), &task->info);

  return wuss_info_set_rows(task->info, rows, NELEMS(rows));
}

/* End a change that placing_begin started */
static void placing_end(placing_task_t *task)
{
  placing_history_end(&task->history, &task->doc);
  placing_menu_update(task);
}

/* Let go of the images, making a drag of them one undo step */
static void placing_drag_end(placing_task_t *task)
{
  task->pressed = 0;
  if (!task->dragging)
    return;

  task->dragging = 0;
  placing_end(task);
}

/* Start a change to the document, for placing_end to make an undo step. On
 * failure do not make the change. */
static result_t placing_begin(placing_task_t *task)
{
  placing_drag_end(task);
  return placing_history_begin(&task->history, &task->doc);
}

static void placing_select(placing_task_t *task, int i, int selected)
{
  task->menu_selected = 0;
  if (task->doc.items[i].selected == selected)
    return;

  task->doc.items[i].selected = selected;
  placing_invalidate(task, &task->doc.items[i]);
  placing_menu_update(task);
}

static void placing_select_all(placing_task_t *task, int selected)
{
  int i;

  for (i = 0; i < task->doc.nitems; i++)
    placing_select(task, i, selected);
}

static result_t placing_delete_selected(placing_task_t *task)
{
  result_t rc;
  int      i;

  rc = placing_begin(task);
  if (rc != result_OK)
    return rc;

  for (i = task->doc.nitems - 1; i >= 0; i--)
  {
    if (!task->doc.items[i].selected)
      continue;

    /* the undo step keeps its pixels */
    placing_invalidate(task, &task->doc.items[i]);
    array_delete_element(task->doc.items, sizeof(*task->doc.items),
                         task->doc.nitems, i);
    task->doc.nitems--;
  }

  task->menu_selected = 0;
  placing_end(task);
  return placing_info_update(task);
}

/* Move the selection in front of the other images, or behind them. The images
 * on each side keep their order. */
static result_t placing_restack(placing_task_t *task, int front)
{
  result_t       rc;
  int            nback;
  int            i;
  placing_item_t item;

  rc = placing_begin(task);
  if (rc != result_OK)
    return rc;

  nback = 0;
  for (i = 0; i < task->doc.nitems; i++)
  {
    item = task->doc.items[i];
    if (item.selected)
      placing_invalidate(task, &item);
    if (item.selected == front)
      continue;

    memmove(&task->doc.items[nback + 1], &task->doc.items[nback],
            (i - nback) * sizeof(*task->doc.items));
    task->doc.items[nback++] = item;
  }

  task->menu_selected = 0;
  placing_end(task);
  return result_OK;
}

/* placing_arrange_fn_t: arrange the selection on the page. An image that would
 * end up out of reach stops at its limit. */
static result_t placing_arrange(void                 *instance,
                                const placing_axis_t *horizontal,
                                const placing_axis_t *vertical)
{
  result_t        rc;
  placing_task_t *task;
  int             n;
  placing_span_t *xs, *ys;
  int             i;
  placing_item_t *item;
  point_t         delta;

  task = instance;
  n    = placing_nselected(task);
  if (n == 0)
    return result_OK;

  xs = malloc(2 * n * sizeof(*xs));
  if (xs == NULL)
    return result_OOM;
  ys = xs + n;

  rc = placing_begin(task);
  if (rc != result_OK)
  {
    free(xs);
    return rc;
  }

  n = 0;
  for (i = 0; i < task->doc.nitems; i++)
  {
    item = &task->doc.items[i];
    if (!item->selected)
      continue;
    xs[n].pos  = item->pos.x;
    xs[n].size = item->bitmap.size.w;
    ys[n].pos  = item->pos.y;
    ys[n].size = item->bitmap.size.h;
    n++;
  }

  placing_arrange_spans(horizontal, task->doc.page.w, xs, n);
  placing_arrange_spans(vertical, task->doc.page.h, ys, n);

  n = 0;
  for (i = 0; i < task->doc.nitems; i++)
  {
    item = &task->doc.items[i];
    if (!item->selected)
      continue;
    delta = placing_limit(task, item, POINT(xs[n].to - item->pos.x,
                                            ys[n].to - item->pos.y));
    placing_invalidate(task, item);
    item->pos.x += delta.x;
    item->pos.y += delta.y;
    placing_invalidate(task, item);
    n++;
  }

  free(xs);
  task->menu_selected = 0;
  placing_end(task);
  return result_OK;
}

/* ----------------------------------------------------------------------- */

/* Where a new image's centre goes on the page: at the pointer, where a drop
 * leaves it, or else the page's centre. Images dropped together arrive one
 * at a time at the same point, so step past any already centred there. */
static point_t placing_centre(const placing_task_t *task)
{
  point_t  p;
  box_t    content;
  point_t  scroll;
  point_t  origin;
  int      i;
  point_t  pos;
  size2d_t sz;

  wuss_get_pointer(task->base.wuss, &p);
  wuss_window_get_content_bounds(task->base.window, &content);
  if (box_contains_point(&content, p.x, p.y))
  {
    wuss_window_get_scroll(task->base.window, &scroll);
    origin = placing_origin(task);
    p.x   += scroll.x - content.x0 - origin.x;
    p.y   += scroll.y - content.y0 - origin.y;
  }
  else
  {
    p = POINT(task->doc.page.w / 2, task->doc.page.h / 2);
  }

  for (i = 0; i < task->doc.nitems; i++)
  {
    pos = task->doc.items[i].pos;
    sz  = task->doc.items[i].bitmap.size;
    if (pos.x + sz.w / 2 == p.x && pos.y + sz.h / 2 == p.y)
    {
      p.x += PLACING_CASCADE;
      p.y += PLACING_CASCADE;
      i    = -1; /* look again from the start */
    }
  }

  return p;
}

/* Place bm in front of the other images, taking its pixels if successful */
static result_t placing_add(placing_task_t *task, const bitmap_t *bm)
{
  result_t        rc;
  point_t         centre;
  placing_item_t *item;
  point_t         delta;

  if (array_grow((void **) &task->doc.items, sizeof(*task->doc.items),
                 task->doc.nitems, &task->doc.allocated, 1, 8))
    return result_OOM;

  rc = placing_begin(task);
  if (rc != result_OK)
    return rc;

  centre         = placing_centre(task);
  item           = &task->doc.items[task->doc.nitems++];
  item->bitmap   = *bm;
  item->pos      = POINT(centre.x - bm->size.w / 2, centre.y - bm->size.h / 2);
  item->selected = 0;
  delta          = placing_limit(task, item, POINT(0, 0));
  item->pos.x   += delta.x;
  item->pos.y   += delta.y;

  placing_invalidate(task, item);
  placing_end(task);
  /* the image is placed, and its pixels taken, even if this fails */
  (void) placing_info_update(task);
  return result_OK;
}

/* taskapp_data_load_fn_t: place the image file at path */
static result_t placing_load(placing_task_t *task, const char *path)
{
  result_t rc;
  bitmap_t bm;

  rc = bitmap_load_deep(NULL, &bm, path, pixelfmt_rgba8888);
  if (rc != result_OK)
  {
    logf_warning("placing: cannot load \"%s\" (rc=0x%X)", path, rc);
    return rc;
  }

  rc = placing_add(task, &bm);
  if (rc != result_OK)
    free(bm.base);
  return rc;
}

/* taskapp_data_load_bitmap_fn_t: place a RAM transfer */
static result_t placing_load_bitmap(void       *instance,
                                    bitmap_t   *bm,
                                    const char *leafname)
{
  result_t rc;

  NOT_USED(leafname);

  rc = placing_add(instance, bm);
  if (rc == result_OK)
    free(bm); /* its pixels are taken */
  return rc;
}

/* ----------------------------------------------------------------------- */

/* Draw the images on a page whose top left is at origin */
static void placing_draw_items(const placing_task_t *task,
                               screen_t             *scr,
                               point_t               origin)
{
  int   i;
  box_t box;

  for (i = 0; i < task->doc.nitems; i++)
  {
    box = placing_item_box(&task->doc.items[i], origin);
    screen_copy_bitmap_dithered(scr, box.x0, box.y0,
                                &task->doc.items[i].bitmap, task->dithering);
  }
}

/* Render the page alone, less what overhangs it. The caller frees bm->base,
 * set even on failure. */
static result_t placing_render(const placing_task_t *task, bitmap_t *bm)
{
  result_t rc;
  screen_t scr;

  bm->base = NULL;
  rc       = bitmap_create(NULL, bm, task->doc.page, pixelfmt_bgra8888, NULL);
  if (rc != result_OK)
    return rc;

  bitmap_clear(bm, task->doc.paper);
  screen_for_bitmap(&scr, bm);
  placing_draw_items(task, &scr, POINT(0, 0));
  return result_OK;
}

/* wuss_saveas_save_fn_t: opaque is the placing_task_t */
static result_t placing_save(const char *path, void *opaque)
{
  result_t rc;
  bitmap_t bm;

  rc = placing_render(opaque, &bm);
  if (rc == result_OK)
    rc = bitmap_save_png(NULL, &bm, path);
  if (rc != result_OK)
    logf_warning("placing: saving \"%s\" failed (rc=0x%X)", path, rc);

  free(bm.base);
  return rc;
}

/* wuss_saveas_bitmap_fn_t: opaque is the placing_task_t */
static result_t placing_save_bitmap(bitmap_t **out, void *opaque)
{
  result_t rc;
  bitmap_t bm;

  rc = placing_render(opaque, &bm);
  if (rc == result_OK)
    rc = bitmap_convert(NULL, &bm, pixelfmt_rgba8888, out);

  free(bm.base);
  return rc;
}

/* ----------------------------------------------------------------------- */

/* Open the window, or refit it, for the page's size */
static result_t placing_fit(placing_task_t *task)
{
  stagebox_t boxes[stage_MAX_BOXES];
  size_t     nboxes;

  return task_window_fit(task->base.delegate, &task->base.window, "Placing",
                         wuss_WINDOW_DEFAULT | wuss_WINDOW_FOCUSABLE,
                         wuss_NO_BACKDROP,
                         placing_stage(task, SIZE2D(0, 0), boxes, &nboxes),
                         SIZE2D(32, 32));
}

/* Set the Canvas dialogue for the page */
static result_t placing_canvas_update(placing_task_t *task)
{
  paintingnew_set_size(task->canvas, task->doc.page);
  return paintingnew_offer_palette(task->canvas, task->doc.paper);
}

/* Undo, or redo the last step undone. The selection changes to what it was
 * then. The window keeps its size, even if the page's changes. */
static result_t placing_undo(placing_task_t *task, int redo)
{
  result_t   rc;
  stagebox_t boxes[stage_MAX_BOXES];
  size_t     nboxes;

  placing_drag_end(task);
  if (task->menu_selected)
    placing_select_all(task, 0); /* MENU's selection is not to be kept */

  if (!placing_history_step(&task->history, &task->doc, redo))
    return result_OK;

  placing_menu_update(task);
  rc = placing_canvas_update(task); /* the menu can stay open */
  if (rc != result_OK)
    return rc;

  /* also redraws the whole window */
  rc = wuss_window_set_doc(task->base.window,
                           placing_stage(task, SIZE2D(0, 0), boxes, &nboxes));
  if (rc != result_OK)
    return rc;

  return placing_info_update(task);
}

/* paintingnew_accept_fn_t: opaque is the placing_task_t. Images keep their
 * place from the page's top left, unless that is now out of reach. */
static result_t placing_canvas_accept(const paintingnew_params_t *params,
                                      void                       *opaque)
{
  result_t        rc;
  placing_task_t *task;
  int             i;
  placing_item_t *item;
  point_t         delta;

  task = opaque;
  if (task->base.window == NULL)
    return result_OK;

  rc = placing_begin(task);
  if (rc != result_OK)
    return rc;

  task->doc.page  = params->size;
  task->doc.paper = params->bg;
  for (i = 0; i < task->doc.nitems; i++)
  {
    item         = &task->doc.items[i];
    delta        = placing_limit(task, item, POINT(0, 0));
    item->pos.x += delta.x;
    item->pos.y += delta.y;
  }
  placing_end(task);

  rc = placing_fit(task);
  wuss_window_invalidate_visible(task->base.window);
  if (rc != result_OK)
    return rc;

  return placing_info_update(task);
}

static result_t placing_init(placing_task_t *task)
{
  result_t rc;

  stageconfig_init(&task->stagecfg);
  task->stagecfg.pasteboard_min = PLACING_PASTEBOARD;
  task->stagecfg.margin         = 0; /* images run to the page's edges */
  task->doc.page                = SIZE2D(PLACING_PAGE_W, PLACING_PAGE_H);
  task->doc.paper               = colour_rgb(255, 255, 255);
  task->dithering               = screen_DITHER_BLUE_NOISE;

  rc = paintingnew_create(&task->canvas, task->base.wuss, "Canvas", "Apply", 0,
                          placing_canvas_accept, task);
  if (rc != result_OK)
    return rc;

  rc = placing_info_update(task);
  if (rc != result_OK)
    return rc;

  rc = placing_arrangedlg_create(&task->arrange, &task->base,
                                 placing_arrange);
  if (rc != result_OK)
    return rc;

  displaymenu_init(&task->display, task->dithering);

  WUSS_MENU_ITEM_SHORTCUT(task->edit_items, PLACING_EDIT_UNDO, "Undo",
                          wuss_MENU_ITEM_NONE, "F8");
  WUSS_MENU_ITEM_SHORTCUT(task->edit_items, PLACING_EDIT_REDO, "Redo",
                          wuss_MENU_ITEM_NONE, "F9");
  WUSS_MENU_ITEM_SHORTCUT(task->edit_items, PLACING_EDIT_DELETE, "Delete",
                          wuss_MENU_ITEM_DASHED, "DEL");
  WUSS_MENU_ITEM_SHORTCUT(task->edit_items, PLACING_EDIT_SELECT_ALL,
                          "Select all", wuss_MENU_ITEM_NONE, "^A");
  WUSS_MENU_ITEM_SHORTCUT(task->edit_items, PLACING_EDIT_CLEAR_SELECTION,
                          "Clear selection", wuss_MENU_ITEM_NONE, "^Z");
  WUSS_MENU_TITLE(task->edit_menu, "Edit", task->edit_items,
                  NELEMS(task->edit_items));

  WUSS_MENU_ITEM_SHORTCUT(task->object_items, PLACING_OBJECT_FRONT,
                          "Bring to front", wuss_MENU_ITEM_NONE, "^F");
  WUSS_MENU_ITEM_SHORTCUT(task->object_items, PLACING_OBJECT_BACK,
                          "Send to back", wuss_MENU_ITEM_NONE, "^B");
  WUSS_MENU_ITEM_WINDOW(task->object_items, PLACING_OBJECT_ARRANGE, "Arrange",
                        wuss_MENU_ITEM_PRE_OPEN,
                        wuss_dialogue_window(task->arrange.dialogue));
  WUSS_MENU_TITLE(task->object_menu, "Object", task->object_items,
                  NELEMS(task->object_items));

  WUSS_MENU_ITEM_WINDOW(task->menu_items, PLACING_MENU_INFO, "Info",
                        wuss_MENU_ITEM_NONE, wuss_info_window(task->info));
  taskapp_save_row(&task->base, task->menu_items, PLACING_MENU_SAVE,
                   wuss_MENU_ITEM_NONE);
  WUSS_MENU_ITEM_MENU(task->menu_items, PLACING_MENU_EDIT, "Edit",
                      wuss_MENU_ITEM_NONE, &task->edit_menu);
  WUSS_MENU_ITEM_MENU(task->menu_items, PLACING_MENU_DISPLAY, "Display",
                      wuss_MENU_ITEM_NONE, &task->display.menu);
  WUSS_MENU_ITEM_WINDOW(task->menu_items, PLACING_MENU_CANVAS, "Canvas",
                        wuss_MENU_ITEM_PRE_OPEN,
                        paintingnew_window(task->canvas));
  WUSS_MENU_ITEM_MENU(task->menu_items, PLACING_MENU_OBJECT, "Object",
                      wuss_MENU_ITEM_NONE, &task->object_menu);
  WUSS_MENU_TITLE(task->base.menu, "Placing", task->menu_items,
                  NELEMS(task->menu_items));
  placing_menu_update(task);

  return placing_fit(task);
}

static result_t placing_redraw(const placing_task_t *task,
                               const wuss_event_t   *event)
{
  screen_t             *scr;
  const box_t          *bounds;
  int                   ox, oy;
  stagebox_t            boxes[stage_MAX_BOXES];
  size_t                nboxes;
  size2d_t              sz;
  size_t                i;
  box_t                 box;
  colour_t              colour;
  point_t               origin;
  int                   j;
  const placing_item_t *item;

  scr    = event->data.redraw.scr;
  bounds = event->data.redraw.bounds;
  ox     = bounds->x0 - event->data.redraw.scroll.x;
  oy     = bounds->y0 - event->data.redraw.scroll.y;

  sz = placing_stage(task, box_size(bounds), boxes, &nboxes);
  for (i = 0; i < nboxes; i++)
  {
    box = (box_t) { ox + boxes[i].box.x0, oy + sz.h - boxes[i].box.y1,
                    ox + boxes[i].box.x1, oy + sz.h - boxes[i].box.y0 };

    switch (boxes[i].kind)
    {
    case stageboxkind_STROKE: colour = colour_rgb(0, 0, 0);       break;
    case stageboxkind_SHADOW: colour = colour_rgb(96, 96, 96);    break;
    case stageboxkind_CONTENT:
    case stageboxkind_MARGIN: colour = task->doc.paper;           break;
    default:                  colour = colour_rgb(192, 192, 192); break;
    }

    if (colour_get_alpha(&colour) == 0)
      task_draw_checks(scr, &box, POINT(box.x0, box.y0));
    else
      screen_fill_rects(scr, &box, 1, colour);
  }

  origin = POINT(ox + boxes[0].box.x0, oy + sz.h - boxes[0].box.y1);
  placing_draw_items(task, scr, origin);

  /* over every image, so that a covered one's selection shows */
  for (j = 0; j < task->doc.nitems; j++)
  {
    item = &task->doc.items[j];
    if (!item->selected)
      continue;
    box = placing_item_box(item, origin);
    box_grow(&box, 1);
    screen_draw_rect(scr, box.x0, box.y0, box_size(&box),
                     colour_rgb(255, 0, 0));
  }

  wuss_rubberband_draw(&task->band, event, colour_rgb(0, 0, 0));

  return result_OK;
}

/* ----------------------------------------------------------------------- */

/* Move the selection with the pointer, now at p, as one: all of it stops when
 * any image reaches its limit */
static result_t placing_drag(placing_task_t *task, point_t p)
{
  result_t        rc;
  point_t         delta;
  int             i;
  placing_item_t *item;

  if (!task->dragging)
  {
    if (!wuss_drag_past_threshold(task->base.wuss, task->press, p))
      return result_OK;
    rc = placing_begin(task); /* and lets go of the images */
    if (rc != result_OK)
      return rc;
    task->pressed  = 1;
    task->dragging = 1;
  }

  delta = POINT(p.x - task->press.x - task->dragged.x,
                p.y - task->press.y - task->dragged.y);
  for (i = 0; i < task->doc.nitems; i++)
    if (task->doc.items[i].selected)
      delta = placing_limit(task, &task->doc.items[i], delta);
  if (delta.x == 0 && delta.y == 0)
    return result_OK;

  for (i = 0; i < task->doc.nitems; i++)
  {
    item = &task->doc.items[i];
    if (!item->selected)
      continue;
    placing_invalidate(task, item);
    item->pos.x += delta.x;
    item->pos.y += delta.y;
    placing_invalidate(task, item);
  }
  task->dragged.x += delta.x;
  task->dragged.y += delta.y;
  return result_OK;
}

/* End the rubber band, adding the images it touches to the selection */
static void placing_band_end(placing_task_t *task)
{
  point_t origin;
  int     i;
  box_t   box;

  wuss_rubberband_end(&task->band, task->base.window);

  origin = placing_origin(task);
  for (i = 0; i < task->doc.nitems; i++)
  {
    box = placing_item_box(&task->doc.items[i], origin);
    if (box_intersects(&box, &task->band.box))
      placing_select(task, i, 1);
  }
}

/* A press, as in Filing: SELECT selects only the image under the pointer, or
 * keeps a selection it is part of; ADJUST toggles it; a press on none starts a
 * rubber band */
static result_t placing_press(placing_task_t     *task,
                              const wuss_event_t *event)
{
  static const inset_t zones = INSET(0, 0, 0, 0);

  result_t      rc;
  wuss_button_t button;
  point_t       p;
  int           i;

  button = event->data.mouse.button;
  p      = event->data.mouse.point;
  i      = placing_hit(task, p);

  if (button & wuss_BUTTON_MENU)
  {
    if (i >= 0 && placing_nselected(task) == 0)
    {
      placing_select(task, i, 1);
      task->menu_selected = 1;
    }
    placing_menu_update(task);
    rc = placing_canvas_update(task);
    if (rc != result_OK)
      return rc;
    return wuss_menu_open_at_pointer(task->base.delegate, &task->base.menu,
                                     &task->base.menu_handle);
  }

  if (!(button & (wuss_BUTTON_SELECT | wuss_BUTTON_ADJUST)))
    return result_OK;

  placing_drag_end(task);
  if (i < 0)
  {
    if (button & wuss_BUTTON_SELECT)
      placing_select_all(task, 0);
    wuss_rubberband_start(&task->band, task->base.window, p);
  }
  else
  {
    if (button & wuss_BUTTON_ADJUST)
    {
      placing_select(task, i, !task->doc.items[i].selected);
    }
    else if (!task->doc.items[i].selected)
    {
      placing_select_all(task, 0);
      placing_select(task, i, 1);
    }
    task->pressed = task->doc.items[i].selected;
    task->press   = p;
    task->dragged = POINT(0, 0);
  }

  /* scroll at once when dragged past an edge */
  (void) wuss_autoscroll_start(task->base.window,
                               wuss_AUTOSCROLL_HORIZONTAL |
                               wuss_AUTOSCROLL_VERTICAL, &zones, 0);
  return result_OK;
}

static result_t placing_mouse(placing_task_t     *task,
                              const wuss_event_t *event)
{
  point_t p;

  p = event->data.mouse.point;

  switch (event->data.mouse.action)
  {
  case wuss_MOUSE_DOWN:
    return placing_press(task, event);

  case wuss_MOUSE_MOVE:
    /* hover moves carry no button state: only a captured move is a drag */
    if (!wuss_is_capturing(task->base.wuss))
      placing_drag_end(task);
    else if (task->band.active)
      wuss_rubberband_to(&task->band, task->base.window, p);
    else if (task->pressed)
      return placing_drag(task, p);
    return result_OK;

  case wuss_MOUSE_UP:
    if (task->band.active)
      placing_band_end(task);
    placing_drag_end(task);
    return result_OK;

  default:
    return result_OK;
  }
}

static result_t placing_handle(wuss_window_t      *window,
                               const wuss_event_t *event,
                               void               *task_data)
{
  result_t        rc;
  placing_task_t *task;

  task = task_data;

  if (window != NULL &&
      window == wuss_dialogue_window(task->arrange.dialogue))
    return placing_arrangedlg_event(&task->arrange, event);

  switch (event->kind)
  {
  /* the Info box is another of this task's windows */
  case wuss_EVENT_REDRAW:
    if (window != task->base.window)
      return result_OK;
    return placing_redraw(task, event);

  case wuss_EVENT_MOUSE:
    if (window != task->base.window)
      return result_OK;
    return placing_mouse(task, event);

  case wuss_EVENT_KEY:
    if (window != task->base.window)
      return result_WUSS_KEY_UNCLAIMED;
    rc = wuss_menu_dispatch_shortcut(task->base.delegate, &task->base.menu,
                                     event);
    if (rc == result_WUSS_KEY_UNCLAIMED &&
        task_scroll_key(task->base.window, event))
      return result_OK;
    return rc;

  case wuss_EVENT_MENU_SELECT:
    if (event->data.menu_select.menu == &task->display.dithering)
    {
      task->dithering = displaymenu_select(&task->display,
                                           task->base.menu_handle,
                                           event->data.menu_select.index);
      wuss_window_invalidate_visible(task->base.window);
    }
    else if (wuss_menu_select_is(event, &task->edit_menu, PLACING_EDIT_UNDO))
    {
      return placing_undo(task, 0);
    }
    else if (wuss_menu_select_is(event, &task->edit_menu, PLACING_EDIT_REDO))
    {
      return placing_undo(task, 1);
    }
    else if (wuss_menu_select_is(event, &task->edit_menu,
                                 PLACING_EDIT_DELETE))
    {
      return placing_delete_selected(task);
    }
    else if (wuss_menu_select_is(event, &task->edit_menu,
                                 PLACING_EDIT_SELECT_ALL))
    {
      placing_select_all(task, 1);
    }
    else if (wuss_menu_select_is(event, &task->edit_menu,
                                 PLACING_EDIT_CLEAR_SELECTION))
    {
      placing_select_all(task, 0);
    }
    else if (wuss_menu_select_is(event, &task->object_menu,
                                 PLACING_OBJECT_FRONT))
    {
      return placing_restack(task, 1);
    }
    else if (wuss_menu_select_is(event, &task->object_menu,
                                 PLACING_OBJECT_BACK))
    {
      return placing_restack(task, 0);
    }
    return result_OK;

  case wuss_EVENT_MENU_CLOSED:
    /* a pick acts on the image that MENU selected, and settles the selection
     * itself */
    if (task->menu_selected && !event->data.menu_closed.picked)
      placing_select_all(task, 0);
    return result_OK;

  case wuss_EVENT_MESSAGE:
    if (task->base.window == NULL || window != task->base.window)
      return result_OK;
    return taskapp_window_data_load(task->base.wuss, task->base.delegate, task,
                                    (taskapp_data_load_fn_t) placing_load,
                                    event->data.message);

  case wuss_EVENT_CLOSE:
    if (window != task->base.window)
      return result_OK;
    /* the hidden Info and Arrange boxes are other windows on this autoclose
     * task: close them too, else the instance outlives its window. Close the
     * menu first, as it borrows them. */
    wuss_menu_close(task->base.menu_handle);
    task->base.menu_handle = NULL;
    wuss_info_destroy(task->info);
    task->info = NULL;
    placing_arrangedlg_destroy(&task->arrange);
    return result_OK;

  case wuss_EVENT_QUIT:
    paintingnew_destroy(task->canvas);
    wuss_info_destroy(task->info);
    placing_arrangedlg_destroy(&task->arrange);
    placing_history_free(&task->history, &task->doc);
    return result_OK;

  default:
    return result_OK;
  }
}

/* ----------------------------------------------------------------------- */

const taskapp_desc_t placing_desc =
{
  .name             = "Placing",
  .purpose          = "Arrange images on a page",
  .data_load        = (taskapp_data_load_fn_t) placing_load,
  .data_load_bitmap = placing_load_bitmap,
  .save_name        = "placing.png",
  .save             = placing_save,
  .save_bitmap      = placing_save_bitmap,
  .edits            = taskapp_image_types,
  .flags            = taskapp_desc_FLAG_ALL_WINDOWS, /* the Arrange box takes
                                                      * keys */
  .instance_size    = sizeof(placing_task_t),
  .init             = (taskapp_init_fn_t) placing_init,
  .handle           = placing_handle
};

result_t placing_app_create(wuss_t *wuss)
{
  return taskapp_install(wuss, &placing_desc);
}

#endif /* WUSS_APP */
