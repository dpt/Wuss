/* wuss/tasks/curving/curving.c -- draggable Bezier curve task */

#ifdef WUSS_APP

#include <stdlib.h>

#include <stddef.h>

#ifdef FORTIFY
#include "fortify/fortify.h"
#endif

#include <string.h>

#include "base/utils.h"
#include "framebuf/bmfont.h"
#include "framebuf/colour.h"
#include "framebuf/curve.h"
#include "framebuf/palettes.h"
#include "geom/box.h"
#include "geom/hull.h"
#include "geom/point.h"
#include "utils/fxp.h"
#include "utils/rng.h"
#include "wuss/component/colourmenu.h"
#include "wuss/menu.h"
#include "wuss/window.h"
#include "wuss/wuss.h"

#include "../apps.h"
#include "../common/taskapp.h"
#include "../common/common.h"

#define CURVING_MINCONTROLPTS 2 /* a straight line */
#define CURVING_MAXCONTROLPTS 6 /* a quintic Bezier */
#define CURVING_NKINDS (CURVING_MAXCONTROLPTS - CURVING_MINCONTROLPTS + 1)
#define CURVING_NWIDTHS 6 /* rows in Menu > Width */

/* a single Bezier curve with draggable control points, redrawn as nsegments
 * straight line segments. The mouse wheel adjusts nsegments; an ADJUST click
 * cycles the curve type (line, quadratic, cubic, quartic, quintic) by
 * stepping npoints, the count of points[] actually in play; Menu > Type
 * picks it directly; Menu > Width sets the line thickness; Menu > Hull
 * shows or hides the control points' convex hull; Menu > Randomise scatters
 * the control points and Menu > Reset points puts them back where they
 * started; Menu > Save opens a Save As
 * dialogue (drag its icon onto a Filer window, or Save with a full path
 * already typed) that writes the
 * window's content out. Once a click has given the window the input focus,
 * Left/Right step the curve type, Up/Down step nsegments, H toggles the
 * hull, Ctrl-R scatters the points and R resets them. */
typedef struct curving_task
{
  taskapp_instance_t  base;
  wuss_menu_item_t    menu_items[7]; /* per-instance: a shared static would
                                       * leak one instance's .window pointer
                                       * into another's menu */
  wuss_menu_item_t    type_items[CURVING_NKINDS]; /* one row per curve type */
  wuss_menu_t         type_menu;
  wuss_menu_item_t    width_items[CURVING_NWIDTHS]; /* one row per line width */
  wuss_menu_t         width_menu;
  colour_t             bg, line, blob;
  wuss_colourlist_t    colours; /* Menu > Colours, its one row Background */
  point_t              points[CURVING_MAXCONTROLPTS];
  int                  npoints;     /* CURVING_MINCONTROLPTS..CURVING_MAXCONTROLPTS */
  int                  nsegments;
  int                  width;       /* line width in pixels, from curving_widths */
  int                  dragging;    /* index into points, or -1 if not dragging */
  int                  hull;        /* draw the control points' convex hull */
  rng_t                rng;         /* for Randomise */
}
curving_task_t;

/* MENU click pops this menu; the item table and wuss_menu_t live per-instance
 * in curving_task_t, not as a file-scope static, so that each window's Info row
 * can hold its own .window pointer to the shared proginfo singleton, retargeted
 * just before wuss_menu_open */
enum
{
  CURVING_MENU_SAVE = 0,
  CURVING_MENU_TYPE,
  CURVING_MENU_WIDTH,
  CURVING_MENU_COLOURS,
  CURVING_MENU_HULL,
  CURVING_MENU_RANDOMISE,
  CURVING_MENU_RESET
};

static const char *const curving_colour_names[] = { "Background" };

/* Curve-type name for each valid task->npoints, indexed by
 * npoints - CURVING_MINCONTROLPTS; also the Menu > Type rows. */
static const char *const curving_kind_names[CURVING_NKINDS] =
{
  "Line", "Quadratic", "Cubic", "Quartic", "Quintic"
};

/* Line width in pixels for each Menu > Width row. */
static const int curving_widths[CURVING_NWIDTHS] = { 1, 2, 3, 4, 6, 8 };

static const char *const curving_width_names[CURVING_NWIDTHS] =
{
  "1 px", "2 px", "3 px", "4 px", "6 px", "8 px"
};

