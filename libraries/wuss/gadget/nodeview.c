/* wuss/gadget/nodeview.c -- a node graph editor on a caller's window */

#ifdef FORTIFY
#include "fortify/fortify.h"
#endif

#include <stdio.h>

#include "base/result.h"
#include "base/utils.h"
#include "datastruct/nodegraph.h"
#include "framebuf/bmfont.h"
#include "framebuf/colour.h"
#include "framebuf/screen.h"
#include "geom/box.h"
#include "geom/point.h"
#include "geom/size.h"

#include "wuss/window.h"

#include "wuss/gadget/nodeview.h"

#include "../core/types.h"
#include "../core/palette.h"
#include "../font/font.h"

/* ----------------------------------------------------------------------- */

#define NODEVIEW_NODE_W   112 /* node box width */
#define NODEVIEW_RADIUS   7   /* node box corner radius: 6 rasterises as a
                                 45-degree chamfer, so looks squared off */
#define NODEVIEW_PORT     8   /* port disc diameter */
#define NODEVIEW_OVERHANG (NODEVIEW_PORT / 2 + 1) /* port reach past the box */
#define NODEVIEW_PITCH    20  /* vertical spacing of input ports if no font */
#define NODEVIEW_PAD      6   /* space round the title and the ports */
#define NODEVIEW_SLOP     2   /* extra pixels round a port that still hit */
#define NODEVIEW_MAX_LINES 8  /* most lines of settings a node shows */
#define NODEVIEW_TEXT     32  /* bytes in a settings label or value */
#define NODEVIEW_GRID     16  /* spacing of the background's grid */
#define NODEVIEW_LEGEND_GAP 8 /* from the window's corner to the legend */
#define NODEVIEW_SAMPLE   20  /* length of link drawn beside a legend's name */
#define NODEVIEW_DOC_W    1024
#define NODEVIEW_DOC_H    768

typedef enum nodeview_drag
{
  NODEVIEW_DRAG_NONE,
  NODEVIEW_DRAG_MOVE, /* moving 'node' */
  NODEVIEW_DRAG_LINK  /* dragging a link out of 'node' */
}
nodeview_drag_t;

struct wuss_nodeview
{
  alloc_t                      alloc;
  wuss_window_t               *window;
  nodegraph_t                 *graph;
  wuss_nodeview_activate_fn_t *activate;
  wuss_nodeview_changed_fn_t  *changed;
  void                        *opaque;
  const colour_t              *type_colours; /* borrowed, or NULL */
  wuss_nodeview_describe_fn_t *describe; /* or NULL */
  nodegraph_node_t             selected;
  nodeview_drag_t              drag;
  nodegraph_node_t             drag_node;
  point_t                      drag_point; /* MOVE: grab offset; LINK: end */
  int                          ntype_colours;
  const char *const           *legend; /* type names, borrowed, or NULL */
  int                          nlegend;
  int                          snap; /* nodes move from line to line of the
                                      * grid */
};

/* ----------------------------------------------------------------------- */

static int nodeview_line_h(const wuss_nodeview_t *nv)
{
  return wuss__fontset_height(&nv->window->task->wuss->fonts,
                              wuss_FONT_SLOT_REGULAR);
}

/* Keep a node's x or y in 0..max and, if snapping, on the nearest grid line. */
static int nodeview_snap(const wuss_nodeview_t *nv, int pos, int max)
{
  if (nv->snap)
  {
    pos = FLOOR_DIV(pos + NODEVIEW_GRID / 2, NODEVIEW_GRID) * NODEVIEW_GRID;
    max = max / NODEVIEW_GRID * NODEVIEW_GRID;
  }
  return CLAMP(pos, 0, max);
}

/* Vertical spacing of input ports: a line, so that input i is level with line
 * i of the body, which can name it. */
static int nodeview_pitch(const wuss_nodeview_t *nv)
{
  int line_h;

  line_h = nodeview_line_h(nv);
  return line_h > 0 ? line_h : NODEVIEW_PITCH;
}

static int nodeview_title_h(const wuss_nodeview_t *nv)
{
  return nodeview_line_h(nv) + NODEVIEW_PAD;
}

/* Fill line of n's settings; 0 if it has no such line. */
static int nodeview_describe(const wuss_nodeview_t *nv,
                             nodegraph_node_t       n,
                             int                    line,
                             char                   label[NODEVIEW_TEXT],
                             char                   value[NODEVIEW_TEXT])
{
  if (nv->describe == NULL || line >= NODEVIEW_MAX_LINES)
    return 0;
  return nv->describe((wuss_nodeview_t *) nv, n, line, label, value,
                      NODEVIEW_TEXT, nv->opaque);
}

/* Lines of settings n shows. */
static int nodeview_nlines(const wuss_nodeview_t *nv, nodegraph_node_t n)
{
  char label[NODEVIEW_TEXT];
  char value[NODEVIEW_TEXT];
  int  nlines;

  nlines = 0;
  while (nodeview_describe(nv, n, nlines, label, value))
    nlines++;
  return nlines;
}

