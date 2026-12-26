/* wuss/tasks/framing/framing.c -- image arranging task */

#ifdef WUSS_APP

#include <ctype.h>
#include <limits.h>
#include <stddef.h>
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
#include "io/dirlist.h"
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
#include "../common/stagecolours.h"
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
  FRAMING_MENU_VIEW,
  FRAMING_MENU_CANVAS,
  FRAMING_MENU_IMAGE,
  FRAMING_MENU__LIMIT
};

/* rows of the Edit submenu */
enum
{
  FRAMING_EDIT_UNDO,
  FRAMING_EDIT_REDO,
  FRAMING_EDIT_DUPLICATE,
  FRAMING_EDIT_DELETE,
  FRAMING_EDIT_SELECT_ALL,
  FRAMING_EDIT_CLEAR_SELECTION,
  FRAMING_EDIT__LIMIT
};

/* rows of the View submenu */
enum
{
  FRAMING_VIEW_SHOW_GRID,
  FRAMING_VIEW_LOCK_GRID,
  FRAMING_VIEW_GRID_SPACING,
  FRAMING_VIEW_DITHERING,
  FRAMING_VIEW_COLOURS,
  FRAMING_VIEW__LIMIT
};

/* rows of the Image submenu */
enum
{
  FRAMING_IMAGE_FRONT,
  FRAMING_IMAGE_BACK,
  FRAMING_IMAGE_SNAP,
  FRAMING_IMAGE_ARRANGE,
  FRAMING_IMAGE_FRAME,
  FRAMING_IMAGE__LIMIT
};

/* rows of the Frame submenu: a framing_frame_kind_t each, then a plain
 * frame's settings */
enum
{
  FRAMING_FRAME_WIDTH = framing_FRAME_BITMAP + 1,
  FRAMING_FRAME_OFFSET,
  FRAMING_FRAME_RADIUS,
  FRAMING_FRAME_COLOURS,
  FRAMING_FRAME_SHADOW,
  FRAMING_FRAME__LIMIT
};

/* rows of the Frame submenu's Colours submenu */
enum
{
  FRAMING_COLOURS_INTERIOR,
  FRAMING_COLOURS_EXTERIOR,
  FRAMING_COLOURS__LIMIT
};

/* rows of the Shadow submenu */
enum
{
  FRAMING_SHADOW_ON,
  FRAMING_SHADOW_OFFSET,
  FRAMING_SHADOW_BLUR,
  FRAMING_SHADOW_OPACITY,
  FRAMING_SHADOW_COLOUR,
  FRAMING_SHADOW__LIMIT
};

/* A frame's setting, by where it is in a framing_frame_t. Settings from shadow
 * on are the shadow's; those before are the frame's own. */
#define FRAMING_FIELD(member) offsetof(framing_frame_t, member)

/* submenus that each offer some values for one setting: from FRAMING_CHOICE_
 * WIDTH on, a frame's */
enum
{
  FRAMING_CHOICE_GRID,
  FRAMING_CHOICE_WIDTH,
  FRAMING_CHOICE_OFFSET,
  FRAMING_CHOICE_RADIUS,
  FRAMING_CHOICE_SHADOW_OFFSET,
  FRAMING_CHOICE_SHADOW_BLUR,
  FRAMING_CHOICE_SHADOW_OPACITY,
  FRAMING_CHOICE__LIMIT
};

#define FRAMING_CHOICE_ROWS 7 /* at most */

static const struct
{
  const char *title;
  size_t      field; /* a FRAMING_FIELD, but for the grid */
  int         percent;
  int         n;
  int         values[FRAMING_CHOICE_ROWS];
}
framing_choices[FRAMING_CHOICE__LIMIT] =
{
  { "Grid spacing", 0, 0, 6, { 4, 8, 16, 24, 32, 64 } },
  { "Width",   FRAMING_FIELD(width),  0, 6, { 1, 2, 4, 8, 16, 32 }      },
  { "Offset",  FRAMING_FIELD(offset), 0, 7, { 0, 1, 2, 4, 8, 16, 32 }   },
  { "Radius",  FRAMING_FIELD(radius), 0, 7, { 0, 4, 8, 16, 24, 32, 64 } },
  { "Offset",  FRAMING_FIELD(shadow_offset),  0, 5, { 0, 2, 4, 8, 16 }     },
  { "Blur",    FRAMING_FIELD(shadow_blur),    0, 6, { 0, 2, 4, 8, 16, 32 } },
  { "Opacity", FRAMING_FIELD(shadow_opacity), 1, 4, { 25, 50, 75, 100 }    }
};

typedef struct framing_choice
{
  wuss_menu_t      menu;
  wuss_menu_item_t items[FRAMING_CHOICE_ROWS];
  char             text[FRAMING_CHOICE_ROWS][12];
}
framing_choice_t;

/* window's task: a page on a stage, holding images dropped on it at their
 * native size. An image can overhang the page's edges. */
