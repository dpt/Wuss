/* wuss/tasks/framing/framing.c -- image arranging task */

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
#include "io/path.h"
#include "utils/array.h"
#include "wuss/component/colourmenu.h"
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
#include "framing-arrange.h"
#include "framing-frame.h"
#include "framing-history.h"

/* ----------------------------------------------------------------------- */

#define FRAMING_PAGE_W     640 /* to start with */
#define FRAMING_PAGE_H     480
#define FRAMING_PASTEBOARD 64 /* least space beside the page, both sides */
#define FRAMING_KEEP       16 /* pixels of an image that stay on the page */
#define FRAMING_CASCADE    16 /* offset of an image dropped on another */

/* rows of the menu */
enum
{
  FRAMING_MENU_INFO,
  FRAMING_MENU_SAVE,
  FRAMING_MENU_EDIT,
  FRAMING_MENU_DISPLAY,
  FRAMING_MENU_CANVAS,
  FRAMING_MENU_OBJECT,
  FRAMING_MENU__LIMIT
};

/* rows of the Edit submenu */
enum
{
  FRAMING_EDIT_UNDO,
  FRAMING_EDIT_REDO,
  FRAMING_EDIT_DELETE,
  FRAMING_EDIT_SELECT_ALL,
  FRAMING_EDIT_CLEAR_SELECTION,
  FRAMING_EDIT__LIMIT
};

/* rows of the Object submenu */
enum
{
  FRAMING_OBJECT_FRONT,
  FRAMING_OBJECT_BACK,
  FRAMING_OBJECT_ARRANGE,
  FRAMING_OBJECT_FRAME,
  FRAMING_OBJECT__LIMIT
};

/* rows of the Frame submenu: a framing_frame_kind_t each, then a plain
 * frame's settings */
enum
{
  FRAMING_FRAME_WIDTH = framing_FRAME_BITMAP + 1,
  FRAMING_FRAME_COLOUR,
  FRAMING_FRAME__LIMIT
};

/* rows of the Width submenu */
static const struct
{
  int         width;
  const char *text;
}
framing_widths[] =
{
  { 1,  "1 pixel"   },
  { 2,  "2 pixels"  },
  { 4,  "4 pixels"  },
  { 8,  "8 pixels"  },
  { 16, "16 pixels" },
  { 32, "32 pixels" }
};

/* window's task: a page on a stage, holding images dropped on it at their
 * native size. An image can overhang the page's edges. */
typedef struct framing_task
{
  taskapp_instance_t   base;
  stageconfig_t        stagecfg;
  framing_doc_t        doc;
  framing_history_t    history;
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
  framing_arrangedlg_t arrange;
  framing_frame_t      plain;     /* what Frame > Plain gives */
  bitmap_t             frame_art; /* 9-patch; base is owned, or NULL if it did
                                   * not load */
  displaymenu_t        display;
  wuss_menu_item_t     menu_items[FRAMING_MENU__LIMIT];
  wuss_menu_t          edit_menu;
  wuss_menu_item_t     edit_items[FRAMING_EDIT__LIMIT];
  wuss_menu_t          object_menu;
  wuss_menu_item_t     object_items[FRAMING_OBJECT__LIMIT];
  wuss_menu_t          frame_menu;
  wuss_menu_item_t     frame_items[FRAMING_FRAME__LIMIT];
  wuss_menu_t          width_menu;
  wuss_menu_item_t     width_items[NELEMS(framing_widths)];
}
framing_task_t;

/* ----------------------------------------------------------------------- */

/* Lay out the stage in a work area of size area. Returns the document's
 * size. */