#define CURVING_BLOBSZ           8  /* side length of a control-point marker, matches curve-test.c */
#define CURVING_SEGMENTS_DEFAULT 32
#define CURVING_SEGMENTS_MIN     4
#define CURVING_SEGMENTS_MAX     128

/* put every control point back at its starting position */
static void curving_reset_points(curving_task_t *task)
{
  task->points[0] = POINT(10,  10);
  task->points[1] = POINT(10, 140);
  task->points[2] = POINT(210, 10);
  task->points[3] = POINT(210, 140);
  task->points[4] = POINT(110,  10);
  task->points[5] = POINT(110, 140);
}

/* scatter every control point, those out of play too, over the area that the
 * starting positions span */
static void curving_randomise(curving_task_t *task)
{
  int i;

  for (i = 0; i < CURVING_MAXCONTROLPTS; i++)
  {
    task->points[i].x = 10 + rng_range(&task->rng, 201);
    task->points[i].y = 10 + rng_range(&task->rng, 131);
  }
}

static result_t curving_init(curving_task_t *task)
{
  result_t  rc;
  colour_t *fields[1];
  int       i;

  task->bg       = colour_rgb(0xFF, 0xFF, 0xFF);
  task->line      = colour_rgb(0x00, 0x00, 0x00);
  task->blob      = colour_rgb(0x66, 0xCC, 0xFF); /* light blue */
  task->nsegments = CURVING_SEGMENTS_DEFAULT;
  task->width     = curving_widths[0];
  task->npoints   = 4; /* cubic, matching the original task */
  task->dragging  = -1;
  task->hull      = 0;
  curving_reset_points(task);
  rng_seed(&task->rng, (uint32_t) rand());

  fields[0] = &task->bg;
  rc = wuss_colourlist_init(&task->colours, task->base.wuss, NELEMS(fields), fields,
                            curving_colour_names);
  if (rc != result_OK)
    return rc;

  taskapp_save_row(&task->base, task->menu_items, CURVING_MENU_SAVE,
                   wuss_MENU_ITEM_NONE);

  for (i = 0; i < CURVING_NKINDS; i++)
    WUSS_MENU_ITEM(task->type_items, i, curving_kind_names[i],
                   wuss_MENU_ITEM_NONE);

  WUSS_MENU_TITLE(task->type_menu, "Type", task->type_items,
                 NELEMS(task->type_items));

  WUSS_MENU_ITEM_MENU(task->menu_items, CURVING_MENU_TYPE, "Type",
                      wuss_MENU_ITEM_DASHED, &task->type_menu);

  for (i = 0; i < CURVING_NWIDTHS; i++)
    WUSS_MENU_ITEM(task->width_items, i, curving_width_names[i],
                   wuss_MENU_ITEM_NONE);

  WUSS_MENU_TITLE(task->width_menu, "Width", task->width_items,
                  NELEMS(task->width_items));

  WUSS_MENU_ITEM_MENU(task->menu_items, CURVING_MENU_WIDTH, "Width",
                      wuss_MENU_ITEM_NONE, &task->width_menu);

  WUSS_MENU_ITEM_MENU(task->menu_items, CURVING_MENU_COLOURS, "Colours",
                      wuss_MENU_ITEM_NONE, &task->colours.menu);

  WUSS_MENU_ITEM_SHORTCUT(task->menu_items, CURVING_MENU_HULL, "Hull",
                          wuss_MENU_ITEM_NONE, "H");

  WUSS_MENU_ITEM_SHORTCUT(task->menu_items, CURVING_MENU_RANDOMISE,
                          "Randomise", wuss_MENU_ITEM_DASHED, "^R");

  WUSS_MENU_ITEM_SHORTCUT(task->menu_items, CURVING_MENU_RESET, "Reset points",
                          wuss_MENU_ITEM_NONE, "R");

  WUSS_MENU_TITLE(task->base.menu, "Curving", task->menu_items,
                 NELEMS(task->menu_items));

  return result_OK;
}

static int blob_hit(const point_t *p, int x, int y)
{
  int half = CURVING_BLOBSZ / 2;

  return x >= p->x - half && x < p->x + half &&
         y >= p->y - half && y < p->y + half;
}

/* Marker colour for point i of a curve with npoints points: the two end
 * points (0 and npoints - 1) draw in task->blob (light blue); the first and
 * last control points (1 and npoints - 2) draw orange; any remaining interior
 * control points each get their own hue from a set of four, which covers the
 * most a quintic has (two). */