typedef struct framing_task
{
  taskapp_instance_t   base;
  stageconfig_t        stagecfg;
  stagecolours_t       stage_colours; /* its paper is doc's */
  framing_doc_t        doc;
  framing_history_t    history;
  screen_dither_t      dithering;
  wuss_rubberband_t    band;
  int                  pressed;  /* a selected image is held: moves drag it */
  int                  dragging; /* that press has passed the drag threshold */
  point_t              press;    /* where, in the work area */
  int                  lead;     /* and which image: the one a locked drag
                                  * keeps on the grid */
  point_t              dragged;  /* how far the selection has moved since */
  int                  nudging;  /* the last change was a nudge, so another
                                  * joins its undo step */
  int                  grid;     /* spacing, in pixels */
  int                  grid_shown;
  int                  grid_locked; /* a drag or nudge moves from line to
                                     * line */
  int                  menu_selected; /* the selection is an image that MENU
                                       * selected, for as long as its menu is
                                       * open */
  paintingnew_t       *canvas; /* owned: the Canvas dialogue */
  wuss_info_t         *info;   /* owned: the Info box */
  framing_arrangedlg_t arrange;
  framing_frame_t      defaults; /* what Plain and Drop shadow give */
  framing_art_t        art;      /* owned */
  size_t               colour_field; /* what the open colour menu sets */
  displaymenu_t        display;
  wuss_menu_item_t     menu_items[FRAMING_MENU__LIMIT];
  wuss_menu_t          edit_menu;
  wuss_menu_item_t     edit_items[FRAMING_EDIT__LIMIT];
  wuss_menu_t          view_menu;
  wuss_menu_item_t     view_items[FRAMING_VIEW__LIMIT];
  wuss_menu_t          image_menu;
  wuss_menu_item_t     image_items[FRAMING_IMAGE__LIMIT];
  wuss_menu_t          frame_menu;
  wuss_menu_item_t     frame_items[FRAMING_FRAME__LIMIT];
  wuss_menu_t          artwork_menu; /* a row for each of art's artworks; its
                                      * items are owned */
  wuss_menu_item_t    *artwork_items;
  wuss_menu_t          colours_menu;
  wuss_menu_item_t     colours_items[FRAMING_COLOURS__LIMIT];
  wuss_menu_t          shadow_menu;
  wuss_menu_item_t     shadow_items[FRAMING_SHADOW__LIMIT];
  framing_choice_t    choices[FRAMING_CHOICE__LIMIT];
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

/* As framing_image_box, but with the item's frame. Not with its shadow, which
 * is only for show. */
static box_t framing_item_box(const framing_item_t *item, point_t origin)
{
  box_t box;

  box = framing_image_box(item, origin);
  return framing_frame_outer(&item->frame, &box);
}

/* Redraw an item, its shadow and its selection outline */
static void framing_invalidate(const framing_task_t *task,
                               const framing_item_t *item)
{
  box_t box;

  box = framing_image_box(item, framing_origin(task));
  box = framing_frame_bounds(&item->frame, &box);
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

/* Move an item, redrawing it */
static void framing_move(const framing_task_t *task,
                         framing_item_t       *item,
                         point_t               delta)
{
  if (delta.x == 0 && delta.y == 0)
    return;

  framing_invalidate(task, item);
  item->pos.x += delta.x;
  item->pos.y += delta.y;
  framing_invalidate(task, item);
}

/* The move nearest to delta, from lo to hi, that puts item's top left, with
 * its frame, on the grid */
static point_t framing_snap_move(const framing_task_t *task,
                                 const framing_item_t *item,
                                 point_t               delta,
                                 point_t               lo,
                                 point_t               hi)
{
  box_t box;

  box = framing_item_box(item, POINT(0, 0));
  return POINT(framing_snap(box.x0 + delta.x, task->grid, box.x0 + lo.x,
                            box.x0 + hi.x) - box.x0,
               framing_snap(box.y0 + delta.y, task->grid, box.y0 + lo.y,
                            box.y0 + hi.y) - box.y0);
}

/* The move that snaps item to the grid from where it is */
static point_t framing_snap_item(const framing_task_t *task,
                                 const framing_item_t *item)
{
  return framing_snap_move(task, item, POINT(0, 0),
                           framing_limit(task, item, POINT(INT_MIN, INT_MIN)),
                           framing_limit(task, item, POINT(INT_MAX, INT_MAX)));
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

/* Tick the row for value in a choice's submenu, or none if it has no such
 * row */
static void framing_choice_update(framing_task_t *task,
                                  int             choice,
                                  int             value)
{
  int i;

  for (i = 0; i < framing_choices[choice].n; i++)
    wuss_menu_tick_item_live(task->base.menu_handle,
                             &task->choices[choice].menu, i,
                             framing_choices[choice].values[i] == value);
}

/* The value of a setting, other than a colour, in frame */
static int framing_field(const framing_frame_t *frame, size_t field)
{
  int value;

  memcpy(&value, (const char *) frame + field, sizeof(value));
  return value;
}

/* The value of a setting that all the selected images' frames share, or -1 if
 * they differ or none is selected */
static int framing_shared(const framing_task_t *task, size_t field)
{
  int first;
  int shared;
  int i;
  int value;

  first  = 1;
  shared = -1;
  for (i = 0; i < task->doc.nitems; i++)
  {
    if (!task->doc.items[i].selected)
      continue;
    value = framing_field(&task->doc.items[i].frame, field);
    if (!first && value != shared)
      return -1;
    first  = 0;
    shared = value;
  }

  return shared;
}

/* Tick the Frame submenu's rows for what the selected images' frames share */
static void framing_frame_menu_update(framing_task_t *task)
{
  int    kind;
  int    shadow;
  int    artwork;
  int    i;
  size_t field;
  int    on;

  kind    = framing_shared(task, FRAMING_FIELD(kind));
  shadow  = framing_shared(task, FRAMING_FIELD(shadow)) == 1;
  artwork = (kind == framing_FRAME_BITMAP)
            ? framing_shared(task, FRAMING_FIELD(artwork)) : -1;
  for (i = 0; i < FRAMING_FRAME_WIDTH; i++)
    wuss_menu_tick_item_live(task->base.menu_handle, &task->frame_menu, i,
                             i == kind);
  for (i = 0; i < task->artwork_menu.nitems; i++)
    wuss_menu_tick_item_live(task->base.menu_handle, &task->artwork_menu, i,
                             i == artwork);
  wuss_menu_tick_item_live(task->base.menu_handle, &task->shadow_menu,
                           FRAMING_SHADOW_ON, shadow);

  for (i = FRAMING_CHOICE_WIDTH; i < FRAMING_CHOICE__LIMIT; i++)
  {
    field = framing_choices[i].field;
    on    = (field < FRAMING_FIELD(shadow)) ? kind == framing_FRAME_PLAIN
                                            : shadow;
    framing_choice_update(task, i, on ? framing_shared(task, field) : -1);
  }
}

/* Whether framing_restack would change the images' order */
static int framing_can_restack(const framing_task_t *task, int front)
{
  int i;

  for (i = 1; i < task->doc.nitems; i++)
    if (task->doc.items[i - 1].selected == front &&
        task->doc.items[i].selected != front)
      return 1;

  return 0;
}

/* Whether any selected image is off the grid, and can move onto it */
static int framing_can_snap(const framing_task_t *task)
{
  int     i;
  point_t delta;

  for (i = 0; i < task->doc.nitems; i++)
  {
    if (!task->doc.items[i].selected)
      continue;
    delta = framing_snap_item(task, &task->doc.items[i]);
    if (delta.x != 0 || delta.y != 0)
      return 1;
  }

  return 0;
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
  wuss_menu_disable_item_live(h, &task->edit_menu, FRAMING_EDIT_DUPLICATE,
                              n == 0);
  wuss_menu_disable_item_live(h, &task->edit_menu, FRAMING_EDIT_DELETE,
                              n == 0);
  wuss_menu_disable_item_live(h, &task->edit_menu, FRAMING_EDIT_SELECT_ALL,
                              n == task->doc.nitems);
  wuss_menu_disable_item_live(h, &task->edit_menu,
                              FRAMING_EDIT_CLEAR_SELECTION, n == 0);
  wuss_menu_disable_item_live(h, &task->image_menu, FRAMING_IMAGE_FRONT,
                              !framing_can_restack(task, 1));
  wuss_menu_disable_item_live(h, &task->image_menu, FRAMING_IMAGE_BACK,
                              !framing_can_restack(task, 0));
  wuss_menu_disable_item_live(h, &task->image_menu, FRAMING_IMAGE_SNAP,
                              !framing_can_snap(task));
  wuss_menu_disable_item_live(h, &task->image_menu, FRAMING_IMAGE_ARRANGE,
                              n == 0);
  wuss_menu_disable_item_live(h, &task->image_menu, FRAMING_IMAGE_FRAME,
                              n == 0);
  framing_frame_menu_update(task);
  wuss_menu_tick_item_live(h, &task->view_menu, FRAMING_VIEW_SHOW_GRID,
                           task->grid_shown);
  wuss_menu_tick_item_live(h, &task->view_menu, FRAMING_VIEW_LOCK_GRID,
                           task->grid_locked);
  framing_choice_update(task, FRAMING_CHOICE_GRID, task->grid);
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
  int                j;
  char               n[numfmt_GROUPED_MAX];

  bytes = 0;
  for (i = 0; i < task->doc.nitems; i++)
  {
    bm = &task->doc.items[i].bitmap;
    for (j = 0; j < i; j++)
      if (task->doc.items[j].bitmap.base == bm->base)
        break;
    if (j == i) /* else a duplicate, which shares its pixels */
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
  wuss_window_set_pointer(task->base.window, wuss_POINTER_SHAPE_ARROW);
  framing_end(task);
}

/* Start a change to the document, for framing_end to make an undo step. On
 * failure do not make the change. */
static result_t framing_begin(framing_task_t *task)
{
  task->nudging = 0;
  framing_drag_end(task);
  return framing_history_begin(&task->history, &task->doc);
}

static void framing_select(framing_task_t *task, int i, int selected)
{
  task->menu_selected = 0;
  if (task->doc.items[i].selected == selected)
    return;

  task->nudging               = 0;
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
    framing_move(task, item, delta);
    n++;
  }

  free(xs);
  task->menu_selected = 0;
  framing_end(task);
  return result_OK;
}

/* Move each selected image to the nearest place on the grid */
static result_t framing_snap_selected(framing_task_t *task)
{
  result_t        rc;
  int             i;
  framing_item_t *item;

  rc = framing_begin(task);
  if (rc != result_OK)
    return rc;

  for (i = 0; i < task->doc.nitems; i++)
  {
    item = &task->doc.items[i];
    if (item->selected)
      framing_move(task, item, framing_snap_item(task, item));
  }

  task->menu_selected = 0;
  framing_end(task);
  return result_OK;
}

/* Whether frame has the settings that field is one of: it is plain, or has a
 * shadow */
static int framing_has_field(const framing_frame_t *frame, size_t field)
{
  return (field < FRAMING_FIELD(shadow)) ? frame->kind == framing_FRAME_PLAIN
                                         : frame->shadow;
}

/* Set one setting of frame. Artwork makes the frame a bitmap one. A setting of
 * a plain frame makes the frame plain, and one of a shadow turns the shadow
 * on. The rest then come from the defaults. */
static void framing_set_field(const framing_task_t *task,
                              framing_frame_t      *frame,
                              size_t                field,
                              const void           *value,
                              size_t                size)
{
  size2d_t art;
  int      had;
  size_t   start, end;

  if (field == FRAMING_FIELD(artwork))
  {
    memset(frame, 0, FRAMING_FIELD(shadow));
    frame->kind = framing_FRAME_BITMAP;
    memcpy(&frame->artwork, value, size);
    art          = task->art.artworks[frame->artwork].bitmap.size;
    frame->width = art.w / framing_art_cells(art);
    return;
  }

  had   = framing_has_field(frame, field);
  start = (field < FRAMING_FIELD(shadow)) ? 0 : FRAMING_FIELD(shadow);
  end   = (start == 0) ? FRAMING_FIELD(shadow) : sizeof(*frame);

  if (!had)
    memcpy((char *) frame + start, (const char *) &task->defaults + start,
           end - start);
  memcpy((char *) frame + field, value, size);
  if (framing_has_field(frame, field))
    return;

  /* now has no plain frame, or no shadow: clear all but the kind */
  memset((char *) frame + start + sizeof(int), 0, end - start - sizeof(int));
}

/* Set one setting of each selected image's frame. It also becomes the default,
 * unless it is artwork or turns the frame or shadow on or off. */
static result_t framing_set_frame(framing_task_t *task,
                                  size_t          field,
                                  const void     *value,
                                  size_t          size)
{
  result_t        rc;
  int             i;
  framing_item_t *item;

  rc = framing_begin(task);
  if (rc != result_OK)
    return rc;

  if (field != FRAMING_FIELD(kind) && field != FRAMING_FIELD(artwork) &&
      field != FRAMING_FIELD(shadow))
    memcpy((char *) &task->defaults + field, value, size);

  for (i = 0; i < task->doc.nitems; i++)
  {
    item = &task->doc.items[i];
    if (!item->selected)
      continue;

    framing_invalidate(task, item);
    framing_set_field(task, &item->frame, field, value, size);
    framing_invalidate(task, item);
  }

  task->menu_selected = 0;
  framing_end(task);
  return result_OK;
}

/* Open the colour menu for the row that asks, ticking the stage's colour or
 * that of the first selected image that has one */
static result_t framing_open_colours(framing_task_t     *task,
                                     const wuss_event_t *event)
{
  result_t               rc;
  wuss_menu_handle_t     h;
  int                    index;
  const char            *title;
  const framing_frame_t *frame;
  int                    i;
  const framing_item_t  *item;
  colour_t               colour;
  const wuss_menu_t     *menu;

  if (wuss_colourlist_pre_open(&task->stage_colours.list, task->base.wuss,
                               event, &rc))
    return rc;
  task->stage_colours.list.target = NULL; /* the next pick is a frame's */

  h     = event->data.pre_submenu_open.handle;
  index = event->data.pre_submenu_open.index;
  if (wuss_menu_handle_menu(h) == &task->shadow_menu)
  {
    task->colour_field = FRAMING_FIELD(shadow_colour);
    title              = "Colours";
  }
  else if (index == FRAMING_COLOURS_INTERIOR)
  {
    task->colour_field = FRAMING_FIELD(interior);
    title              = "Interior";
  }
  else
  {
    task->colour_field = FRAMING_FIELD(exterior);
    title              = "Exterior";
  }

  frame = &task->defaults;
  for (i = 0; i < task->doc.nitems; i++)
  {
    item = &task->doc.items[i];
    if (item->selected && framing_has_field(&item->frame, task->colour_field))
    {
      frame = &item->frame;
      break;
    }
  }
  memcpy(&colour, (const char *) frame + task->colour_field, sizeof(colour));

  /* only an interior can be None */
  menu = wuss_colourmenu_prepare(task->base.wuss, title,
                                 task->colour_field == FRAMING_FIELD(interior),
                                 wuss_NO_BACKGROUND);
  if (menu == NULL)
    return result_OOM;
  if (colour_get_alpha(&colour) != 0)
    wuss_colourmenu_set_ticked_rgb(task->base.wuss, colour);

  return wuss_menu_open_submenu_now(h, index, menu);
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
static result_t framing_draw_items(framing_task_t *task,
                                   screen_t       *scr,
                                   point_t         origin)
{
  result_t              rc;
  int                   i;
  const framing_item_t *item;
  box_t                 box;

  for (i = 0; i < task->doc.nitems; i++)
  {
    item = &task->doc.items[i];
    box  = framing_image_box(item, origin);
    rc   = framing_frame_draw(scr, &box, &item->bitmap, task->dithering,
                              &item->frame, &task->art);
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
    box = framing_image_box(&task->doc.items[i], POINT(0, 0));
    box = framing_frame_bounds(&task->doc.items[i].frame, &box);
    box_union(&area, &box, &area);
  }

  /* never empty: framing_limit keeps some of each image on the page */
  (void) box_intersection(&area, &page, &area);
  return area;
}

/* Render the area to save, less what overhangs the page. The caller frees
 * bm->base, set even on failure. */
static result_t framing_render(framing_task_t *task, bitmap_t *bm)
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

  task->nudging = 0;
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

/* Take a pick of a stage colour. The paper is the document's, so changing it
 * can be undone. */
static result_t framing_set_stage_colour(framing_task_t     *task,
                                         const wuss_event_t *event)
{
  result_t rc;

  rc = framing_begin(task);
  if (rc != result_OK)
    return rc;

  (void) wuss_colourlist_selected(&task->stage_colours.list, task->base.wuss,
                                  event);
  framing_end(task);
  wuss_window_invalidate_visible(task->base.window);

  return framing_canvas_update(task); /* the menu can stay open */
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

/* Load the artworks for bitmap frames, in name order, and build the submenu
 * that offers them. Any that fail to load are left out. */
static result_t framing_load_art(framing_task_t *task)
{
  result_t               rc;
  char                   dir[DPTLIB_MAXPATH];
  dirlist_t             *list;
  int                    n;
  int                    i;
  const dirlist_entry_t *entry;
  char                   path[DPTLIB_MAXPATH];
  framing_artwork_t     *artwork;

  snprintf(dir, sizeof(dir), "%s",
           pathf("%s/resources/wuss-tasks/framing",
                 wuss_get_resources(task->base.wuss)));
  rc = dirlist_scan(NULL, dir, &list);
  if (rc != result_OK)
  {
    logf_warning("framing: cannot scan \"%s\" (rc=0x%X)", dir, rc);
    return (rc == result_OOM) ? rc : result_OK;
  }

  n                   = dirlist_count(list);
  task->art.artworks  = calloc(MAX(n, 1), sizeof(*task->art.artworks));
  task->artwork_items = calloc(MAX(n, 1), sizeof(*task->artwork_items));
  if (task->art.artworks == NULL || task->artwork_items == NULL)
  {
    dirlist_destroy(list);
    return result_OOM;
  }

  for (i = 0; i < n; i++)
  {
    entry = dirlist_get(list, i);
    if (entry->is_dir || !path_join(dir, entry->leaf, path, sizeof(path)))
      continue;

    artwork = &task->art.artworks[task->art.nartworks];
    if (task_image_load(path, artwork->name, sizeof(artwork->name),
                        &artwork->bitmap, "framing") != result_OK)
      continue;

    if (framing_art_cells(artwork->bitmap.size) == 0)
    {
      logf_warning("framing: \"%s\" is not a 3x3 or 5x5 grid of square cells",
                   path);
      free(artwork->bitmap.base);
      continue;
    }

    artwork->name[0] = (char) toupper((unsigned char) artwork->name[0]);
    WUSS_MENU_ITEM(task->artwork_items, task->art.nartworks, artwork->name,
                   wuss_MENU_ITEM_NONE);
    task->art.nartworks++;
  }

  dirlist_destroy(list);
  WUSS_MENU_TITLE(task->artwork_menu, "Bitmap", task->artwork_items,
                  task->art.nartworks);
  return result_OK;
}

static void framing_free_art(framing_task_t *task)
{
  int i;

  for (i = 0; i < task->art.nartworks; i++)
    free(task->art.artworks[i].bitmap.base);
  free(task->art.artworks);
  free(task->artwork_items);
  free(task->art.shadow.base);
}

/* Build the submenus that offer values */
static void framing_choices_init(framing_task_t *task)
{
  int               i;
  framing_choice_t *choice;
  int               j;
  int               value;

  for (i = 0; i < FRAMING_CHOICE__LIMIT; i++)
  {
    choice = &task->choices[i];
    for (j = 0; j < framing_choices[i].n; j++)
    {
      value = framing_choices[i].values[j];
      if (value == 0)
        strcpy(choice->text[j], "None");
      else if (framing_choices[i].percent)
        snprintf(choice->text[j], sizeof(choice->text[j]), "%d%%", value);
      else
        snprintf(choice->text[j], sizeof(choice->text[j]),
                 (value == 1) ? "%d pixel" : "%d pixels", value);
      WUSS_MENU_ITEM(choice->items, j, choice->text[j], wuss_MENU_ITEM_NONE);
    }
    WUSS_MENU_TITLE(choice->menu, framing_choices[i].title, choice->items,
                    framing_choices[i].n);
  }
}

/* Build the Frame submenu and its Colours and Shadow submenus */
static void framing_frame_menu_init(framing_task_t *task)
{
  const wuss_menu_t *colourmenu;

  colourmenu = wuss_colourmenu_menu(task->base.wuss);
  WUSS_MENU_ITEM_MENU(task->colours_items, FRAMING_COLOURS_INTERIOR,
                      "Interior", wuss_MENU_ITEM_PRE_OPEN, colourmenu);
  WUSS_MENU_ITEM_MENU(task->colours_items, FRAMING_COLOURS_EXTERIOR,
                      "Exterior", wuss_MENU_ITEM_PRE_OPEN, colourmenu);
  WUSS_MENU_TITLE(task->colours_menu, "Colours", task->colours_items,
                  NELEMS(task->colours_items));

  WUSS_MENU_ITEM(task->shadow_items, FRAMING_SHADOW_ON, "Drop shadow",
                 wuss_MENU_ITEM_NONE);
  WUSS_MENU_ITEM_MENU(task->shadow_items, FRAMING_SHADOW_OFFSET, "Offset",
                      wuss_MENU_ITEM_DASHED,
                      &task->choices[FRAMING_CHOICE_SHADOW_OFFSET].menu);
  WUSS_MENU_ITEM_MENU(task->shadow_items, FRAMING_SHADOW_BLUR, "Blur",
                      wuss_MENU_ITEM_NONE,
                      &task->choices[FRAMING_CHOICE_SHADOW_BLUR].menu);
  WUSS_MENU_ITEM_MENU(task->shadow_items, FRAMING_SHADOW_OPACITY, "Opacity",
                      wuss_MENU_ITEM_NONE,
                      &task->choices[FRAMING_CHOICE_SHADOW_OPACITY].menu);
  WUSS_MENU_ITEM_MENU(task->shadow_items, FRAMING_SHADOW_COLOUR, "Colours",
                      wuss_MENU_ITEM_PRE_OPEN, colourmenu);
  WUSS_MENU_TITLE(task->shadow_menu, "Shadow", task->shadow_items,
                  NELEMS(task->shadow_items));

  WUSS_MENU_ITEM(task->frame_items, framing_FRAME_NONE, "None",
                 wuss_MENU_ITEM_NONE);
  WUSS_MENU_ITEM(task->frame_items, framing_FRAME_PLAIN, "Plain",
                 wuss_MENU_ITEM_NONE);
  WUSS_MENU_ITEM_MENU(task->frame_items, framing_FRAME_BITMAP, "Bitmap",
                      wuss_MENU_ITEM_NONE, &task->artwork_menu);
  WUSS_MENU_ITEM_MENU(task->frame_items, FRAMING_FRAME_WIDTH, "Width",
                      wuss_MENU_ITEM_DASHED,
                      &task->choices[FRAMING_CHOICE_WIDTH].menu);
  WUSS_MENU_ITEM_MENU(task->frame_items, FRAMING_FRAME_OFFSET, "Offset",
                      wuss_MENU_ITEM_NONE,
                      &task->choices[FRAMING_CHOICE_OFFSET].menu);
  WUSS_MENU_ITEM_MENU(task->frame_items, FRAMING_FRAME_RADIUS, "Radius",
                      wuss_MENU_ITEM_NONE,
                      &task->choices[FRAMING_CHOICE_RADIUS].menu);
  WUSS_MENU_ITEM_MENU(task->frame_items, FRAMING_FRAME_COLOURS, "Colours",
                      wuss_MENU_ITEM_NONE, &task->colours_menu);
  WUSS_MENU_ITEM_MENU(task->frame_items, FRAMING_FRAME_SHADOW, "Shadow",
                      wuss_MENU_ITEM_NONE, &task->shadow_menu);
  WUSS_MENU_TITLE(task->frame_menu, "Frame", task->frame_items,
                  NELEMS(task->frame_items));
  wuss_menu_disable_item_live(NULL, &task->frame_menu, framing_FRAME_BITMAP,
                              task->art.nartworks == 0);
}

static result_t framing_init(framing_task_t *task)
{
  result_t rc;

  stageconfig_init(&task->stagecfg);
  task->stagecfg.pasteboard_min = FRAMING_PASTEBOARD;
  /* the stage draws its border within the margin: with room for only that,
   * images run to the page's edges and the border covers none of the page */
  task->stagecfg.margin         = task->stagecfg.stroke;
  task->doc.page                = SIZE2D(FRAMING_PAGE_W, FRAMING_PAGE_H);
  stagecolours_init(&task->stage_colours, task->base.wuss, &task->doc.paper);
  task->dithering               = screen_DITHER_BLUE_NOISE;
  task->grid                    = 16;
  task->defaults.kind           = framing_FRAME_PLAIN;
  task->defaults.width          = 8;
  task->defaults.radius         = 24;
  task->defaults.exterior       = colour_rgb(0, 0, 0);
  task->defaults.shadow         = 1;
  task->defaults.shadow_offset  = 4;
  task->defaults.shadow_blur    = 8;
  task->defaults.shadow_opacity = 50;
  task->defaults.shadow_colour  = colour_rgb(0, 0, 0);

  rc = framing_load_art(task);
  if (rc != result_OK)
    return rc;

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
  WUSS_MENU_ITEM_SHORTCUT(task->edit_items, FRAMING_EDIT_DUPLICATE,
                          "Duplicate", wuss_MENU_ITEM_DASHED, "^D");
  WUSS_MENU_ITEM_SHORTCUT(task->edit_items, FRAMING_EDIT_DELETE, "Delete",
                          wuss_MENU_ITEM_NONE, "DEL");
  WUSS_MENU_ITEM_SHORTCUT(task->edit_items, FRAMING_EDIT_SELECT_ALL,
                          "Select all", wuss_MENU_ITEM_NONE, "^A");
  WUSS_MENU_ITEM_SHORTCUT(task->edit_items, FRAMING_EDIT_CLEAR_SELECTION,
                          "Clear selection", wuss_MENU_ITEM_NONE, "^Z");
  WUSS_MENU_TITLE(task->edit_menu, "Edit", task->edit_items,
                  NELEMS(task->edit_items));

  framing_choices_init(task);
  WUSS_MENU_ITEM_SHORTCUT(task->view_items, FRAMING_VIEW_SHOW_GRID,
                          "Show grid", wuss_MENU_ITEM_NONE, "G");
  WUSS_MENU_ITEM_SHORTCUT(task->view_items, FRAMING_VIEW_LOCK_GRID,
                          "Lock to grid", wuss_MENU_ITEM_NONE, "L");
  WUSS_MENU_ITEM_MENU(task->view_items, FRAMING_VIEW_GRID_SPACING,
                      "Grid spacing", wuss_MENU_ITEM_NONE,
                      &task->choices[FRAMING_CHOICE_GRID].menu);
  WUSS_MENU_ITEM_MENU(task->view_items, FRAMING_VIEW_DITHERING, "Dithering",
                      wuss_MENU_ITEM_NONE, &task->display.dithering);
  WUSS_MENU_ITEM_MENU(task->view_items, FRAMING_VIEW_COLOURS, "Colours",
                      wuss_MENU_ITEM_NONE, &task->stage_colours.list.menu);
  WUSS_MENU_TITLE(task->view_menu, "View", task->view_items,
                  NELEMS(task->view_items));

  WUSS_MENU_ITEM_SHORTCUT(task->image_items, FRAMING_IMAGE_FRONT,
                          "Bring to front", wuss_MENU_ITEM_NONE, "^F");
  WUSS_MENU_ITEM_SHORTCUT(task->image_items, FRAMING_IMAGE_BACK,
                          "Send to back", wuss_MENU_ITEM_NONE, "^B");
  WUSS_MENU_ITEM_SHORTCUT(task->image_items, FRAMING_IMAGE_SNAP,
                          "Snap to grid", wuss_MENU_ITEM_NONE, "S");
  WUSS_MENU_ITEM_WINDOW(task->image_items, FRAMING_IMAGE_ARRANGE, "Arrange",
                        wuss_MENU_ITEM_PRE_OPEN,
                        wuss_dialogue_window(task->arrange.dialogue));
  framing_frame_menu_init(task);
  WUSS_MENU_ITEM_MENU(task->image_items, FRAMING_IMAGE_FRAME, "Frame",
                      wuss_MENU_ITEM_NONE, &task->frame_menu);
  WUSS_MENU_TITLE(task->image_menu, "Image", task->image_items,
                  NELEMS(task->image_items));

  WUSS_MENU_ITEM_WINDOW(task->menu_items, FRAMING_MENU_INFO, "Info",
                        wuss_MENU_ITEM_NONE, wuss_info_window(task->info));
  taskapp_save_row(&task->base, task->menu_items, FRAMING_MENU_SAVE,
                   wuss_MENU_ITEM_NONE);
  WUSS_MENU_ITEM_MENU(task->menu_items, FRAMING_MENU_EDIT, "Edit",
                      wuss_MENU_ITEM_NONE, &task->edit_menu);
  WUSS_MENU_ITEM_MENU(task->menu_items, FRAMING_MENU_VIEW, "View",
                      wuss_MENU_ITEM_NONE, &task->view_menu);
  WUSS_MENU_ITEM_WINDOW(task->menu_items, FRAMING_MENU_CANVAS, "Canvas",
                        wuss_MENU_ITEM_PRE_OPEN,
                        paintingnew_window(task->canvas));
  WUSS_MENU_ITEM_MENU(task->menu_items, FRAMING_MENU_IMAGE, "Image",
                      wuss_MENU_ITEM_NONE, &task->image_menu);
  WUSS_MENU_TITLE(task->base.menu, "Framing", task->menu_items,
                  NELEMS(task->menu_items));
  framing_menu_update(task);

  return framing_fit(task);
}

/* Draw the grid's lines over the page: only those in the area being redrawn,
 * and matching their colour to the palette only once */
static void framing_draw_grid(const framing_task_t *task,
                              screen_t             *scr,
                              const box_t          *page)
{
  box_t          clip;
  pixelfmt_any_t pxl;
  int            x, y;

  if (screen_get_clip(scr, &clip) || box_intersection(&clip, page, &clip))
    return;

  pxl = screen_colour_to_pixel(scr, colour_rgb(192, 192, 224));

  /* start from the first line in clip, but not along the page's own edge */
  x = page->x0 + MAX(DIVIDE_ROUNDING_UP(clip.x0 - page->x0, task->grid), 1) *
                 task->grid;
  for (; x < clip.x1; x += task->grid)
    screen_fill_rect_value(scr, x, clip.y0, SIZE2D(1, clip.y1 - clip.y0),
                           pxl);

  y = page->y0 + MAX(DIVIDE_ROUNDING_UP(clip.y0 - page->y0, task->grid), 1) *
                 task->grid;
  for (; y < clip.y1; y += task->grid)
    screen_fill_rect_value(scr, clip.x0, y, SIZE2D(clip.x1 - clip.x0, 1),
                           pxl);
}

static result_t framing_redraw(framing_task_t     *task,
                               const wuss_event_t *event)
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

    colour = stagecolours_get(&task->stage_colours, boxes[i].kind);
    if (colour_get_alpha(&colour) == 0)
      task_draw_checks(scr, &box, POINT(box.x0, box.y0));
    else
      screen_fill_rects(scr, &box, 1, colour);
  }

  origin = POINT(ox + boxes[0].box.x0, oy + sz.h - boxes[0].box.y1);
  if (task->grid_shown)
  {
    box = (box_t) BOX_POS_SIZE(origin.x, origin.y, task->doc.page.w,
                               task->doc.page.h);
    framing_draw_grid(task, scr, &box);
  }
  rc = framing_draw_items(task, scr, origin);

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

/* The furthest that the selection can move as one: all of it stops when any
 * image reaches its limit */
static void framing_reach(const framing_task_t *task,
                          point_t              *lo,
                          point_t              *hi)
{
  int                   i;
  const framing_item_t *item;

  *lo = POINT(INT_MIN, INT_MIN);
  *hi = POINT(INT_MAX, INT_MAX);
  for (i = 0; i < task->doc.nitems; i++)
  {
    item = &task->doc.items[i];
    if (!item->selected)
      continue;
    *lo = framing_limit(task, item, *lo);
    *hi = framing_limit(task, item, *hi);
  }
}

/* Copy the selected images to in front of the others, a little down and right:
 * a grid space if locked to the grid. The copies become the selection. */
static result_t framing_duplicate(framing_task_t *task)
{
  result_t        rc;
  int             nitems;
  int             offset;
  point_t         lo, hi;
  int             i;
  framing_item_t *item;
  framing_item_t *copy;

  nitems = task->doc.nitems;
  if (array_grow((void **) &task->doc.items, sizeof(*task->doc.items), nitems,
                 &task->doc.allocated, framing_nselected(task), 8))
    return result_OOM;

  rc = framing_begin(task);
  if (rc != result_OK)
    return rc;

  offset = task->grid_locked ? task->grid : FRAMING_CASCADE;
  framing_reach(task, &lo, &hi);
  for (i = 0; i < nitems; i++)
  {
    item = &task->doc.items[i];
    if (!item->selected)
      continue;

    copy           = &task->doc.items[task->doc.nitems++];
    *copy          = *item; /* and shares its pixels */
    copy->pos.x   += MIN(offset, hi.x);
    copy->pos.y   += MIN(offset, hi.y);
    item->selected = 0;
    framing_invalidate(task, item);
    framing_invalidate(task, copy);
  }

  task->menu_selected = 0;
  framing_end(task);
  return framing_info_update(task);
}

/* Move the selection as one by delta, limited to lo to hi. If locked to the
 * grid, image lead stays on it and the others keep their places around that
 * one. Returns the move made. */
static point_t framing_move_selected(framing_task_t *task,
                                     int             lead,
                                     point_t         delta,
                                     point_t         lo,
                                     point_t         hi)
{
  int i;

  if (task->grid_locked)
    delta = framing_snap_move(task, &task->doc.items[lead], delta, lo, hi);
  else
    delta = POINT(CLAMP(delta.x, lo.x, hi.x), CLAMP(delta.y, lo.y, hi.y));

  for (i = 0; i < task->doc.nitems; i++)
    if (task->doc.items[i].selected)
      framing_move(task, &task->doc.items[i], delta);

  return delta;
}

/* Move the selection with the pointer, now at p. If locked to the grid, it is
 * the image pressed on that stays on it. */
static result_t framing_drag(framing_task_t *task, point_t p)
{
  result_t rc;
  point_t  delta;
  point_t  lo, hi;

  if (!task->dragging)
  {
    if (!wuss_drag_past_threshold(task->base.wuss, task->press, p))
      return result_OK;
    rc = framing_begin(task); /* and lets go of the images */
    if (rc != result_OK)
      return rc;
    task->pressed  = 1;
    task->dragging = 1;
    wuss_window_set_pointer(task->base.window, wuss_POINTER_SHAPE_GRAB);
  }

  delta = POINT(p.x - task->press.x - task->dragged.x,
                p.y - task->press.y - task->dragged.y);
  framing_reach(task, &lo, &hi);
  delta = framing_move_selected(task, task->lead, delta, lo, hi);
  task->dragged.x += delta.x;
  task->dragged.y += delta.y;
  return result_OK;
}

/* Move the selection one pixel in the arrow key's direction, or eight with
 * Shift. If locked to the grid, move it at least to the next line. A run of
 * nudges is one undo step. */
static result_t framing_nudge(framing_task_t *task, int code, int mods)
{
  result_t rc;
  int      lead;
  int      step;
  point_t  delta;
  point_t  lo, hi;

  for (lead = task->doc.nitems - 1; lead >= 0; lead--)
    if (task->doc.items[lead].selected)
      break;
  if (lead < 0)
    return result_WUSS_KEY_UNCLAIMED;

  step    = (mods & wuss_KEY_MOD_SHIFT) ? 8 : 1;
  delta.x = (code == wuss_KEY_LEFT) ? -step : (code == wuss_KEY_RIGHT) ? step
                                                                       : 0;
  delta.y = (code == wuss_KEY_UP)   ? -step : (code == wuss_KEY_DOWN)  ? step
                                                                       : 0;

  /* a snap must neither stay put nor go another way */
  framing_reach(task, &lo, &hi);
  if (delta.x >= 0)
    lo.x = MIN(delta.x, 1);
  if (delta.x <= 0)
    hi.x = MAX(delta.x, -1);
  if (delta.y >= 0)
    lo.y = MIN(delta.y, 1);
  if (delta.y <= 0)
    hi.y = MAX(delta.y, -1);
  if (lo.x > hi.x || lo.y > hi.y)
    return result_OK; /* at its limit */

  if (!task->nudging)
  {
    rc = framing_begin(task);
    if (rc != result_OK)
      return rc;
  }

  (void) framing_move_selected(task, lead, delta, lo, hi);
  task->menu_selected = 0;
  if (task->nudging)
    framing_menu_update(task);
  else
    framing_end(task);
  task->nudging = 1;
  return result_OK;
}

/* Cancel a drag, putting the images back, or a rubber band */
static result_t framing_cancel(framing_task_t *task)
{
  if (!task->pressed && !task->band.active)
    return result_WUSS_KEY_UNCLAIMED;

  wuss_autoscroll_stop(task->base.wuss);
  wuss_rubberband_end(&task->band, task->base.window);
  task->pressed = 0;
  if (task->dragging)
  {
    task->dragging = 0;
    wuss_window_set_pointer(task->base.window, wuss_POINTER_SHAPE_ARROW);
    framing_history_cancel(&task->history, &task->doc);
    framing_menu_update(task);
    wuss_window_invalidate_visible(task->base.window);
  }

  return result_OK;
}

/* Scroll by the least that shows all of an item, or the top left of one that
 * is too big to fit */
static void framing_scroll_to(framing_task_t       *task,
                              const framing_item_t *item)
{
  box_t    content;
  size2d_t view;
  point_t  scroll;
  box_t    box;

  wuss_window_get_content_bounds(task->base.window, &content);
  view = box_size(&content);
  wuss_window_get_scroll(task->base.window, &scroll);

  box = framing_item_box(item, framing_origin(task));
  box_grow(&box, 1); /* its selection outline */
  box_translated(&box, -scroll.x, -scroll.y, &box);

  wuss_window_scroll_by(task->base.window,
                        POINT(MIN(MAX(box.x1 - view.w, 0), box.x0),
                              MIN(MAX(box.y1 - view.h, 0), box.y0)));
}

/* Select only the next image in front of the selection, or behind it if back,
 * wrapping round, and scroll to it. This reaches images that others cover. */
static result_t framing_select_next(framing_task_t *task, int back)
{
  int n;
  int step;
  int i;

  n = task->doc.nitems;
  if (n == 0)
    return result_WUSS_KEY_UNCLAIMED;

  /* from the selected image nearest the way to go, else from off the end */
  step = back ? -1 : 1;
  for (i = back ? 0 : n - 1; i >= 0 && i < n; i -= step)
    if (task->doc.items[i].selected)
      break;
  i = (i + step + n) % n;

  framing_drag_end(task);
  framing_select_all(task, 0);
  framing_select(task, i, 1);
  framing_scroll_to(task, &task->doc.items[i]);
  return result_OK;
}

/* Handle a key that is not a menu shortcut and has neither Ctrl nor Alt */
static result_t framing_key(framing_task_t *task, int code, int mods)
{
  switch (code)
  {
  case wuss_KEY_ESCAPE:
    return framing_cancel(task);

  case wuss_KEY_TAB:
    return framing_select_next(task, mods & wuss_KEY_MOD_SHIFT);

  case wuss_KEY_LEFT:
  case wuss_KEY_RIGHT:
  case wuss_KEY_UP:
  case wuss_KEY_DOWN:
    return framing_nudge(task, code, mods);

  default:
    return result_WUSS_KEY_UNCLAIMED;
  }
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
    task->lead    = i;
    task->press   = p;
    task->dragged = POINT(0, 0);
  }

  /* scroll at once when dragged past an edge */
  (void) wuss_autoscroll_start(task->base.window,
                               wuss_AUTOSCROLL_HORIZONTAL |
                               wuss_AUTOSCROLL_VERTICAL, &zones, 0);
  return result_OK;
}

/* The pointer is a grab over an image */
static void framing_hover(framing_task_t *task, point_t p)
{
  wuss_window_set_pointer(task->base.window, framing_hit(task, p) >= 0
                                             ? wuss_POINTER_SHAPE_GRAB
                                             : wuss_POINTER_SHAPE_ARROW);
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
    {
      framing_drag_end(task);
      framing_hover(task, p);
    }
    else if (task->band.active)
    {
      wuss_rubberband_to(&task->band, task->base.window, p);
    }
    else if (task->pressed)
    {
      return framing_drag(task, p);
    }
    return result_OK;

  case wuss_MOUSE_UP:
    if (task->band.active)
      framing_band_end(task);
    framing_drag_end(task);
    framing_hover(task, p);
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
  int             i;
  wuss_colour_t   picked;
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
    if (task_key_is_plain(task->base.delegate, &task->base.menu, event, &rc))
      rc = framing_key(task, event->data.key.code, event->data.key.modifiers);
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
                                 FRAMING_EDIT_DUPLICATE))
    {
      return framing_duplicate(task);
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
    else if (wuss_menu_select_is(event, &task->image_menu,
                                 FRAMING_IMAGE_FRONT))
    {
      return framing_restack(task, 1);
    }
    else if (wuss_menu_select_is(event, &task->image_menu,
                                 FRAMING_IMAGE_BACK))
    {
      return framing_restack(task, 0);
    }
    else if (wuss_menu_select_is(event, &task->image_menu,
                                 FRAMING_IMAGE_SNAP))
    {
      return framing_snap_selected(task);
    }
    else if (wuss_menu_select_is(event, &task->view_menu,
                                 FRAMING_VIEW_SHOW_GRID))
    {
      task->grid_shown = !task->grid_shown;
      framing_menu_update(task);
      wuss_window_invalidate_visible(task->base.window);
    }
    else if (wuss_menu_select_is(event, &task->view_menu,
                                 FRAMING_VIEW_LOCK_GRID))
    {
      task->grid_locked = !task->grid_locked;
      framing_menu_update(task);
    }
    else if (event->data.menu_select.menu ==
             &task->choices[FRAMING_CHOICE_GRID].menu)
    {
      i          = event->data.menu_select.index;
      task->grid = framing_choices[FRAMING_CHOICE_GRID].values[i];
      framing_menu_update(task);
      if (task->grid_shown)
        wuss_window_invalidate_visible(task->base.window);
    }
    else if (event->data.menu_select.menu == &task->frame_menu &&
             event->data.menu_select.index < framing_FRAME_BITMAP)
    {
      i = event->data.menu_select.index; /* a framing_frame_kind_t */
      return framing_set_frame(task, FRAMING_FIELD(kind), &i, sizeof(i));
    }
    else if (event->data.menu_select.menu == &task->artwork_menu)
    {
      i = event->data.menu_select.index;
      return framing_set_frame(task, FRAMING_FIELD(artwork), &i, sizeof(i));
    }
    else if (wuss_menu_select_is(event, &task->shadow_menu, FRAMING_SHADOW_ON))
    {
      i = framing_shared(task, FRAMING_FIELD(shadow)) != 1;
      return framing_set_frame(task, FRAMING_FIELD(shadow), &i, sizeof(i));
    }
    else if (wuss_colourmenu_selected(task->base.wuss, event, &picked))
    {
      if (task->stage_colours.list.target != NULL)
        return framing_set_stage_colour(task, event);

      if (picked == wuss_NO_BACKGROUND)
        colour = colour_rgba(0, 0, 0, 0);
      else
        colour = wuss_get_palette(task->base.wuss, NULL)[picked];
      return framing_set_frame(task, task->colour_field, &colour,
                               sizeof(colour));
    }
    for (i = FRAMING_CHOICE_WIDTH; i < FRAMING_CHOICE__LIMIT; i++)
      if (event->data.menu_select.menu == &task->choices[i].menu)
        return framing_set_frame(task, framing_choices[i].field,
                                 &framing_choices[i].values
                                 [event->data.menu_select.index],
                                 sizeof(int));
    return result_OK;

  case wuss_EVENT_PRE_SUBMENU_OPEN:
    /* only the rows for a colour ask */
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
    framing_free_art(task);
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