/* Node's box in document coordinates. */
static box_t nodeview_node_box(const wuss_nodeview_t *nv, nodegraph_node_t n)
{
  const nodegraph_class_t *cls;
  int                      x, y;
  int                      body_h;

  cls = nodegraph_class(nv->graph, n);
  (void) nodegraph_get_pos(nv->graph, n, &x, &y);
  body_h = nodeview_nlines(nv, n) * nodeview_line_h(nv);
  body_h = MAX(body_h, MAX(cls->ninputs, 1) * nodeview_pitch(nv));
  return (box_t) BOX_POS_SIZE(x, y, NODEVIEW_NODE_W,
                              nodeview_title_h(nv) + body_h +
                              NODEVIEW_PAD * 2);
}

/* Centre of input port i, level with line i of the body, or of the output
 * port, level with the first line, when i is -1. */
static point_t nodeview_port(const wuss_nodeview_t *nv,
                             nodegraph_node_t       n,
                             int                    i)
{
  int x, y;
  int pitch;

  (void) nodegraph_get_pos(nv->graph, n, &x, &y);
  pitch = nodeview_pitch(nv);
  y    += nodeview_title_h(nv) + NODEVIEW_PAD + pitch / 2;
  if (i < 0)
    return POINT(x + NODEVIEW_NODE_W, y);
  return POINT(x, y + i * pitch);
}

static int nodeview_near(point_t port, point_t p)
{
  int r;

  r = NODEVIEW_PORT / 2 + NODEVIEW_SLOP;
  return p.x >= port.x - r && p.x < port.x + r &&
         p.y >= port.y - r && p.y < port.y + r;
}

/* Find what lies under p, topmost (latest drawn) first. Sets *port to the
 * input index, -1 for the output port or -2 for the body. */
static nodegraph_node_t nodeview_hit(const wuss_nodeview_t *nv,
                                     point_t                p,
                                     int                   *port)
{
  const nodegraph_class_t *cls;
  nodegraph_node_t         n, hit;
  box_t                    box;
  int                      i;

  hit   = nodegraph_NONE;
  *port = -2;
  for (n = nodegraph_next(nv->graph, nodegraph_NONE); n != nodegraph_NONE;
       n = nodegraph_next(nv->graph, n))
  {
    cls = nodegraph_class(nv->graph, n);
    if (cls->output_type != nodegraph_NO_OUTPUT &&
        nodeview_near(nodeview_port(nv, n, -1), p))
    {
      hit   = n;
      *port = -1;
      continue;
    }
    for (i = 0; i < cls->ninputs; i++)
      if (nodeview_near(nodeview_port(nv, n, i), p))
        break;
    if (i < cls->ninputs)
    {
      hit   = n;
      *port = i;
      continue;
    }
    box = nodeview_node_box(nv, n);
    if (box_contains_point(&box, p.x, p.y))
    {
      hit   = n;
      *port = -2;
    }
  }
  return hit;
}

/* Repaint the whole visible area, for changes not worth tracking. */
static void nodeview_invalidate(wuss_nodeview_t *nv)
{
  wuss_window_invalidate_visible(nv->window);
}

/* Repaint the straight link from a to b.
 * ponytail: a long diagonal link dirties its whole bounding box; split it
 * into bands if that proves too much */
static void nodeview_invalidate_line(wuss_nodeview_t *nv,
                                     point_t          a,
                                     point_t          b)
{
  box_t box = BOX_INIT;

  box_extend(&box, a.x, a.y);
  box_extend(&box, b.x, b.y);
  box_grow(&box, 1);
  wuss_window_invalidate(nv->window, &box);
}

/* Repaint node n with its ports, and every link into or out of it when
 * links is set. */
static void nodeview_invalidate_node(wuss_nodeview_t *nv,
                                     nodegraph_node_t n,
                                     int              links)
{
  const nodegraph_class_t *cls;
  box_t                    box;
  nodegraph_node_t         m, src;
  int                      i;

  if (nodegraph_class(nv->graph, n) == NULL)
    return;

  box = nodeview_node_box(nv, n);
  box_grow(&box, NODEVIEW_OVERHANG);
  wuss_window_invalidate(nv->window, &box);

  if (!links)
    return;

  for (m = nodegraph_next(nv->graph, nodegraph_NONE); m != nodegraph_NONE;
       m = nodegraph_next(nv->graph, m))
  {
    cls = nodegraph_class(nv->graph, m);
    for (i = 0; i < cls->ninputs; i++)
    {
      src = nodegraph_source(nv->graph, m, i);
      if (src != nodegraph_NONE && (src == n || m == n))
        nodeview_invalidate_line(nv, nodeview_port(nv, src, -1),
                                 nodeview_port(nv, m, i));
    }
  }
}

/* The colour of ports and links of port type, else fallback. */
static colour_t nodeview_type_colour(const wuss_nodeview_t *nv,
                                     int                    type,
                                     colour_t               fallback)
{
  if (type < 0 || type >= nv->ntype_colours)
    return fallback;
  return nv->type_colours[type];
}

/* ----------------------------------------------------------------------- */

static void nodeview_draw_port(screen_t *scr,
                               point_t   origin,
                               point_t   c,
                               colour_t  colour)
{
  screen_fill_circle(scr, origin.x + c.x, origin.y + c.y, NODEVIEW_PORT / 2,
                     colour);
}