static size2d_t framing_stage(const framing_task_t *task,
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
static point_t framing_origin(const framing_task_t *task)
{
  box_t      content;
  stagebox_t boxes[stage_MAX_BOXES];
  size_t     nboxes;
  size2d_t   sz;

  wuss_window_get_content_bounds(task->base.window, &content);
  sz = framing_stage(task, box_size(&content), boxes, &nboxes);

  /* the content box is always first */
  return POINT(boxes[0].box.x0, sz.h - boxes[0].box.y1);
}

/* The box of an item's image, for a page whose top left is at origin */
static box_t framing_image_box(const framing_item_t *item, point_t origin)
{
  box_t box = BOX_POS_SIZE(origin.x + item->pos.x, origin.y + item->pos.y,
                           item->bitmap.size.w, item->bitmap.size.h);

  return box;
}

/* As framing_image_box, but with the item's frame */
static box_t framing_item_box(const framing_item_t *item, point_t origin)
{
  box_t box;

  box = framing_image_box(item, origin);
  box_grow(&box, item->frame.width);
  return box;
}

/* Redraw an item and its selection outline */
static void framing_invalidate(const framing_task_t *task,
                               const framing_item_t *item)
{
  box_t box;

  box = framing_item_box(item, framing_origin(task));
  box_grow(&box, 1);
  wuss_window_invalidate(task->base.window, &box);
}

/* The frontmost item at p in the work area, or -1 */
static int framing_hit(const framing_task_t *task, point_t p)
{
  point_t origin;
  int     i;
  box_t   box;

  origin = framing_origin(task);
  for (i = task->doc.nitems - 1; i >= 0; i--)
  {
    box = framing_item_box(&task->doc.items[i], origin);
    if (box_contains_point(&box, p.x, p.y))
      break;
  }

  return i;
}

/* Limit a move of delta so that some of item stays on the page, and so in
 * reach */
static point_t framing_limit(const framing_task_t *task,
                             const framing_item_t *item,
                             point_t               delta)
{
  int keep_w, keep_h;

  keep_w  = MIN(FRAMING_KEEP, MIN(item->bitmap.size.w, task->doc.page.w));
  keep_h  = MIN(FRAMING_KEEP, MIN(item->bitmap.size.h, task->doc.page.h));
  delta.x = CLAMP(delta.x, keep_w - item->bitmap.size.w - item->pos.x,
                  task->doc.page.w - keep_w - item->pos.x);
  delta.y = CLAMP(delta.y, keep_h - item->bitmap.size.h - item->pos.y,
                  task->doc.page.h - keep_h - item->pos.y);

  return delta;
}

/* ----------------------------------------------------------------------- */

static int framing_nselected(const framing_task_t *task)
{
  int n;
  int i;

  n = 0;
  for (i = 0; i < task->doc.nitems; i++)
    n += task->doc.items[i].selected;

  return n;
}

/* Tick the Frame submenu's rows for what the selected images' frames share */
static void framing_frame_menu_update(framing_task_t *task)
{
  int                    kind;
  int                    width;
  int                    first;
  int                    i;
  const framing_frame_t *frame;

  kind  = -1;
  width = -1;
  first = 1;
  for (i = 0; i < task->doc.nitems; i++)
  {
    if (!task->doc.items[i].selected)
      continue;
    frame = &task->doc.items[i].frame;
    if (first)
    {
      kind  = (int) frame->kind;
      width = frame->width;
      first = 0;
    }
    if ((int) frame->kind != kind)
      kind = -1;
    if (frame->width != width)
      width = -1;
  }

  for (i = 0; i < FRAMING_FRAME_WIDTH; i++)
    wuss_menu_tick_item_live(task->base.menu_handle, &task->frame_menu, i,
                             i == kind);
  for (i = 0; i < (int) NELEMS(framing_widths); i++)
    wuss_menu_tick_item_live(task->base.menu_handle, &task->width_menu, i,
                             kind == framing_FRAME_PLAIN &&
                             framing_widths[i].width == width);
}

/* Shade and tick the menu's rows, and shade Save As's Selection, for the items
 * and selection */
static void framing_menu_update(framing_task_t *task)
{
  wuss_menu_handle_t h;
  int                n;

  h = task->base.menu_handle;
  n = framing_nselected(task);
  wuss_menu_disable_item_live(h, &task->edit_menu, FRAMING_EDIT_UNDO,
                              task->history.nundo == 0);
  wuss_menu_disable_item_live(h, &task->edit_menu, FRAMING_EDIT_REDO,
                              task->history.nundo == task->history.nsteps);
  wuss_menu_disable_item_live(h, &task->edit_menu, FRAMING_EDIT_DELETE,
                              n == 0);
  wuss_menu_disable_item_live(h, &task->edit_menu, FRAMING_EDIT_SELECT_ALL,
                              n == task->doc.nitems);
  wuss_menu_disable_item_live(h, &task->edit_menu,
                              FRAMING_EDIT_CLEAR_SELECTION, n == 0);
  wuss_menu_disable_item_live(h, &task->object_menu, FRAMING_OBJECT_FRONT,
                              n == 0);
  wuss_menu_disable_item_live(h, &task->object_menu, FRAMING_OBJECT_BACK,
                              n == 0);
  wuss_menu_disable_item_live(h, &task->object_menu, FRAMING_OBJECT_ARRANGE,
                              n == 0);
  wuss_menu_disable_item_live(h, &task->object_menu, FRAMING_OBJECT_FRAME,
                              n == 0);
  framing_frame_menu_update(task);
  wuss_menu_tick_exclusive_live(h, &task->display.dithering,
                                (int) task->dithering);
  wuss_saveas_set_option_disabled(task->base.saveas, n == 0);
}

/* Refill the Info box for the page and its images */
static result_t framing_info_update(framing_task_t *task)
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

/* End a change that framing_begin started */
static void framing_end(framing_task_t *task)
{
  framing_history_end(&task->history, &task->doc);
  framing_menu_update(task);
}

/* Let go of the images, making a drag of them one undo step */
static void framing_drag_end(framing_task_t *task)
{
  task->pressed = 0;
  if (!task->dragging)
    return;

  task->dragging = 0;
  framing_end(task);
}

/* Start a change to the document, for framing_end to make an undo step. On
 * failure do not make the change. */
static result_t framing_begin(framing_task_t *task)
{
  framing_drag_end(task);
  return framing_history_begin(&task->history, &task->doc);
}

static void framing_select(framing_task_t *task, int i, int selected)
{
  task->menu_selected = 0;
  if (task->doc.items[i].selected == selected)
    return;

  task->doc.items[i].selected = selected;
  framing_invalidate(task, &task->doc.items[i]);
  framing_menu_update(task);
}

static void framing_select_all(framing_task_t *task, int selected)
{
  int i;

  for (i = 0; i < task->doc.nitems; i++)
    framing_select(task, i, selected);
}

static result_t framing_delete_selected(framing_task_t *task)
{
  result_t rc;
  int      i;

  rc = framing_begin(task);
  if (rc != result_OK)
    return rc;

  for (i = task->doc.nitems - 1; i >= 0; i--)
  {
    if (!task->doc.items[i].selected)
      continue;

    /* the undo step keeps its pixels */
    framing_invalidate(task, &task->doc.items[i]);
    array_delete_element(task->doc.items, sizeof(*task->doc.items),
                         task->doc.nitems, i);
    task->doc.nitems--;
  }

  task->menu_selected = 0;
  framing_end(task);
  return framing_info_update(task);
}

/* Move the selection in front of the other images, or behind them. The images
 * on each side keep their order. */
static result_t framing_restack(framing_task_t *task, int front)
{
  result_t       rc;
  int            nback;
  int            i;
  framing_item_t item;

  rc = framing_begin(task);
  if (rc != result_OK)
    return rc;

  nback = 0;
  for (i = 0; i < task->doc.nitems; i++)
  {
    item = task->doc.items[i];
    if (item.selected)
      framing_invalidate(task, &item);
    if (item.selected == front)
      continue;

    memmove(&task->doc.items[nback + 1], &task->doc.items[nback],
            (i - nback) * sizeof(*task->doc.items));
    task->doc.items[nback++] = item;
  }

  task->menu_selected = 0;
  framing_end(task);
  return result_OK;
}

/* framing_arrange_fn_t: arrange the selection on the page. An image that would
 * end up out of reach stops at its limit. */
static result_t framing_arrange(void                 *instance,
                                const framing_axis_t *horizontal,
                                const framing_axis_t *vertical)
{
  result_t        rc;
  framing_task_t *task;
  int             n;
  framing_span_t *xs, *ys;
  int             i;
  framing_item_t *item;
  box_t           box;
  point_t         delta;

  task = instance;
  n    = framing_nselected(task);
  if (n == 0)
    return result_OK;

  xs = malloc(2 * n * sizeof(*xs));
  if (xs == NULL)
    return result_OOM;
  ys = xs + n;

  rc = framing_begin(task);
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
    box        = framing_item_box(item, POINT(0, 0));
    xs[n].pos  = box.x0;
    xs[n].size = box.x1 - box.x0;
    ys[n].pos  = box.y0;
    ys[n].size = box.y1 - box.y0;
    n++;
  }

  framing_arrange_spans(horizontal, task->doc.page.w, xs, n);
  framing_arrange_spans(vertical, task->doc.page.h, ys, n);

  n = 0;
  for (i = 0; i < task->doc.nitems; i++)
  {
    item = &task->doc.items[i];
    if (!item->selected)
      continue;
    delta = framing_limit(task, item, POINT(xs[n].to - xs[n].pos,
                                            ys[n].to - ys[n].pos));
    framing_invalidate(task, item);
    item->pos.x += delta.x;
    item->pos.y += delta.y;
    framing_invalidate(task, item);
    n++;
  }

  free(xs);
  task->menu_selected = 0;
  framing_end(task);
  return result_OK;
}