static colour_t blob_colour(const curving_task_t *task, int i)
{
  colour_t control[4];

  if (i == 0 || i == task->npoints - 1)
    return task->blob;

  if (i == 1 || i == task->npoints - 2)
    return colour_rgb(0xFF, 0xA0, 0x00); /* orange */

  control[0] = colour_rgb(0x00, 0xC0, 0x00); /* green  */
  control[1] = colour_rgb(0xC0, 0x00, 0xFF); /* purple */
  control[2] = colour_rgb(0xFF, 0xE0, 0x00); /* yellow */
  control[3] = colour_rgb(0xFF, 0x60, 0xB0); /* pink   */

  return control[(i - 2) % NELEMS(control)];
}

/* index of task->width in curving_widths, for the Menu > Width tick */
static int curving_width_index(const curving_task_t *task)
{
  int i;

  for (i = 0; i < CURVING_NWIDTHS - 1; i++)
    if (curving_widths[i] >= task->width)
      break;

  return i;
}

/* set every tick from the task's state, for the next open and in place on
 * any level now open, as an ADJUST pick leaves the menu open */
static void curving_menu_update(curving_task_t *task)
{
  wuss_menu_handle_t h;

  h = task->base.menu_handle;
  wuss_menu_tick_exclusive_live(h, &task->type_menu,
                                task->npoints - CURVING_MINCONTROLPTS);
  wuss_menu_tick_exclusive_live(h, &task->width_menu,
                                curving_width_index(task));
  wuss_menu_tick_item_live(h, &task->base.menu, CURVING_MENU_HULL,
                           task->hull);
}

static const char *curving_kind_name(int npoints)
{
  return curving_kind_names[npoints - CURVING_MINCONTROLPTS];
}

/* The point at time t on the curve through the first task->npoints points,
 * dispatching on the count: 2 is a straight line, 3..6 the quadratic through
 * quintic Beziers. */
static point_t curving_point(const curving_task_t *task, fix16_t t)
{
  const point_t *p = task->points;

  switch (task->npoints)
  {
  case 2:  return curve_point_on_line(p[0], p[1], t);
  case 3:  return curve_bezier_point_on_quad(p[0], p[1], p[2], t);
  case 4:  return curve_bezier_point_on_cubic(p[0], p[1], p[2], p[3], t);
  case 5:  return curve_bezier_point_on_quartic(p[0], p[1], p[2], p[3],
                                                p[4], t);
  default: return curve_bezier_point_on_quintic(p[0], p[1], p[2], p[3],
                                                p[4], p[5], t);
  }
}