/* Fill the part of the rounded node box that lies within part. */
static void nodeview_fill_part(const screen_t *scr,
                               const box_t    *box,
                               const box_t    *part,
                               colour_t        colour)
{
  screen_t clipped;

  clipped = *scr;
  if (box_intersection(&scr->clip, part, &clipped.clip))
    return;
  screen_fill_rounded_rect(&clipped, box->x0, box->y0,
                           SIZE2D(box->x1 - box->x0, box->y1 - box->y0),
                           NODEVIEW_RADIUS, colour);
}

static void nodeview_draw_node(wuss_nodeview_t    *nv,
                               const wuss_event_t *event,
                               point_t             origin,
                               nodegraph_node_t    n)
{
  wuss_t                  *wuss;
  screen_t                *scr;
  const nodegraph_class_t *cls;
  bmfont_t                *font;
  bmfont_t                *bold;
  int                      title_ascent;
  box_t                    box, reach, title, body, clip;
  screen_t                 clipped;
  colour_t                 fg, body_bg, title_bg;
  point_t                  pos;
  int                      ascent, i;
  char                     number[12];
  int                      line_h;
  char                     label[NODEVIEW_TEXT];
  char                     value[NODEVIEW_TEXT];
  int                      value_x;

  wuss    = nv->window->task->wuss;
  scr     = event->data.redraw.scr;
  cls     = nodegraph_class(nv->graph, n);
  font    = wuss->fonts.fonts[wuss_FONT_SLOT_REGULAR];
  fg      = wuss->palette[wuss->button.fg];
  body_bg = wuss->palette[wuss->button.bg];
  ascent  = 0;

  box = nodeview_node_box(nv, n);
  box_translated(&box, origin.x, origin.y, &box);
  /* a clip holding only part of a port, which overhangs the box, must still
   * draw it */
  reach = box_grown(&box, NODEVIEW_OVERHANG);
  if (box_intersection(&scr->clip, &reach, &clip))
    return;

  title_bg = n == nv->selected ? wuss->palette[wuss->accent]
                               : wuss->palette[wuss->button.pressed];
  title    = box;
  title.y1 = box.y0 + nodeview_title_h(nv);
  body     = box;
  body.y0  = title.y1;
  nodeview_fill_part(scr, &box, &title, title_bg);
  nodeview_fill_part(scr, &box, &body, body_bg);
  screen_draw_rounded_rect(scr, box.x0, box.y0,
                           SIZE2D(box.x1 - box.x0, box.y1 - box.y0),
                           NODEVIEW_RADIUS, wuss->palette[wuss->bevel.dark]);

  if (font != NULL)
    bmfont_get_info(font, NULL, NULL, &ascent, NULL);

  if (font != NULL && !box_intersection(&scr->clip, &title, &clip))
  {
    clipped      = *scr;
    clipped.clip = clip;

    /* the title bar is bold */
    bold = wuss__bold_font(wuss);
    bmfont_get_info(bold, NULL, NULL, &title_ascent, NULL);
    pos.x = title.x0 + NODEVIEW_PAD;
    pos.y = title.y0 + NODEVIEW_PAD / 2 + title_ascent;
    (void) wuss__text_draw_str(wuss, bold, &clipped, cls->name, fg,
                               wuss__text_ground(wuss, title_bg), &pos,
                               NULL);

    /* the handle, never reused, numbers the node at the title's right */
    snprintf(number, sizeof(number), "%d", n + 1);
    pos.x = title.x1 - NODEVIEW_PAD - wuss__text_width(bold, number);
    (void) wuss__text_draw_str(wuss, bold, &clipped, number, fg,
                               wuss__text_ground(wuss, title_bg), &pos,
                               NULL);
  }

  /* settings: values at the right, labels at the left clipped short of
   * them, both clear of the ports */
  if (font != NULL && !box_intersection(&scr->clip, &body, &clip))
  {
    line_h = nodeview_line_h(nv);
    for (i = 0; nodeview_describe(nv, n, i, label, value); i++)
    {
      pos.y = body.y0 + NODEVIEW_PAD + i * line_h + ascent;

      clipped      = *scr;
      clipped.clip = clip;
      value_x      = body.x1 - NODEVIEW_PAD - NODEVIEW_PORT / 2 -
                     wuss__text_width(font, value);
      pos.x        = value_x;
      (void) wuss__text_draw_str(wuss, font, &clipped, value, fg,
                                 wuss__text_ground(wuss, body_bg), &pos,
                                 NULL);

      clipped.clip.x1 = MIN(clip.x1, value_x - NODEVIEW_PAD);
      if (box_is_empty(&clipped.clip))
        continue;
      pos.x = body.x0 + NODEVIEW_PAD + NODEVIEW_PORT / 2;
      (void) wuss__text_draw_str(wuss, font, &clipped, label, fg,
                                 wuss__text_ground(wuss, body_bg), &pos,
                                 NULL);
    }
  }

  for (i = 0; i < cls->ninputs; i++)
    nodeview_draw_port(scr, origin, nodeview_port(nv, n, i),
                       nodeview_type_colour(nv, cls->input_types[i], fg));
  if (cls->output_type != nodegraph_NO_OUTPUT)
    nodeview_draw_port(scr, origin, nodeview_port(nv, n, -1),
                       nodeview_type_colour(nv, cls->output_type, fg));
}