/* Put a frame around each selected image. One that is plain already keeps its
 * settings, except for a width (if not zero) or colour (if not NULL) given.
 * Those also become the settings for the next plain frame. */
static result_t framing_set_frame(framing_task_t      *task,
                                  framing_frame_kind_t kind,
                                  int                  width,
                                  const colour_t      *colour)
{
  result_t        rc;
  framing_frame_t frame;
  int             i;
  framing_item_t *item;

  rc = framing_begin(task);
  if (rc != result_OK)
    return rc;

  if (width != 0)
    task->plain.width = width;
  if (colour != NULL)
    task->plain.colour = *colour;

  memset(&frame, 0, sizeof(frame));
  if (kind == framing_FRAME_PLAIN)
  {
    frame = task->plain;
  }
  else if (kind == framing_FRAME_BITMAP)
  {
    frame.kind  = kind;
    frame.width = task->frame_art.size.w / 3;
  }

  for (i = 0; i < task->doc.nitems; i++)
  {
    item = &task->doc.items[i];
    if (!item->selected)
      continue;

    framing_invalidate(task, item);
    if (kind != framing_FRAME_PLAIN || item->frame.kind != kind)
      item->frame = frame;
    if (width != 0)
      item->frame.width = width;
    if (colour != NULL)
      item->frame.colour = *colour;
    framing_invalidate(task, item);
  }

  task->menu_selected = 0;
  framing_end(task);
  return result_OK;
}

/* Open the colour menu for the Frame submenu's Colour row, ticking the first
 * selected plain frame's */
static result_t framing_open_colours(const framing_task_t *task,
                                     const wuss_event_t   *event)
{
  colour_t              colour;
  int                   i;
  const framing_item_t *item;

  colour = task->plain.colour;
  for (i = 0; i < task->doc.nitems; i++)
  {
    item = &task->doc.items[i];
    if (item->selected && item->frame.kind == framing_FRAME_PLAIN)
    {
      colour = item->frame.colour;
      break;
    }
  }

  return wuss_colourmenu_open_rgb(task->base.wuss, event, "Colour", colour);
}