static result_t curving_redraw(const wuss_event_t *event,
                               curving_task_t     *task)
{
  screen_t    *scr;
  const box_t *content, *bounds;
  point_t      prev, cur;
  int          i, half, sx, sy;
  fix16_t      t;

  scr     = event->data.redraw.scr;
  content = event->data.redraw.content;
  bounds  = event->data.redraw.bounds;
  sx      = event->data.redraw.scroll.x;
  sy      = event->data.redraw.scroll.y;

  screen_fill_rect(scr, content->x0, content->y0, box_size(content),
                   task->bg);

  /* control polygon's convex hull, drawn first so the curve and the blobs
   * sit on top of it */
  if (task->hull)
  {
    point_t pts[CURVING_MAXCONTROLPTS];
    point_t hull[2 * CURVING_MAXCONTROLPTS + 1];
    int     nhull, k;

    /* hull_convex sorts its input, so give it a copy */
    memcpy(pts, task->points, (size_t) task->npoints * sizeof(*pts));
    nhull = hull_convex(pts, task->npoints, hull);
    for (k = 0; k < nhull; k++)
    {
      hull[k].x += bounds->x0 - sx;
      hull[k].y += bounds->y0 - sy;
    }
    screen_draw_lines(scr, hull, nhull, colour_rgb(0xFF, 0x00, 0x00));
  }

  /* tangent lines: each end point to its adjacent control point, faint so
   * they sit behind the curve. A straight line has no control points. */
  if (task->npoints > 2)
  {
    point_t tangent[2];
    int     e;

    for (e = 0; e < 2; e++)
    {
      tangent[0] = task->points[e ? task->npoints - 1 : 0];
      tangent[1] = task->points[e ? task->npoints - 2 : 1];
      for (i = 0; i < 2; i++)
      {
        tangent[i].x += bounds->x0 - sx;
        tangent[i].y += bounds->y0 - sy;
      }
      screen_draw_line(scr, tangent[0].x, tangent[0].y,
                       tangent[1].x, tangent[1].y,
                       colour_rgb(0xC0, 0xC0, 0xC0));
    }
  }

  prev = task->points[0];
  prev.x += bounds->x0 - sx; prev.y += bounds->y0 - sy;

  for (i = 1; i <= task->nsegments; i++)
  {
    t   = i * FIX16_ONE / task->nsegments;
    cur = curving_point(task, t);
    cur.x += bounds->x0 - sx; cur.y += bounds->y0 - sy;

    screen_draw_thick_line(scr, prev.x, prev.y, cur.x, cur.y, task->width,
                           task->line);
    /* round the joint: butt-ended segments leave a notch on the outside of
     * each bend */
    if (task->width > 2)
      screen_fill_circle(scr, cur.x, cur.y, task->width / 2, task->line);

    prev = cur;
  }

  half = CURVING_BLOBSZ / 2;
  for (i = 0; i < task->npoints; i++)
  {
    cur = task->points[i];
    cur.x += bounds->x0 - sx; cur.y += bounds->y0 - sy;
    screen_fill_square(scr, cur.x - half, cur.y - half, CURVING_BLOBSZ,
                       blob_colour(task, i));
  }

  /* curve-type label, anchored at document (2, 2) so it scrolls with the
   * content: screen pos = content top-left - scroll + doc offset. Uses bounds,
   * not the per-redraw dirty piece "content", so it is drawn whole on a
   * partial redraw */
  {
    bmfont_t   *font = wuss_get_font(task->base.wuss);
    const char *name = curving_kind_name(task->npoints);

    if (font != NULL)
    {
      int     ascent;
      point_t pos;

      bmfont_get_info(font, NULL, NULL, &ascent, NULL);
      pos = POINT(bounds->x0 - sx + 2, bounds->y0 - sy + 2 + ascent);
      wuss_text_draw(task->base.wuss, wuss_FONT_SLOT_REGULAR, scr, name,
                     (int) strlen(name), task->line, task->bg, &pos, NULL);
    }
  }

  return result_OK;
}

/* the point whose blob is under (x, y), or -1 */
static int curving_hit(const curving_task_t *task, int x, int y)
{
  int i;

  for (i = 0; i < task->npoints; i++)
    if (blob_hit(&task->points[i], x, y))
      return i;

  return -1;
}

static result_t curving_mouse(curving_task_t     *task,
                              wuss_mouse_action_t action,
                              int                 x,
                              int                 y,
                              wuss_button_t       button,
                              wuss_window_t      *window)
{
  /* x,y already arrive in virtual content space: wuss_mouse_click/move add the
   * window's scroll offset before delivering the event. */

  switch (action)
  {
  case wuss_MOUSE_DOWN:
    if (button & wuss_BUTTON_MENU)
    {
      curving_menu_update(task);

      return wuss_menu_open_at_pointer(task->base.delegate, &task->base.menu,
                                       &task->base.menu_handle);
    }
    if (button & wuss_BUTTON_ADJUST)
    {
      /* cycle line -> quad -> cubic -> quartic -> quintic -> line */
      task->npoints++;
      if (task->npoints > CURVING_MAXCONTROLPTS)
        task->npoints = CURVING_MINCONTROLPTS;
      wuss_window_invalidate_visible(window);
      break;
    }
    if (button & wuss_BUTTON_SELECT)
      task->dragging = curving_hit(task, x, y);
    break;

  case wuss_MOUSE_MOVE:
    if (task->dragging < 0)
      break;
    task->points[task->dragging].x = x;
    task->points[task->dragging].y = y;
    wuss_window_invalidate_visible(window);
    break;

  case wuss_MOUSE_UP:
    task->dragging = -1;
    break;
  }

  /* a grab over a blob, and while one is dragged */
  wuss_window_set_pointer(window, task->dragging >= 0 ||
                                  curving_hit(task, x, y) >= 0
                                  ? wuss_POINTER_SHAPE_GRAB
                                  : wuss_POINTER_SHAPE_ARROW);

  return result_OK;
}

static result_t curving_scroll(curving_task_t *task,
                               int             delta,
                               wuss_window_t  *window)
{
  task->nsegments += delta;
  task->nsegments  = CLAMP(task->nsegments, CURVING_SEGMENTS_MIN, CURVING_SEGMENTS_MAX);

  wuss_window_invalidate_visible(window);

  return result_OK;
}