static void nodeview_draw_line(screen_t *scr,
                               point_t   origin,
                               point_t   a,
                               point_t   b,
                               colour_t  colour)
{
  screen_draw_line(scr, a.x + origin.x, a.y + origin.y, b.x + origin.x,
                   b.y + origin.y, colour);
}

/* Draw the grid's lines: only those in the area being redrawn, and matching
 * their colour to the screen only once. */
static void nodeview_draw_grid(const wuss_t *wuss,
                               screen_t     *scr,
                               const box_t  *area,
                               point_t       origin)
{
  box_t          clip;
  pixelfmt_any_t pxl;
  int            x, y;

  if (screen_get_clip(scr, &clip) || box_intersection(&clip, area, &clip))
    return;

  pxl = screen_colour_to_pixel(scr, wuss->palette[wuss->bevel.light]);

  x = origin.x + FLOOR_DIV(clip.x0 - origin.x + NODEVIEW_GRID - 1,
                           NODEVIEW_GRID) * NODEVIEW_GRID;
  for (; x < clip.x1; x += NODEVIEW_GRID)
    screen_fill_rect_value(scr, x, clip.y0, SIZE2D(1, clip.y1 - clip.y0),
                           pxl);

  y = origin.y + FLOOR_DIV(clip.y0 - origin.y + NODEVIEW_GRID - 1,
                           NODEVIEW_GRID) * NODEVIEW_GRID;
  for (; y < clip.y1; y += NODEVIEW_GRID)
    screen_fill_rect_value(scr, clip.x0, y, SIZE2D(clip.x1 - clip.x0, 1),
                           pxl);
}

/* Draw the legend, a box naming each port type beside a sample of its link,
 * at the window's bottom left whatever the scroll. Clicks go through it. */
static void nodeview_draw_legend(wuss_nodeview_t    *nv,
                                 const wuss_event_t *event)
{
  wuss_t   *wuss;
  screen_t *scr;
  bmfont_t *font;
  int       line_h;
  int       width;
  int       i;
  size2d_t  size;
  box_t     box;
  box_t     clip;
  colour_t  fg, bg;
  int       ascent;
  point_t   a, b;
  colour_t  colour;
  point_t   pos;

  wuss = nv->window->task->wuss;
  scr  = event->data.redraw.scr;
  font = wuss->fonts.fonts[wuss_FONT_SLOT_REGULAR];
  if (nv->nlegend == 0 || font == NULL)
  {
    wuss_window_set_overlay(nv->window, SIZE2D(0, 0));
    return;
  }

  line_h = nodeview_line_h(nv);
  width  = 0;
  for (i = 0; i < nv->nlegend; i++)
    width = MAX(width, wuss__text_width(font, nv->legend[i]));
  size.w = NODEVIEW_PAD * 3 + NODEVIEW_SAMPLE + width;
  size.h = NODEVIEW_PAD * 2 + nv->nlegend * line_h;

  /* measured afresh each time, so a change of font needs no notice */
  wuss_window_set_overlay(nv->window, SIZE2D(size.w + NODEVIEW_LEGEND_GAP,
                                             size.h + NODEVIEW_LEGEND_GAP));

  box = (box_t) BOX_POS_SIZE(event->data.redraw.bounds->x0 +
                             NODEVIEW_LEGEND_GAP,
                             event->data.redraw.bounds->y1 -
                             NODEVIEW_LEGEND_GAP - size.h, size.w, size.h);
  if (box_intersection(&scr->clip, &box, &clip))
    return;

  fg = wuss->palette[wuss->button.fg];
  bg = wuss->palette[wuss->button.bg];
  screen_fill_rounded_rect(scr, box.x0, box.y0, size, NODEVIEW_RADIUS, bg);
  screen_draw_rounded_rect(scr, box.x0, box.y0, size, NODEVIEW_RADIUS,
                           wuss->palette[wuss->bevel.dark]);

  bmfont_get_info(font, NULL, NULL, &ascent, NULL);
  for (i = 0; i < nv->nlegend; i++)
  {
    a      = POINT(box.x0 + NODEVIEW_PAD + NODEVIEW_PORT / 2,
                   box.y0 + NODEVIEW_PAD + i * line_h + line_h / 2);
    b      = POINT(a.x + NODEVIEW_SAMPLE - NODEVIEW_PORT, a.y);
    colour = nodeview_type_colour(nv, i, fg);
    nodeview_draw_line(scr, POINT(0, 0), a, b, colour);
    nodeview_draw_port(scr, POINT(0, 0), a, colour);
    nodeview_draw_port(scr, POINT(0, 0), b, colour);

    pos.x = box.x0 + NODEVIEW_PAD * 2 + NODEVIEW_SAMPLE;
    pos.y = box.y0 + NODEVIEW_PAD + i * line_h + ascent;
    (void) wuss__text_draw_str(wuss, font, scr, nv->legend[i], fg,
                               wuss__text_ground(wuss, bg), &pos, NULL);
  }
}