/* ----------------------------------------------------------------------- */

/* Where a new image's centre goes on the page: at the pointer, where a drop
 * leaves it, or else the page's centre. Images dropped together arrive one
 * at a time at the same point, so step past any already centred there. */
static point_t framing_centre(const framing_task_t *task)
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
    origin = framing_origin(task);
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
      p.x += FRAMING_CASCADE;
      p.y += FRAMING_CASCADE;
      i    = -1; /* look again from the start */
    }
  }

  return p;
}

/* Place bm in front of the other images, taking its pixels if successful */
static result_t framing_add(framing_task_t *task, const bitmap_t *bm)
{
  result_t        rc;
  point_t         centre;
  framing_item_t *item;
  point_t         delta;

  if (array_grow((void **) &task->doc.items, sizeof(*task->doc.items),
                 task->doc.nitems, &task->doc.allocated, 1, 8))
    return result_OOM;

  rc = framing_begin(task);
  if (rc != result_OK)
    return rc;

  centre         = framing_centre(task);
  item           = &task->doc.items[task->doc.nitems++];
  item->bitmap   = *bm;
  item->pos      = POINT(centre.x - bm->size.w / 2, centre.y - bm->size.h / 2);
  item->selected = 0;
  memset(&item->frame, 0, sizeof(item->frame));
  delta         = framing_limit(task, item, POINT(0, 0));
  item->pos.x   += delta.x;
  item->pos.y   += delta.y;

  framing_invalidate(task, item);
  framing_end(task);
  /* the image is placed, and its pixels taken, even if this fails */
  (void) framing_info_update(task);
  return result_OK;
}

/* taskapp_data_load_fn_t: place the image file at path */
static result_t framing_load(framing_task_t *task, const char *path)
{
  result_t rc;
  bitmap_t bm;

  rc = bitmap_load_deep(NULL, &bm, path, pixelfmt_rgba8888);
  if (rc != result_OK)
  {
    logf_warning("framing: cannot load \"%s\" (rc=0x%X)", path, rc);
    return rc;
  }

  rc = framing_add(task, &bm);
  if (rc != result_OK)
    free(bm.base);
  return rc;
}

/* taskapp_data_load_bitmap_fn_t: place a RAM transfer */
static result_t framing_load_bitmap(void       *instance,
                                    bitmap_t   *bm,
                                    const char *leafname)
{
  result_t rc;

  NOT_USED(leafname);

  rc = framing_add(instance, bm);
  if (rc == result_OK)
    free(bm); /* its pixels are taken */
  return rc;
}

/* ----------------------------------------------------------------------- */

/* Draw the images and their frames on a page whose top left is at origin */
static result_t framing_draw_items(const framing_task_t *task,
                                   screen_t             *scr,
                                   point_t               origin)
{
  result_t              rc;
  int                   i;
  const framing_item_t *item;
  box_t                 box;

  for (i = 0; i < task->doc.nitems; i++)
  {
    item = &task->doc.items[i];
    box  = framing_image_box(item, origin);
    screen_copy_bitmap_dithered(scr, box.x0, box.y0, &item->bitmap,
                                task->dithering);
    rc = framing_frame_draw(scr, &box, &item->frame, &task->frame_art);
    if (rc != result_OK)
      return rc;
  }

  return result_OK;
}

/* The area of the page to save: around the selected images if Save As's
 * Selection is on and there are any, else all of it */
static box_t framing_save_area(const framing_task_t *task)
{
  box_t page = BOX_POS_SIZE(0, 0, task->doc.page.w, task->doc.page.h);
  box_t area;
  int   i;
  box_t box;

  if (!wuss_saveas_get_option(task->base.saveas) ||
      framing_nselected(task) == 0)
    return page;

  box_reset(&area);
  for (i = 0; i < task->doc.nitems; i++)
  {
    if (!task->doc.items[i].selected)
      continue;
    box = framing_item_box(&task->doc.items[i], POINT(0, 0));
    box_union(&area, &box, &area);
  }

  /* never empty: framing_limit keeps some of each image on the page */
  (void) box_intersection(&area, &page, &area);
  return area;
}

/* Render the area to save, less what overhangs the page. The caller frees
 * bm->base, set even on failure. */
static result_t framing_render(const framing_task_t *task, bitmap_t *bm)
{
  result_t rc;
  box_t    area;
  screen_t scr;

  area     = framing_save_area(task);
  bm->base = NULL;
  rc       = bitmap_create(NULL, bm, box_size(&area), pixelfmt_bgra8888, NULL);
  if (rc != result_OK)
    return rc;

  bitmap_clear(bm, task->doc.paper);
  screen_for_bitmap(&scr, bm);
  return framing_draw_items(task, &scr, POINT(-area.x0, -area.y0));
}