/* Left/Right step the curve type back/forward; Up/Down add/remove a
 * segment, as the wheel does. Anything else is passed back unclaimed. */
static result_t curving_key(curving_task_t *task,
                            wuss_window_t  *window,
                            int             code)
{
  switch (code)
  {
  case wuss_KEY_UP:   return curving_scroll(task, +1, window);
  case wuss_KEY_DOWN: return curving_scroll(task, -1, window);

  case wuss_KEY_LEFT:
    task->npoints = (task->npoints - CURVING_MINCONTROLPTS + CURVING_NKINDS - 1) %
                    CURVING_NKINDS + CURVING_MINCONTROLPTS;
    break;

  case wuss_KEY_RIGHT:
    task->npoints = (task->npoints - CURVING_MINCONTROLPTS + 1) %
                    CURVING_NKINDS + CURVING_MINCONTROLPTS;
    break;

  default:
    return result_WUSS_KEY_UNCLAIMED;
  }

  curving_menu_update(task);
  wuss_window_invalidate_visible(window);

  return result_OK;
}

static result_t curving_menu_select(curving_task_t     *task,
                                    const wuss_event_t *event)
{
  if (wuss_menu_select_is(event, &task->base.menu, CURVING_MENU_HULL))
  {
    task->hull = !task->hull;
    curving_menu_update(task);
    wuss_window_invalidate_visible(task->base.window);
    return result_OK;
  }

  if (wuss_menu_select_is(event, &task->base.menu, CURVING_MENU_RANDOMISE))
  {
    curving_randomise(task);
    wuss_window_invalidate_visible(task->base.window);
    return result_OK;
  }

  if (wuss_menu_select_is(event, &task->base.menu, CURVING_MENU_RESET))
  {
    curving_reset_points(task);
    wuss_window_invalidate_visible(task->base.window);
    return result_OK;
  }

  if (event->data.menu_select.menu == &task->type_menu)
  {
    task->npoints = CURVING_MINCONTROLPTS + event->data.menu_select.index;
    curving_menu_update(task);
    wuss_window_invalidate_visible(task->base.window);
    return result_OK;
  }

  if (event->data.menu_select.menu == &task->width_menu)
  {
    task->width = curving_widths[event->data.menu_select.index];
    curving_menu_update(task);
    wuss_window_invalidate_visible(task->base.window);
    return result_OK;
  }

  if (wuss_colourlist_selected(&task->colours, task->base.wuss, event))
    wuss_window_invalidate_visible(task->base.window);

  return result_OK;
}

static result_t curving_handle(wuss_window_t      *window,
                               const wuss_event_t *event,
                               void               *task_data)
{
  curving_task_t *task;

  task = task_data;

  switch (event->kind)
  {
  case wuss_EVENT_REDRAW:
    return curving_redraw(event, task);

  case wuss_EVENT_MOUSE:
    return curving_mouse(task, event->data.mouse.action,
                       event->data.mouse.point.x, event->data.mouse.point.y,
                       event->data.mouse.button, window);

  case wuss_EVENT_SCROLL:
    return curving_scroll(task, event->data.scroll.delta, window);

  case wuss_EVENT_KEY:
  {
    result_t rc;

    if (!task_key_is_plain(task->base.delegate, &task->base.menu, event, &rc))
      return rc;

    return curving_key(task, window, event->data.key.code);
  }

  case wuss_EVENT_PRE_SUBMENU_OPEN:
  {
    result_t rc;

    /* Colours > Background: the shared colourmenu, set up per open */
    if (wuss_colourlist_pre_open(&task->colours, task->base.wuss, event, &rc))
      return rc;

    return result_OK;
  }

  case wuss_EVENT_MENU_SELECT:
    return curving_menu_select(task, event);

  default:
    return result_OK;
  }
}

result_t curving_app_create(wuss_t *wuss)
{
  static const taskapp_desc_t desc =
  {
    .name          = "Curving",
    .purpose       = "Draggable Bezier curve",
    .instance_size = sizeof(curving_task_t),
    .window_size   = { 220, 160 },
    .init          = (taskapp_init_fn_t) curving_init,
    .handle        = curving_handle,
    .save_name     = "curving.png"
  };

  return taskapp_install(wuss, &desc);
}

#endif /* WUSS_APP */