static void nodeview_redraw(wuss_nodeview_t *nv, const wuss_event_t *event)
{
  wuss_t                  *wuss;
  screen_t                *scr;
  const nodegraph_class_t *cls;
  point_t                  origin;
  colour_t                 fg;
  nodegraph_node_t         n, src;
  int                      i;

  wuss   = nv->window->task->wuss;
  scr    = event->data.redraw.scr;
  origin = POINT(event->data.redraw.bounds->x0 - event->data.redraw.scroll.x,
                 event->data.redraw.bounds->y0 - event->data.redraw.scroll.y);
  fg     = wuss->palette[wuss->button.fg];

  wuss__fill_window_body(wuss, scr, event->data.redraw.content, origin);
  nodeview_draw_grid(wuss, scr, event->data.redraw.content, origin);

  /* links under the nodes */
  for (n = nodegraph_next(nv->graph, nodegraph_NONE); n != nodegraph_NONE;
       n = nodegraph_next(nv->graph, n))
  {
    cls = nodegraph_class(nv->graph, n);
    for (i = 0; i < cls->ninputs; i++)
    {
      src = nodegraph_source(nv->graph, n, i);
      if (src != nodegraph_NONE)
        nodeview_draw_line(scr, origin, nodeview_port(nv, src, -1),
                           nodeview_port(nv, n, i),
                           nodeview_type_colour(nv, cls->input_types[i],
                                                fg));
    }
  }

  for (n = nodegraph_next(nv->graph, nodegraph_NONE); n != nodegraph_NONE;
       n = nodegraph_next(nv->graph, n))
    nodeview_draw_node(nv, event, origin, n);

  if (nv->drag == NODEVIEW_DRAG_LINK)
    nodeview_draw_line(scr, origin, nodeview_port(nv, nv->drag_node, -1),
                       nv->drag_point, wuss->palette[wuss->accent]);

  nodeview_draw_legend(nv, event);
}

/* ----------------------------------------------------------------------- */

static result_t nodeview_changed(wuss_nodeview_t *nv)
{
  if (nv->changed == NULL)
    return result_OK;

  return nv->changed(nv, nv->opaque);
}

/* Start a drag, or end it with NODEVIEW_DRAG_NONE. The pointer is a grab
 * throughout, and otherwise over what a SELECT at p would drag. */
static void nodeview_set_drag(wuss_nodeview_t *nv,
                              nodeview_drag_t  drag,
                              point_t          p)
{
  nodegraph_node_t n;
  int              port;
  int              grab;

  nv->drag = drag;

  grab = drag != NODEVIEW_DRAG_NONE;
  if (!grab)
  {
    n    = nodeview_hit(nv, p, &port);
    grab = n != nodegraph_NONE &&
           (port < 0 || nodegraph_source(nv->graph, n, port) !=
                        nodegraph_NONE);
  }

  wuss_window_set_pointer(nv->window, grab ? wuss_POINTER_SHAPE_GRAB
                                           : wuss_POINTER_SHAPE_ARROW);
}

static int nodeview_down(wuss_nodeview_t *nv,
                         point_t          p,
                         wuss_button_t    button,
                         result_t        *out_result)
{
  nodegraph_node_t n, src;
  int              port, x, y;

  if (!(button & wuss_BUTTON_SELECT))
    return 0;

  n = nodeview_hit(nv, p, &port);
  if (n == nodegraph_NONE)
  {
    wuss_nodeview_select(nv, nodegraph_NONE);
    return 1;
  }

  if (port == -1)
  {
    nodeview_set_drag(nv, NODEVIEW_DRAG_LINK, p);
    nv->drag_node  = n;
    nv->drag_point = p;
  }
  else if (port >= 0)
  {
    /* lift the link off this input, to drop elsewhere */
    src = nodegraph_source(nv->graph, n, port);
    if (src == nodegraph_NONE)
      return 1;
    nodeview_invalidate_line(nv, nodeview_port(nv, src, -1),
                             nodeview_port(nv, n, port));
    (void) nodegraph_unlink(nv->graph, n, port);
    *out_result = nodeview_changed(nv);
    nodeview_set_drag(nv, NODEVIEW_DRAG_LINK, p);
    nv->drag_node  = src;
    nv->drag_point = p;
    nodeview_invalidate_line(nv, nodeview_port(nv, src, -1), p);
  }
  else
  {
    wuss_nodeview_select(nv, n);
    if (button & wuss_BUTTON_DOUBLE)
    {
      nodeview_set_drag(nv, NODEVIEW_DRAG_NONE, p);
      if (nv->activate)
        *out_result = nv->activate(nv, n, nv->opaque);
      return 1;
    }
    (void) nodegraph_get_pos(nv->graph, n, &x, &y);
    nodeview_set_drag(nv, NODEVIEW_DRAG_MOVE, p);
    nv->drag_node  = n;
    nv->drag_point = POINT(p.x - x, p.y - y);
  }
  return 1;
}

static int nodeview_move(wuss_nodeview_t *nv, point_t p)
{
  point_t out;

  switch (nv->drag)
  {
  case NODEVIEW_DRAG_MOVE:
    nodeview_invalidate_node(nv, nv->drag_node, 1);
    (void) nodegraph_set_pos(nv->graph, nv->drag_node,
                             nodeview_snap(nv, p.x - nv->drag_point.x,
                                           NODEVIEW_DOC_W - NODEVIEW_NODE_W),
                             nodeview_snap(nv, p.y - nv->drag_point.y,
                                           NODEVIEW_DOC_H - NODEVIEW_PITCH));
    nodeview_invalidate_node(nv, nv->drag_node, 1);
    break;

  case NODEVIEW_DRAG_LINK:
    out = nodeview_port(nv, nv->drag_node, -1);
    nodeview_invalidate_line(nv, out, nv->drag_point);
    nv->drag_point = p;
    nodeview_invalidate_line(nv, out, nv->drag_point);
    break;

  default:
    nodeview_set_drag(nv, NODEVIEW_DRAG_NONE, p);
    return 0;
  }
  return 1;
}