/* wuss_saveas_save_fn_t: opaque is the framing_task_t */
static result_t framing_save(const char *path, void *opaque)
{
  result_t rc;
  bitmap_t bm;

  rc = framing_render(opaque, &bm);
  if (rc == result_OK)
    rc = bitmap_save_png(NULL, &bm, path);
  if (rc != result_OK)
    logf_warning("framing: saving \"%s\" failed (rc=0x%X)", path, rc);

  free(bm.base);
  return rc;
}

/* wuss_saveas_bitmap_fn_t: opaque is the framing_task_t */
static result_t framing_save_bitmap(bitmap_t **out, void *opaque)
{
  result_t rc;
  bitmap_t bm;

  rc = framing_render(opaque, &bm);
  if (rc == result_OK)
    rc = bitmap_convert(NULL, &bm, pixelfmt_rgba8888, out);

  free(bm.base);
  return rc;
}

/* ----------------------------------------------------------------------- */

/* Open the window, or refit it, for the page's size */
static result_t framing_fit(framing_task_t *task)
{
  stagebox_t boxes[stage_MAX_BOXES];
  size_t     nboxes;

  return task_window_fit(task->base.delegate, &task->base.window, "Framing",
                         wuss_WINDOW_DEFAULT | wuss_WINDOW_FOCUSABLE,
                         wuss_NO_BACKDROP,
                         framing_stage(task, SIZE2D(0, 0), boxes, &nboxes),
                         SIZE2D(32, 32));
}

/* Set the Canvas dialogue for the page */
static result_t framing_canvas_update(framing_task_t *task)
{
  paintingnew_set_size(task->canvas, task->doc.page);
  return paintingnew_offer_palette(task->canvas, task->doc.paper);
}

/* Undo, or redo the last step undone. The selection changes to what it was
 * then. The window keeps its size, even if the page's changes. */
static result_t framing_undo(framing_task_t *task, int redo)
{
  result_t   rc;
  stagebox_t boxes[stage_MAX_BOXES];
  size_t     nboxes;

  framing_drag_end(task);
  if (task->menu_selected)
    framing_select_all(task, 0); /* MENU's selection is not to be kept */

  if (!framing_history_step(&task->history, &task->doc, redo))
    return result_OK;

  framing_menu_update(task);
  rc = framing_canvas_update(task); /* the menu can stay open */
  if (rc != result_OK)
    return rc;

  /* also redraws the whole window */
  rc = wuss_window_set_doc(task->base.window,
                           framing_stage(task, SIZE2D(0, 0), boxes, &nboxes));
  if (rc != result_OK)
    return rc;

  return framing_info_update(task);
}

/* paintingnew_accept_fn_t: opaque is the framing_task_t. Images keep their
 * place from the page's top left, unless that is now out of reach. */
static result_t framing_canvas_accept(const paintingnew_params_t *params,
                                      void                       *opaque)
{
  result_t        rc;
  framing_task_t *task;
  int             i;
  framing_item_t *item;
  point_t         delta;

  task = opaque;
  if (task->base.window == NULL)
    return result_OK;

  rc = framing_begin(task);
  if (rc != result_OK)
    return rc;

  task->doc.page  = params->size;
  task->doc.paper = params->bg;
  for (i = 0; i < task->doc.nitems; i++)
  {
    item         = &task->doc.items[i];
    delta        = framing_limit(task, item, POINT(0, 0));
    item->pos.x += delta.x;
    item->pos.y += delta.y;
  }
  framing_end(task);

  rc = framing_fit(task);
  wuss_window_invalidate_visible(task->base.window);
  if (rc != result_OK)
    return rc;

  return framing_info_update(task);
}

/* Load the artwork for bitmap frames. Without it their row is shaded. */
static void framing_load_art(framing_task_t *task)
{
  result_t    rc;
  const char *path;
  size2d_t    size;

  path = pathf("%s/resources/wuss-tasks/framing/frame.png",
               wuss_get_resources(task->base.wuss));
  rc   = bitmap_load_deep(NULL, &task->frame_art, path, pixelfmt_rgba8888);
  if (rc != result_OK)
  {
    logf_warning("framing: cannot load \"%s\" (rc=0x%X)", path, rc);
    task->frame_art.base = NULL;
    return;
  }

  size = task->frame_art.size;
  if (size.w != size.h || size.w % 3 != 0)
  {
    logf_warning("framing: \"%s\" is not a 3x3 grid of square cells", path);
    free(task->frame_art.base);
    task->frame_art.base = NULL;
  }
}

/* Build the Frame submenu and its Width submenu */
static void framing_frame_menu_init(framing_task_t *task)
{
  int i;

  for (i = 0; i < (int) NELEMS(framing_widths); i++)
    WUSS_MENU_ITEM(task->width_items, i, framing_widths[i].text,
                   wuss_MENU_ITEM_NONE);
  WUSS_MENU_TITLE(task->width_menu, "Width", task->width_items,
                  NELEMS(task->width_items));

  WUSS_MENU_ITEM(task->frame_items, framing_FRAME_NONE, "None",
                 wuss_MENU_ITEM_NONE);
  WUSS_MENU_ITEM(task->frame_items, framing_FRAME_PLAIN, "Plain",
                 wuss_MENU_ITEM_NONE);
  WUSS_MENU_ITEM(task->frame_items, framing_FRAME_BITMAP, "Bitmap",
                 wuss_MENU_ITEM_NONE);
  WUSS_MENU_ITEM_MENU(task->frame_items, FRAMING_FRAME_WIDTH, "Width",
                      wuss_MENU_ITEM_DASHED, &task->width_menu);
  WUSS_MENU_ITEM_MENU(task->frame_items, FRAMING_FRAME_COLOUR, "Colour",
                      wuss_MENU_ITEM_PRE_OPEN,
                      wuss_colourmenu_menu(task->base.wuss));
  WUSS_MENU_TITLE(task->frame_menu, "Frame", task->frame_items,
                  NELEMS(task->frame_items));
  wuss_menu_disable_item_live(NULL, &task->frame_menu, framing_FRAME_BITMAP,
                              task->frame_art.base == NULL);
}

static result_t framing_init(framing_task_t *task)
{
  result_t rc;

  stageconfig_init(&task->stagecfg);
  task->stagecfg.pasteboard_min = FRAMING_PASTEBOARD;
  task->stagecfg.margin         = 0; /* images run to the page's edges */
  task->doc.page                = SIZE2D(FRAMING_PAGE_W, FRAMING_PAGE_H);
  task->doc.paper               = colour_rgb(255, 255, 255);
  task->dithering               = screen_DITHER_BLUE_NOISE;
  task->plain.kind              = framing_FRAME_PLAIN;
  task->plain.width             = 8;
  task->plain.colour            = colour_rgb(0, 0, 0);
  framing_load_art(task);

  rc = paintingnew_create(&task->canvas, task->base.wuss, "Canvas", "Apply", 0,
                          framing_canvas_accept, task);
  if (rc != result_OK)
    return rc;

  rc = framing_info_update(task);
  if (rc != result_OK)
    return rc;

  rc = framing_arrangedlg_create(&task->arrange, &task->base,
                                 framing_arrange);
  if (rc != result_OK)
    return rc;

  rc = wuss_saveas_set_option(task->base.saveas, "Selection");
  if (rc != result_OK)
    return rc;

  displaymenu_init(&task->display, task->dithering);

  WUSS_MENU_ITEM_SHORTCUT(task->edit_items, FRAMING_EDIT_UNDO, "Undo",
                          wuss_MENU_ITEM_NONE, "F8");
  WUSS_MENU_ITEM_SHORTCUT(task->edit_items, FRAMING_EDIT_REDO, "Redo",
                          wuss_MENU_ITEM_NONE, "F9");
  WUSS_MENU_ITEM_SHORTCUT(task->edit_items, FRAMING_EDIT_DELETE, "Delete",
                          wuss_MENU_ITEM_DASHED, "DEL");
  WUSS_MENU_ITEM_SHORTCUT(task->edit_items, FRAMING_EDIT_SELECT_ALL,
                          "Select all", wuss_MENU_ITEM_NONE, "^A");
  WUSS_MENU_ITEM_SHORTCUT(task->edit_items, FRAMING_EDIT_CLEAR_SELECTION,
                          "Clear selection", wuss_MENU_ITEM_NONE, "^Z");
  WUSS_MENU_TITLE(task->edit_menu, "Edit", task->edit_items,
                  NELEMS(task->edit_items));

  WUSS_MENU_ITEM_SHORTCUT(task->object_items, FRAMING_OBJECT_FRONT,
                          "Bring to front", wuss_MENU_ITEM_NONE, "^F");
  WUSS_MENU_ITEM_SHORTCUT(task->object_items, FRAMING_OBJECT_BACK,
                          "Send to back", wuss_MENU_ITEM_NONE, "^B");
  WUSS_MENU_ITEM_WINDOW(task->object_items, FRAMING_OBJECT_ARRANGE, "Arrange",
                        wuss_MENU_ITEM_PRE_OPEN,
                        wuss_dialogue_window(task->arrange.dialogue));
  framing_frame_menu_init(task);
  WUSS_MENU_ITEM_MENU(task->object_items, FRAMING_OBJECT_FRAME, "Frame",
                      wuss_MENU_ITEM_NONE, &task->frame_menu);
  WUSS_MENU_TITLE(task->object_menu, "Object", task->object_items,
                  NELEMS(task->object_items));

  WUSS_MENU_ITEM_WINDOW(task->menu_items, FRAMING_MENU_INFO, "Info",
                        wuss_MENU_ITEM_NONE, wuss_info_window(task->info));
  taskapp_save_row(&task->base, task->menu_items, FRAMING_MENU_SAVE,
                   wuss_MENU_ITEM_NONE);
  WUSS_MENU_ITEM_MENU(task->menu_items, FRAMING_MENU_EDIT, "Edit",
                      wuss_MENU_ITEM_NONE, &task->edit_menu);
  WUSS_MENU_ITEM_MENU(task->menu_items, FRAMING_MENU_DISPLAY, "Display",
                      wuss_MENU_ITEM_NONE, &task->display.menu);
  WUSS_MENU_ITEM_WINDOW(task->menu_items, FRAMING_MENU_CANVAS, "Canvas",
                        wuss_MENU_ITEM_PRE_OPEN,
                        paintingnew_window(task->canvas));
  WUSS_MENU_ITEM_MENU(task->menu_items, FRAMING_MENU_OBJECT, "Object",
                      wuss_MENU_ITEM_NONE, &task->object_menu);
  WUSS_MENU_TITLE(task->base.menu, "Framing", task->menu_items,
                  NELEMS(task->menu_items));
  framing_menu_update(task);

  return framing_fit(task);
}