static int nodeview_up(wuss_nodeview_t *nv, point_t p, result_t *out_result)
{
  nodegraph_node_t n;
  int              port;
  nodegraph_node_t old;

  if (nv->drag == NODEVIEW_DRAG_NONE)
    return 0;

  if (nv->drag == NODEVIEW_DRAG_LINK)
  {
    nodeview_invalidate_line(nv, nodeview_port(nv, nv->drag_node, -1),
                             nv->drag_point);
    /* a refused link (wrong type, a cycle) is simply not made; a made one
     * replaces any link already into that input */
    n   = nodeview_hit(nv, p, &port);
    old = (n != nodegraph_NONE && port >= 0)
        ? nodegraph_source(nv->graph, n, port) : nodegraph_NONE;
    if (n != nodegraph_NONE && port >= 0 &&
        nodegraph_link(nv->graph, nv->drag_node, n, port) == result_OK)
    {
      if (old != nodegraph_NONE)
        nodeview_invalidate_line(nv, nodeview_port(nv, old, -1),
                                 nodeview_port(nv, n, port));
      nodeview_invalidate_line(nv, nodeview_port(nv, nv->drag_node, -1),
                               nodeview_port(nv, n, port));
      *out_result = nodeview_changed(nv);
    }
  }
  nodeview_set_drag(nv, NODEVIEW_DRAG_NONE, p);
  return 1;
}

/* ----------------------------------------------------------------------- */

#define NODEVIEW_TIDY_MARGIN 16 /* from the document's top-left */
#define NODEVIEW_TIDY_COL    40 /* between columns */
#define NODEVIEW_TIDY_ROW    12 /* between nodes in a column */

/* Index of n in nodes[0..count-1], or -1 if absent (as is nodegraph_NONE). */
static int nodeview_index(const nodegraph_node_t *nodes,
                          int                     count,
                          nodegraph_node_t        n)
{
  int i;

  for (i = 0; i < count; i++)
    if (nodes[i] == n)
      return i;
  return -1;
}

/* Rank each node by its longest path to a node that feeds nothing: that is
 * its column counting leftwards from the right. Return the highest rank. */
static int nodeview_rank(const wuss_nodeview_t  *nv,
                         const nodegraph_node_t *nodes,
                         int                     count,
                         int                    *rank)
{
  int changed;
  int i, k, j;
  int top;

  for (i = 0; i < count; i++)
    rank[i] = 0;

  /* the graph is a DAG, so this settles in at most count passes */
  do
  {
    changed = 0;
    for (i = 0; i < count; i++)
      for (k = 0; k < nodegraph_class(nv->graph, nodes[i])->ninputs; k++)
      {
        j = nodeview_index(nodes, count,
                           nodegraph_source(nv->graph, nodes[i], k));
        if (j >= 0 && rank[j] < rank[i] + 1)
        {
          rank[j] = rank[i] + 1;
          changed = 1;
        }
      }
  }
  while (changed);

  top = 0;
  for (i = 0; i < count; i++)
    top = MAX(top, rank[i]);
  return top;
}

/* The top y at which nodes[i] would line its output up with the mean of the
 * input ports it feeds, which are already placed; its own y if it feeds
 * none. */
static int nodeview_wanted_y(const wuss_nodeview_t  *nv,
                             const nodegraph_node_t *nodes,
                             int                     count,
                             int                     i)
{
  int sum;
  int nlinks;
  int j, k;
  int x, y;

  sum    = 0;
  nlinks = 0;
  for (j = 0; j < count; j++)
    for (k = 0; k < nodegraph_class(nv->graph, nodes[j])->ninputs; k++)
      if (nodegraph_source(nv->graph, nodes[j], k) == nodes[i])
      {
        sum += nodeview_port(nv, nodes[j], k).y;
        nlinks++;
      }

  if (nlinks == 0)
  {
    (void) nodegraph_get_pos(nv->graph, nodes[i], &x, &y);
    return y;
  }
  return sum / nlinks - (nodeview_port(nv, nodes[i], -1).y -
                         nodeview_node_box(nv, nodes[i]).y0);
}