static result_t framing_redraw(const framing_task_t *task,
                               const wuss_event_t   *event)
{
  result_t              rc;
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
  const framing_item_t *item;

  scr    = event->data.redraw.scr;
  bounds = event->data.redraw.bounds;
  ox     = bounds->x0 - event->data.redraw.scroll.x;
  oy     = bounds->y0 - event->data.redraw.scroll.y;

  sz = framing_stage(task, box_size(bounds), boxes, &nboxes);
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
  rc     = framing_draw_items(task, scr, origin);

  /* over every image, so that a covered one's selection shows */
  for (j = 0; j < task->doc.nitems; j++)
  {
    item = &task->doc.items[j];
    if (!item->selected)
      continue;
    box = framing_item_box(item, origin);
    box_grow(&box, 1);
    screen_draw_rect(scr, box.x0, box.y0, box_size(&box),
                     colour_rgb(255, 0, 0));
  }

  wuss_rubberband_draw(&task->band, event, colour_rgb(0, 0, 0));

  return rc;
}

/* ----------------------------------------------------------------------- */

/* Move the selection with the pointer, now at p, as one: all of it stops when
 * any image reaches its limit */
static result_t framing_drag(framing_task_t *task, point_t p)
{
  result_t        rc;
  point_t         delta;
  int             i;
  framing_item_t *item;

  if (!task->dragging)
  {
    if (!wuss_drag_past_threshold(task->base.wuss, task->press, p))
      return result_OK;
    rc = framing_begin(task); /* and lets go of the images */
    if (rc != result_OK)
      return rc;
    task->pressed  = 1;
    task->dragging = 1;
  }

  delta = POINT(p.x - task->press.x - task->dragged.x,
                p.y - task->press.y - task->dragged.y);
  for (i = 0; i < task->doc.nitems; i++)
    if (task->doc.items[i].selected)
      delta = framing_limit(task, &task->doc.items[i], delta);
  if (delta.x == 0 && delta.y == 0)
    return result_OK;

  for (i = 0; i < task->doc.nitems; i++)
  {
    item = &task->doc.items[i];
    if (!item->selected)
      continue;
    framing_invalidate(task, item);
    item->pos.x += delta.x;
    item->pos.y += delta.y;
    framing_invalidate(task, item);
  }
  task->dragged.x += delta.x;
  task->dragged.y += delta.y;
  return result_OK;
}

/* End the rubber band, adding the images it touches to the selection */
static void framing_band_end(framing_task_t *task)
{
  point_t origin;
  int     i;
  box_t   box;

  wuss_rubberband_end(&task->band, task->base.window);

  origin = framing_origin(task);
  for (i = 0; i < task->doc.nitems; i++)
  {
    box = framing_item_box(&task->doc.items[i], origin);
    if (box_intersects(&box, &task->band.box))
      framing_select(task, i, 1);
  }
}

/* A press, as in Filing: SELECT selects only the image under the pointer, or
 * keeps a selection it is part of; ADJUST toggles it; a press on none starts a
 * rubber band */