result_t wuss_nodeview_tidy(wuss_nodeview_t *nv)
{
  int               count;
  nodegraph_node_t  n;
  int              *block;
  nodegraph_node_t *nodes;
  int              *rank;
  int              *wanted;
  int              *column;
  int               top;
  int               r;
  int               m;
  int               i, j;
  int               t;
  int               x, y;
  box_t             box;

  count = 0;
  for (n = nodegraph_next(nv->graph, nodegraph_NONE); n != nodegraph_NONE;
       n = nodegraph_next(nv->graph, n))
    count++;
  if (count == 0)
    return result_OK;

  block = nv->alloc.malloc(sizeof(*block) * 4 * count);
  if (block == NULL)
    return result_OOM;
  nodes  = block;
  rank   = block + count;
  wanted = block + 2 * count;
  column = block + 3 * count;

  i = 0;
  for (n = nodegraph_next(nv->graph, nodegraph_NONE); n != nodegraph_NONE;
       n = nodegraph_next(nv->graph, n))
    nodes[i++] = n;

  top = nodeview_rank(nv, nodes, count, rank);

  /* right to left, so each column lines up on the one it feeds */
  for (r = 0; r <= top; r++)
  {
    m = 0;
    for (i = 0; i < count; i++)
      if (rank[i] == r)
      {
        wanted[i] = nodeview_wanted_y(nv, nodes, count, i);
        /* insertion sort by wanted y */
        for (j = m; j > 0 && wanted[column[j - 1]] > wanted[i]; j--)
          column[j] = column[j - 1];
        column[j] = i;
        m++;
      }

    /* the rightmost column feeds nothing, so stacks from the top in its
     * old order; the others sit where they want, pushed down to clear the
     * node above */
    x = NODEVIEW_TIDY_MARGIN + (top - r) * (NODEVIEW_NODE_W +
                                            NODEVIEW_TIDY_COL);
    y = NODEVIEW_TIDY_MARGIN;
    for (j = 0; j < m; j++)
    {
      i = column[j];
      t = (r == 0) ? y : MAX(wanted[i], y);
      /* inside the document, as a drag keeps it.
       * ponytail: a graph too big for the document piles up at its edge;
       * grow the document to fit if graphs get that big */
      (void) nodegraph_set_pos(nv->graph, nodes[i],
                               nodeview_snap(nv, x, NODEVIEW_DOC_W -
                                                    NODEVIEW_NODE_W),
                               nodeview_snap(nv, t, NODEVIEW_DOC_H -
                                                    NODEVIEW_PITCH));
      box = nodeview_node_box(nv, nodes[i]);
      y   = box.y1 + NODEVIEW_TIDY_ROW;
      if (nv->snap) /* a line, so that snapping cannot close the gap */
        y = DIVIDE_ROUNDING_UP(y, NODEVIEW_GRID) * NODEVIEW_GRID;
    }
  }

  nv->alloc.free(block);
  nodeview_invalidate(nv);
  return result_OK;
}

result_t wuss_nodeview_place(wuss_nodeview_t *nv, nodegraph_node_t node)
{
  int              count;
  nodegraph_node_t n;
  box_t           *boxes;
  box_t            box;
  size2d_t         size;
  point_t          max, wanted, p, best;
  int              i, j, k;
  int              distance, nearest;

  if (nodegraph_class(nv->graph, node) == NULL)
    return result_NOT_FOUND;

  count = 0;
  for (n = nodegraph_next(nv->graph, nodegraph_NONE); n != nodegraph_NONE;
       n = nodegraph_next(nv->graph, n))
    count++;

  boxes = nv->alloc.malloc(sizeof(*boxes) * count);
  if (boxes == NULL)
    return result_OOM;

  /* every other node, with the space to leave round it */
  count = 0;
  for (n = nodegraph_next(nv->graph, nodegraph_NONE); n != nodegraph_NONE;
       n = nodegraph_next(nv->graph, n))
    if (n != node)
    {
      box            = nodeview_node_box(nv, n);
      boxes[count++] = box_grown(&box, NODEVIEW_TIDY_ROW);
    }

  box      = nodeview_node_box(nv, node);
  size     = SIZE2D(box.x1 - box.x0, box.y1 - box.y0);
  max.x    = NODEVIEW_DOC_W - size.w;
  max.y    = NODEVIEW_DOC_H - size.h;
  wanted.x = nodeview_snap(nv, box.x0, max.x);
  wanted.y = nodeview_snap(nv, box.y0, max.y);

  /* on the grid, boxes grown out to its lines (for a node of this size) keep
   * every place tried below on it */
  if (nv->snap)
    for (k = 0; k < count; k++)
    {
      boxes[k].x0 = FLOOR_DIV(boxes[k].x0 - size.w, NODEVIEW_GRID) *
                    NODEVIEW_GRID + size.w;
      boxes[k].y0 = FLOOR_DIV(boxes[k].y0 - size.h, NODEVIEW_GRID) *
                    NODEVIEW_GRID + size.h;
      boxes[k].x1 = FLOOR_DIV(boxes[k].x1 + NODEVIEW_GRID - 1,
                              NODEVIEW_GRID) * NODEVIEW_GRID;
      boxes[k].y1 = FLOOR_DIV(boxes[k].y1 + NODEVIEW_GRID - 1,
                              NODEVIEW_GRID) * NODEVIEW_GRID;
    }

  /* the nearest free place has each of x and y either as wanted (-1) or
   * against some box's near (even) or far (odd) edge, so try all of those */
  best    = wanted; /* if the document is full */
  nearest = -1;
  for (i = -1; i < count * 2; i++)
  {
    p.x = i < 0 ? wanted.x
                : (i & 1) ? boxes[i / 2].x1 : boxes[i / 2].x0 - size.w;
    if (p.x < 0 || p.x > max.x)
      continue;

    for (j = -1; j < count * 2; j++)
    {
      p.y = j < 0 ? wanted.y
                  : (j & 1) ? boxes[j / 2].y1 : boxes[j / 2].y0 - size.h;
      if (p.y < 0 || p.y > max.y)
        continue;

      distance = (p.x - wanted.x) * (p.x - wanted.x) +
                 (p.y - wanted.y) * (p.y - wanted.y);
      if (nearest >= 0 && distance >= nearest)
        continue;

      box = (box_t) BOX_POS_SIZE(p.x, p.y, size.w, size.h);
      for (k = 0; k < count; k++)
        if (box_intersects(&boxes[k], &box))
          break;
      if (k == count)
      {
        best    = p;
        nearest = distance;
      }
    }
  }
  nv->alloc.free(boxes);

  nodeview_invalidate_node(nv, node, 1);
  (void) nodegraph_set_pos(nv->graph, node, best.x, best.y);
  nodeview_invalidate_node(nv, node, 1);
  return result_OK;
}

/* ----------------------------------------------------------------------- */

result_t wuss_nodeview_create(wuss_window_t               *window,
                              nodegraph_t                 *graph,
                              wuss_nodeview_activate_fn_t *activate,
                              wuss_nodeview_changed_fn_t  *changed,
                              void                        *opaque,
                              wuss_nodeview_t            **out)
{
  wuss_t          *wuss;
  wuss_nodeview_t *nv;

  if (out == NULL || window == NULL || graph == NULL)
    return result_NULL_ARG;

  wuss = window->task->wuss;

  nv = wuss->alloc.malloc(sizeof(*nv));
  if (nv == NULL)
    return result_OOM;

  nv->alloc         = wuss->alloc;
  nv->window        = window;
  nv->graph         = graph;
  nv->activate      = activate;
  nv->changed       = changed;
  nv->opaque        = opaque;
  nv->selected      = nodegraph_NONE;
  nv->drag          = NODEVIEW_DRAG_NONE;
  nv->drag_node     = nodegraph_NONE;
  nv->type_colours  = NULL;
  nv->ntype_colours = 0;
  nv->legend        = NULL;
  nv->nlegend       = 0;
  nv->describe      = NULL;
  nv->snap          = 0;

  /* cannot fail: both sizes are positive */
  (void) wuss_window_set_doc(window, SIZE2D(NODEVIEW_DOC_W, NODEVIEW_DOC_H));

  *out = nv;
  return result_OK;
}

void wuss_nodeview_destroy(wuss_nodeview_t *doomed)
{
  if (doomed == NULL)
    return;

  doomed->alloc.free(doomed);
}

int wuss_nodeview_handle_event(wuss_nodeview_t    *nv,
                               const wuss_event_t *event,
                               result_t           *out_result)
{
  *out_result = result_OK;

  switch (event->kind)
  {
  case wuss_EVENT_REDRAW:
    nodeview_redraw(nv, event);
    return 1;

  case wuss_EVENT_MOUSE:
    switch (event->data.mouse.action)
    {
    case wuss_MOUSE_DOWN:
      return nodeview_down(nv, event->data.mouse.point,
                           event->data.mouse.button, out_result);
    case wuss_MOUSE_MOVE:
      return nodeview_move(nv, event->data.mouse.point);
    case wuss_MOUSE_UP:
      return nodeview_up(nv, event->data.mouse.point, out_result);
    }
    return 0;

  default:
    return 0;
  }
}

void wuss_nodeview_refresh(wuss_nodeview_t *nv)
{
  if (nodegraph_class(nv->graph, nv->selected) == NULL)
    nv->selected = nodegraph_NONE;
  if (nodegraph_class(nv->graph, nv->drag_node) == NULL)
    nv->drag = NODEVIEW_DRAG_NONE; /* the next move sets the pointer */
  nodeview_invalidate(nv);
}

nodegraph_node_t wuss_nodeview_get_selected(const wuss_nodeview_t *nv)
{
  return nv->selected;
}

nodegraph_node_t wuss_nodeview_node_at(const wuss_nodeview_t *nv, point_t p)
{
  int port;

  return nodeview_hit(nv, p, &port);
}

void wuss_nodeview_select(wuss_nodeview_t *nv, nodegraph_node_t node)
{
  if (node == nv->selected)
    return;

  nodeview_invalidate_node(nv, nv->selected, 0);
  nv->selected = node;
  nodeview_invalidate_node(nv, node, 0);
}

void wuss_nodeview_set_snap(wuss_nodeview_t *nv, int snap)
{
  nv->snap = snap;
}

void wuss_nodeview_set_type_colours(wuss_nodeview_t *nv,
                                    const colour_t  *colours,
                                    int              ncolours)
{
  nv->type_colours  = colours;
  nv->ntype_colours = colours != NULL ? ncolours : 0;
  nodeview_invalidate(nv);
}

void wuss_nodeview_set_legend(wuss_nodeview_t   *nv,
                              const char *const *names,
                              int                nnames)
{
  nv->legend  = names;
  nv->nlegend = names != NULL ? nnames : 0;
  nodeview_invalidate(nv);
}

void wuss_nodeview_set_describe(wuss_nodeview_t             *nv,
                                wuss_nodeview_describe_fn_t *describe)
{
  nv->describe = describe;
  nodeview_invalidate(nv);
}