static result_t framing_press(framing_task_t     *task,
                              const wuss_event_t *event)
{
  static const inset_t zones = INSET(0, 0, 0, 0);

  result_t      rc;
  wuss_button_t button;
  point_t       p;
  int           i;

  button = event->data.mouse.button;
  p      = event->data.mouse.point;
  i      = framing_hit(task, p);

  if (button & wuss_BUTTON_MENU)
  {
    if (i >= 0 && framing_nselected(task) == 0)
    {
      framing_select(task, i, 1);
      task->menu_selected = 1;
    }
    framing_menu_update(task);
    rc = framing_canvas_update(task);
    if (rc != result_OK)
      return rc;
    return wuss_menu_open_at_pointer(task->base.delegate, &task->base.menu,
                                     &task->base.menu_handle);
  }

  if (!(button & (wuss_BUTTON_SELECT | wuss_BUTTON_ADJUST)))
    return result_OK;

  framing_drag_end(task);
  if (i < 0)
  {
    if (button & wuss_BUTTON_SELECT)
      framing_select_all(task, 0);
    wuss_rubberband_start(&task->band, task->base.window, p);
  }
  else
  {
    if (button & wuss_BUTTON_ADJUST)
    {
      framing_select(task, i, !task->doc.items[i].selected);
    }
    else if (!task->doc.items[i].selected)
    {
      framing_select_all(task, 0);
      framing_select(task, i, 1);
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

static result_t framing_mouse(framing_task_t     *task,
                              const wuss_event_t *event)
{
  point_t p;

  p = event->data.mouse.point;

  switch (event->data.mouse.action)
  {
  case wuss_MOUSE_DOWN:
    return framing_press(task, event);

  case wuss_MOUSE_MOVE:
    /* hover moves carry no button state: only a captured move is a drag */
    if (!wuss_is_capturing(task->base.wuss))
      framing_drag_end(task);
    else if (task->band.active)
      wuss_rubberband_to(&task->band, task->base.window, p);
    else if (task->pressed)
      return framing_drag(task, p);
    return result_OK;

  case wuss_MOUSE_UP:
    if (task->band.active)
      framing_band_end(task);
    framing_drag_end(task);
    return result_OK;

  default:
    return result_OK;
  }
}

static result_t framing_handle(wuss_window_t      *window,
                               const wuss_event_t *event,
                               void               *task_data)
{
  result_t        rc;
  framing_task_t *task;
  colour_t        colour;

  task = task_data;

  if (window != NULL &&
      window == wuss_dialogue_window(task->arrange.dialogue))
    return framing_arrangedlg_event(&task->arrange, event);

  switch (event->kind)
  {
  /* the Info box is another of this task's windows */
  case wuss_EVENT_REDRAW:
    if (window != task->base.window)
      return result_OK;
    return framing_redraw(task, event);

  case wuss_EVENT_MOUSE:
    if (window != task->base.window)
      return result_OK;
    return framing_mouse(task, event);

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
    else if (wuss_menu_select_is(event, &task->edit_menu, FRAMING_EDIT_UNDO))
    {
      return framing_undo(task, 0);
    }
    else if (wuss_menu_select_is(event, &task->edit_menu, FRAMING_EDIT_REDO))
    {
      return framing_undo(task, 1);
    }
    else if (wuss_menu_select_is(event, &task->edit_menu,
                                 FRAMING_EDIT_DELETE))
    {
      return framing_delete_selected(task);
    }
    else if (wuss_menu_select_is(event, &task->edit_menu,
                                 FRAMING_EDIT_SELECT_ALL))
    {
      framing_select_all(task, 1);
    }
    else if (wuss_menu_select_is(event, &task->edit_menu,
                                 FRAMING_EDIT_CLEAR_SELECTION))
    {
      framing_select_all(task, 0);
    }
    else if (wuss_menu_select_is(event, &task->object_menu,
                                 FRAMING_OBJECT_FRONT))
    {
      return framing_restack(task, 1);
    }
    else if (wuss_menu_select_is(event, &task->object_menu,
                                 FRAMING_OBJECT_BACK))
    {
      return framing_restack(task, 0);
    }
    else if (event->data.menu_select.menu == &task->frame_menu &&
             event->data.menu_select.index < FRAMING_FRAME_WIDTH)
    {
      return framing_set_frame(task,
                               (framing_frame_kind_t)
                               event->data.menu_select.index,
                               0, NULL);
    }
    else if (event->data.menu_select.menu == &task->width_menu)
    {
      return framing_set_frame(task, framing_FRAME_PLAIN,
                               framing_widths[event->data.menu_select.index].width,
                               NULL);
    }
    else if (wuss_colourmenu_selected_rgb(task->base.wuss, event, &colour))
    {
      return framing_set_frame(task, framing_FRAME_PLAIN, 0, &colour);
    }
    return result_OK;

  case wuss_EVENT_PRE_SUBMENU_OPEN:
    /* only the Frame submenu's Colour row asks */
    return framing_open_colours(task, event);

  case wuss_EVENT_MENU_CLOSED:
    /* a pick acts on the image that MENU selected, and settles the selection
     * itself */
    if (task->menu_selected && !event->data.menu_closed.picked)
      framing_select_all(task, 0);
    return result_OK;

  case wuss_EVENT_MESSAGE:
    if (task->base.window == NULL || window != task->base.window)
      return result_OK;
    return taskapp_window_data_load(task->base.wuss, task->base.delegate, task,
                                    (taskapp_data_load_fn_t) framing_load,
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
    framing_arrangedlg_destroy(&task->arrange);
    return result_OK;

  case wuss_EVENT_QUIT:
    paintingnew_destroy(task->canvas);
    wuss_info_destroy(task->info);
    framing_arrangedlg_destroy(&task->arrange);
    free(task->frame_art.base);
    framing_history_free(&task->history, &task->doc);
    return result_OK;

  default:
    return result_OK;
  }
}

/* ----------------------------------------------------------------------- */

const taskapp_desc_t framing_desc =
{
  .name             = "Framing",
  .purpose          = "Arrange images on a page",
  .data_load        = (taskapp_data_load_fn_t) framing_load,
  .data_load_bitmap = framing_load_bitmap,
  .save_name        = "framing.png",
  .save             = framing_save,
  .save_bitmap      = framing_save_bitmap,
  .edits            = taskapp_image_types,
  .flags            = taskapp_desc_FLAG_ALL_WINDOWS, /* the Arrange box takes
                                                      * keys */
  .instance_size    = sizeof(framing_task_t),
  .init             = (taskapp_init_fn_t) framing_init,
  .handle           = framing_handle
};

result_t framing_app_create(wuss_t *wuss)
{
  return taskapp_install(wuss, &framing_desc);
}

#endif /* WUSS_APP */
