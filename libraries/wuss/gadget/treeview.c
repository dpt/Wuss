/* wuss/gadget/treeview.c -- a collapsible tree of text on a caller's window */

#include <ctype.h>
#include <limits.h>
#include <stddef.h>
#include <string.h>

#ifdef FORTIFY
#include "fortify/fortify.h"
#endif

#include "base/result.h"
#include "base/utils.h"
#include "datastruct/ntree.h"
#include "framebuf/bmfont.h"
#include "framebuf/colour.h"
#include "framebuf/screen.h"
#include "geom/box.h"
#include "geom/point.h"
#include "geom/size.h"
#include "text/bmtext.h"

#include "wuss/window.h"

#include "wuss/gadget/treeview.h"

#include "../core/types.h"
#include "../core/geometry.h"
#include "../core/invalidate.h"
#include "../core/palette.h"
#include "../font/font.h"
#include "../icon.h"

/* ----------------------------------------------------------------------- */

/* space between the tree and the edges of the document */
#define TREEVIEW_MARGIN wuss_STD_GAP

/* labels never wrap narrower than this many line heights, however deep */
#define TREEVIEW_MIN_TEXT_LINES 8

/* smallest expander box that has room for a plus sign */
#define TREEVIEW_MIN_EXPANDER 7

/* The tree is held flattened in pre-order, so a node's descendants are the
 * entries between it and "end". */
typedef struct treeview_node
{
  const char *text;
  int         length;
  int         depth;  /* 0 for the top level */
  int         end;    /* index after the node's last descendant */
  int         last;   /* has no next sibling */
  int         open;   /* children are shown; ignored for leaves */
  int         drawn;  /* value of "open" that the last layout used */
  int         y;      /* document coordinates, set by layout if visible */
  int         nlines; /* label lines, at least 1, set by layout likewise */
  int         width;  /* of the widest label line, set by layout likewise */
}
treeview_node_t;

struct wuss_treeview
{
  alloc_t          alloc;   /* copied hooks; wuss_t not retained */
  wuss_window_t   *window;
  treeview_node_t *nodes;   /* one block: the nodes, then their text */
  int              nnodes;
  int              cell;    /* row height and indent per level */
  int              avail;   /* content width laid out to */
  wuss_colour_t    background;
  wuss_colour_t    highlight;
  int              full_width; /* document is as wide as every node needs,
                                * shown or not */

  wuss_treeview_leaf_fn_t *leaf_fn; /* draws the leaves, or NULL */
  int                      leaf_width;
  void                    *leaf_opaque;
};

/* ----------------------------------------------------------------------- */

static bmfont_t *treeview_font(const wuss_treeview_t *tv)
{
  return tv->window->task->wuss->fonts.fonts[wuss_FONT_SLOT_REGULAR];
}

static int treeview_is_branch(const wuss_treeview_t *tv, int index)
{
  return tv->nodes[index].end > index + 1;
}

/* Index of the visible node after "index", which must itself be visible. */
static int treeview_next(const wuss_treeview_t *tv, int index)
{
  return tv->nodes[index].open ? index + 1 : tv->nodes[index].end;
}

/* Left edge of the node's expander cell. Its label starts a cell later. */
static int treeview_node_x(const wuss_treeview_t *tv,
                           const treeview_node_t *node)
{
  return TREEVIEW_MARGIN + node->depth * tv->cell;
}

static int treeview_min_text_width(const wuss_treeview_t *tv)
{
  return TREEVIEW_MIN_TEXT_LINES * tv->cell;
}

static int treeview_text_width(const wuss_treeview_t *tv,
                               const treeview_node_t *node)
{
  if (tv->full_width)
    return INT_MAX; /* wrapping would vary the extent with the window */

  return MAX(tv->avail - treeview_node_x(tv, node) - tv->cell -
             TREEVIEW_MARGIN,
             treeview_min_text_width(tv));
}

/* Fetch the next wrapped line of the text from "*pos" to "end", and advance
 * "*pos" past it. Lines are found afresh for layout and for each draw, which
 * saves storing them. Returns 0 when there are no more. */
static int treeview_next_line(bmfont_t      *font,
                              const char   **pos,
                              const char    *end,
                              int            width,
                              bmtext_line_t *line)
{
  const char *p;
  const char *eol;

  if (*pos == end)
    return 0;

  p = *pos;
  for (eol = p; eol < end && *eol != '\n' && *eol != '\r'; eol++)
    ;

  line->str = p;
  line->len = 0;
  (void) bmtext_layout(font, p, (int) (eol - p), width, NULL, line, 1);

  /* always make progress, even if not one character fits */
  if (line->len == 0 && p < eol && !isspace((unsigned char) *p))
    line->len = (int) (eol - p);

  for (p += line->len; p < eol && isspace((unsigned char) *p); p++)
    ;
  if (p == eol && p < end)
    p += (end - p >= 2 && p[0] == '\r' && p[1] == '\n') ? 2 : 1;

  *pos = p;
  return 1;
}

/* Set the node's line count and width by wrapping its label, unless the task
 * draws it. */
static void treeview_measure(const wuss_treeview_t *tv, int index)
{
  treeview_node_t *node;
  bmfont_t        *font;
  const char      *pos;
  bmtext_line_t    line;
  int              nlines;
  bmfont_width_t   w;

  node         = &tv->nodes[index];
  node->nlines = 1;
  node->width  = 0;

  if (tv->leaf_fn != NULL && !treeview_is_branch(tv, index))
  {
    node->width = tv->leaf_width;
    return;
  }

  font = treeview_font(tv);
  if (font == NULL)
    return;

  pos    = node->text;
  nlines = 0;
  while (treeview_next_line(font, &pos, node->text + node->length,
                            treeview_text_width(tv, node), &line))
  {
    w = 0;
    wuss__text_measure(font, line.str, line.len, INT_MAX, NULL, &w);
    node->width = MAX(node->width, (int) w);
    nlines++;
  }
  node->nlines = MAX(nlines, 1);
}

/* The desktop colour the tree is drawn on. */
static colour_t treeview_background(const wuss_treeview_t *tv)
{
  const wuss_t *wuss;

  wuss = tv->window->task->wuss;
  return wuss->palette[wuss__resolve_colour(wuss, tv->background)];
}

static int treeview_content_width(const wuss_treeview_t *tv)
{
  box_t content;

  wuss_window_get_content_bounds(tv->window, &content);
  return content.x1 - content.x0;
}

/* Lay the visible nodes out to the window's visible width and set its minimum
 * size to match. Returns the document extent they need. */
static size2d_t treeview_layout(wuss_treeview_t *tv)
{
  wuss_t          *wuss;
  treeview_node_t *node;
  size2d_t         max;
  int              pad, y, widest, shown, i;

  wuss      = tv->window->task->wuss;
  pad       = TREEVIEW_MARGIN;
  tv->cell  = wuss__system_font_height(wuss) + wuss_STD_GAP;
  tv->avail = treeview_content_width(tv);

  y      = pad;
  widest = 0;
  shown  = 0; /* the next visible node */
  for (i = 0; i < tv->nnodes; i++)
  {
    node        = &tv->nodes[i];
    node->drawn = node->open;
    if (i != shown && !tv->full_width)
      continue;

    treeview_measure(tv, i);
    widest = MAX(widest, treeview_node_x(tv, node) + tv->cell +
                         MAX(node->width, treeview_min_text_width(tv)));
    if (i == shown)
    {
      node->y = y;
      y      += node->nlines * tv->cell;
      shown   = treeview_next(tv, i);
    }
  }
  widest += pad;

  wuss_window_get_max_content(tv->window, &max);

  /* cannot fail: both sizes are positive */
  (void) wuss_window_set_min_size(tv->window,
                                  SIZE2D(MIN(widest, max.w),
                                         tv->cell + 2 * pad));

  return SIZE2D(tv->full_width ? widest : MAX(max.w, widest),
                MAX(y, pad + tv->cell) + pad);
}

/* Lay out afresh and redraw everything. */
static void treeview_reflow(wuss_treeview_t *tv)
{
  /* cannot fail: both sizes are positive */
  (void) wuss_window_set_doc(tv->window, treeview_layout(tv));
}

/* Whether rows can be slid over the background. A tiled or dithered one is
 * phased to the document, so sliding would break its pattern. */
static int treeview_can_slide(const wuss_treeview_t *tv)
{
  const wuss_t *wuss;
  colour_t      ground;
  wuss_colour_t highlight;

  wuss   = tv->window->task->wuss;
  ground = wuss__text_ground(wuss, treeview_background(tv));
  if (colour_get_alpha(&ground) == 0)
    return 0;

  highlight = wuss__resolve_colour(wuss, tv->highlight);
  if (highlight == wuss_NO_BACKGROUND)
    return 1;

  ground = wuss__text_ground(wuss, wuss->palette[highlight]);
  return colour_get_alpha(&ground) != 0;
}

/* Lay out after nodes' "open" flags change, and redraw only what differs. The
 * rows above the first changed node stay put, and those after the last one's
 * descendants all move by the same distance, so their pixels are slid. */
static void treeview_update(wuss_treeview_t *tv)
{
  wuss_window_t         *window;
  const treeview_node_t *node;
  int                    first, tail, i;
  int                    old_y, new_y;
  size2d_t               old_doc, doc;
  box_t                  content, changed, area;

  window = tv->window;

  /* a resize whose wuss_EVENT_OPEN is still to come can move every row */
  if (treeview_content_width(tv) != tv->avail)
  {
    treeview_reflow(tv);
    return;
  }

  /* walk the nodes that are on show now, not those that will be */
  first = -1;
  tail  = 0;
  for (i = 0; i < tv->nnodes; i = node->drawn ? i + 1 : node->end)
  {
    node = &tv->nodes[i];
    if (node->open != node->drawn && treeview_is_branch(tv, i))
    {
      if (first < 0)
        first = i;
      tail = MAX(tail, node->end);
    }
  }

  /* "tail" is on show both before and after. Without one, the blank space
   * below the last row moves instead. */
  old_doc = window->doc;
  old_y   = tail < tv->nnodes ? tv->nodes[tail].y : old_doc.h - TREEVIEW_MARGIN;
  doc     = treeview_layout(tv);
  if (first < 0)
    return; /* only hidden nodes changed, if any */
  new_y   = tail < tv->nnodes ? tv->nodes[tail].y : doc.h - TREEVIEW_MARGIN;

  wuss_window_get_content_bounds(window, &content);

  /* slide first: invalidated pixels cannot be slid */
  changed = (box_t) { window->scroll.x, tv->nodes[first].y,
                      window->scroll.x + tv->avail, new_y };
  if (!treeview_can_slide(tv))
  {
    changed.y1 = window->scroll.y + content.y1 - content.y0;
  }
  else if (new_y != old_y)
  {
    area    = content;
    area.y0 = MAX(area.y0, content.y0 - window->scroll.y + MIN(old_y, new_y));
    if (!box_is_empty(&area))
      wuss__slide_content(window, &area, 0, new_y - old_y);
  }
  if (!box_is_empty(&changed))
    wuss_window_invalidate(window, &changed);

  /* not wuss_window_set_doc, which invalidates the whole content */
  window->doc = doc;
  wuss__chrome_repaint_scroll(window, doc.w - old_doc.w, doc.h - old_doc.h);
  wuss_window_set_scroll(window, wuss__scroll_clamp(window, window->scroll));
}

/* ----------------------------------------------------------------------- */

/* Draw the lines joining the node to its neighbours, then its expander.
 * "origin" is the document's origin on screen. */
static void treeview_draw_connector(const wuss_treeview_t *tv,
                                    screen_t              *scr,
                                    int                    index,
                                    point_t                origin)
{
  const wuss_t          *wuss;
  const treeview_node_t *node;
  colour_t               rule, fg;
  int                    x, y, cx, cy, top, bottom, size, half;

  wuss = tv->window->task->wuss;
  node = &tv->nodes[index];
  rule = wuss->palette[wuss->bevel.dark];
  fg   = wuss->palette[wuss->button.fg];
  x    = origin.x + treeview_node_x(tv, node);
  y    = origin.y + node->y;
  cx   = x + tv->cell / 2;
  cy   = y + tv->cell / 2;

  /* up to the row above, unless this is the first row, and down to the next
   * sibling, past any descendants */
  top    = index > 0 ? y : cy;
  bottom = node->last ? cy + 1 : origin.y + tv->nodes[node->end].y;
  screen_fill_rect(scr, cx, top, SIZE2D(1, bottom - top), rule);
  screen_fill_hline(scr, cx, cy, x + tv->cell - wuss_STD_GAP / 2 - cx, rule);

  if (!treeview_is_branch(tv, index))
    return;

  half = MAX(tv->cell / 2, TREEVIEW_MIN_EXPANDER) / 2;
  size = half * 2 + 1;
  screen_fill_square(scr, cx - half, cy - half, size, treeview_background(tv));
  screen_draw_rect(scr, cx - half, cy - half, SIZE2D(size, size), rule);
  screen_fill_hline(scr, cx - half + 2, cy, size - 4, fg);
  if (!node->open)
    screen_fill_rect(scr, cx, cy - half + 2, SIZE2D(1, size - 4), fg);
}

static void treeview_draw_label(wuss_treeview_t *tv,
                                screen_t        *scr,
                                int              index,
                                point_t          origin)
{
  const wuss_t          *wuss;
  const treeview_node_t *node;
  bmfont_t              *font;
  box_t                  box, clip;
  colour_t               bg;
  wuss_colour_t          highlight;
  int                    ascent;
  const char            *pos;
  point_t                baseline;
  bmtext_line_t          line;

  wuss = tv->window->task->wuss;
  node = &tv->nodes[index];
  font = treeview_font(tv);
  if (font == NULL || node->width == 0)
    return;

  /* a little wider than the text, so a highlight does not crop it */
  box = (box_t) BOX_POS_SIZE(origin.x + treeview_node_x(tv, node) + tv->cell -
                             wuss_STD_GAP / 2,
                             origin.y + node->y,
                             node->width + wuss_STD_GAP,
                             node->nlines * tv->cell);
  if (box_intersection(&scr->clip, &box, &clip))
    return;

  bg        = treeview_background(tv);
  highlight = wuss__resolve_colour(wuss, tv->highlight);
  if (highlight != wuss_NO_BACKGROUND && !treeview_is_branch(tv, index))
  {
    bg = wuss->palette[highlight];
    wuss__fill_colour(wuss, scr, &clip, bg, origin);
  }

  if (tv->leaf_fn != NULL && !treeview_is_branch(tv, index))
  {
    box.x0 += wuss_STD_GAP / 2;
    box.x1  = box.x0 + node->width;
    tv->leaf_fn(tv, scr, index, &box, wuss->palette[wuss->button.fg], bg,
                tv->leaf_opaque);
    return;
  }

  bmfont_get_info(font, NULL, NULL, &ascent, NULL);
  baseline.x = box.x0 + wuss_STD_GAP / 2;
  baseline.y = box.y0 + wuss_STD_GAP / 2 + ascent;
  pos        = node->text;
  while (treeview_next_line(font, &pos, node->text + node->length,
                            treeview_text_width(tv, node), &line))
  {
    wuss__text_draw(wuss, font, scr, line.str, line.len,
                    wuss->palette[wuss->button.fg], bg, &baseline, NULL);
    baseline.y += tv->cell;
  }
}

static void treeview_draw(wuss_treeview_t *tv, const wuss_event_t *event)
{
  const wuss_t *wuss;
  screen_t     *scr;
  point_t       origin;
  int           i;

  wuss   = tv->window->task->wuss;
  scr    = event->data.redraw.scr;
  origin = POINT(event->data.redraw.bounds->x0 - event->data.redraw.scroll.x,
                 event->data.redraw.bounds->y0 - event->data.redraw.scroll.y);

  if (wuss__resolve_colour(wuss, tv->background) == wuss->body.window)
    wuss__fill_window_body(wuss, scr, event->data.redraw.content, origin);
  else
    wuss__fill_colour(wuss, scr, event->data.redraw.content,
                      treeview_background(tv), origin);

  /* a node above the clip can still have a line running down through it, so
   * only nodes below are skipped */
  for (i = 0; i < tv->nnodes; i = treeview_next(tv, i))
  {
    if (origin.y + tv->nodes[i].y >= scr->clip.y1)
      break;
    treeview_draw_connector(tv, scr, i, origin);
    treeview_draw_label(tv, scr, i, origin);
  }
}

/* ----------------------------------------------------------------------- */

/* Index of the branch whose expander cell or label holds "point", or -1. */
static int treeview_hit_branch(const wuss_treeview_t *tv, point_t point)
{
  const treeview_node_t *node;
  box_t                  box;
  int                    i;

  for (i = 0; i < tv->nnodes; i = treeview_next(tv, i))
  {
    if (!treeview_is_branch(tv, i))
      continue;

    node = &tv->nodes[i];
    box  = (box_t) BOX_POS_SIZE(treeview_node_x(tv, node), node->y,
                                tv->cell + node->width,
                                tv->cell * node->nlines);
    if (box_contains_point(&box, point.x, point.y))
      return i;
  }

  return -1;
}

/* Collapse the node and its siblings. */
static void treeview_collapse_siblings(wuss_treeview_t *tv, int index)
{
  int depth;
  int i;

  /* back to the first sibling */
  depth = tv->nodes[index].depth;
  for (i = index; i > 0 && tv->nodes[i - 1].depth >= depth; i--)
    ;

  for (; i < tv->nnodes && tv->nodes[i].depth == depth; i = tv->nodes[i].end)
    tv->nodes[i].open = 0;
}

/* Expand or collapse the clicked branch, and others with it as the button and
 * modifiers ask, keeping its row where it is on screen if possible. */
static void treeview_click(wuss_treeview_t     *tv,
                           int                  index,
                           wuss_button_t        button,
                           wuss_key_modifiers_t modifiers)
{
  treeview_node_t *node;
  int              open;
  int              i;
  point_t          scroll;

  node = &tv->nodes[index];
  open = !node->open;

  if (modifiers & wuss_KEY_MOD_SHIFT)
  {
    if (button & wuss_BUTTON_ADJUST)
    {
      for (i = 0; i < tv->nnodes; i++)
        if (tv->nodes[i].depth == node->depth)
          tv->nodes[i].open = open;
    }
    else
    {
      for (i = index; i < node->end; i++)
        tv->nodes[i].open = open;
    }
  }
  else
  {
    if (button & wuss_BUTTON_ADJUST)
      treeview_collapse_siblings(tv, index);
    node->open = open;
  }

  wuss_window_get_scroll(tv->window, &scroll);
  scroll.y -= node->y;
  treeview_update(tv);
  scroll.y += node->y;
  wuss_window_set_scroll(tv->window, wuss__scroll_clamp(tv->window, scroll));
}

/* ----------------------------------------------------------------------- */

static const char *treeview_label(ntree_t *t)
{
  const char *text;

  text = ntree_get_data(t);
  return text != NULL ? text : "";
}

/* Add the number of descendants of "parent" to "*nnodes" and the space their
 * labels need to "*size". */
static void treeview_count(ntree_t *parent, int *nnodes, size_t *size)
{
  ntree_t *t;

  for (t = ntree_first_child(parent); t != NULL; t = ntree_next_sibling(t))
  {
    (*nnodes)++;
    *size += strlen(treeview_label(t)) + 1;
    treeview_count(t, nnodes, size);
  }
}

/* Flatten the descendants of "parent" into "nodes" from "index", copying
 * their labels to "*text". Returns the index after the last. */
static int treeview_flatten(ntree_t         *parent,
                            int              depth,
                            treeview_node_t *nodes,
                            int              index,
                            char           **text)
{
  ntree_t         *t;
  treeview_node_t *node;

  for (t = ntree_first_child(parent); t != NULL; t = ntree_next_sibling(t))
  {
    node         = &nodes[index];
    node->text   = *text;
    node->length = (int) strlen(treeview_label(t));
    node->depth  = depth;
    node->last   = ntree_next_sibling(t) == NULL;
    node->open   = 1;
    node->drawn  = 1;
    node->y      = 0;
    node->nlines = 1;
    node->width  = 0;
    memcpy(*text, treeview_label(t), (size_t) node->length + 1);
    *text       += node->length + 1;
    index        = treeview_flatten(t, depth + 1, nodes, index + 1, text);
    node->end    = index;
  }

  return index;
}

/* ----------------------------------------------------------------------- */

result_t wuss_treeview_create(wuss_window_t *window, wuss_treeview_t **out)
{
  wuss_t          *wuss;
  wuss_treeview_t *tv;

  if (out == NULL || window == NULL)
    return result_NULL_ARG;

  wuss = window->task->wuss;

  tv = wuss->alloc.malloc(sizeof(*tv));
  if (tv == NULL)
    return result_OOM;

  tv->alloc       = wuss->alloc;
  tv->window      = window;
  tv->nodes       = NULL;
  tv->nnodes      = 0;
  tv->background  = wuss_COLOUR_WINDOW;
  tv->highlight   = wuss_NO_BACKGROUND;
  tv->full_width  = 0;

  tv->leaf_fn     = NULL;
  tv->leaf_width  = 0;
  tv->leaf_opaque = NULL;

  treeview_reflow(tv);

  *out = tv;
  return result_OK;
}

void wuss_treeview_destroy(wuss_treeview_t *doomed)
{
  if (doomed == NULL)
    return;

  doomed->alloc.free(doomed->nodes);
  doomed->alloc.free(doomed);
}

result_t wuss_treeview_set_tree(wuss_treeview_t *tv, ntree_t *tree)
{
  int              nnodes;
  size_t           size;
  treeview_node_t *nodes;
  char            *text;

  nnodes = 0;
  size   = 0;
  nodes  = NULL;
  if (tree != NULL)
    treeview_count(tree, &nnodes, &size);

  if (nnodes > 0)
  {
    nodes = tv->alloc.malloc((size_t) nnodes * sizeof(*nodes) + size);
    if (nodes == NULL)
      return result_OOM;

    text = (char *) (nodes + nnodes);
    (void) treeview_flatten(tree, 0, nodes, 0, &text);
  }

  tv->alloc.free(tv->nodes);
  tv->nodes  = nodes;
  tv->nnodes = nnodes;

  treeview_reflow(tv);
  return result_OK;
}

void wuss_treeview_set_background(wuss_treeview_t *tv, wuss_colour_t colour)
{
  tv->background = colour;
  wuss_window_invalidate_visible(tv->window);
}

void wuss_treeview_set_full_width(wuss_treeview_t *tv, int full)
{
  tv->full_width = full != 0;
  treeview_reflow(tv);
}

void wuss_treeview_set_highlight(wuss_treeview_t *tv, wuss_colour_t colour)
{
  tv->highlight = colour;
  wuss_window_invalidate_visible(tv->window);
}

void wuss_treeview_set_leaf_draw(wuss_treeview_t         *tv,
                                 wuss_treeview_leaf_fn_t *fn,
                                 int                      width,
                                 void                    *opaque)
{
  tv->leaf_fn     = fn;
  tv->leaf_width  = width;
  tv->leaf_opaque = opaque;

  treeview_reflow(tv);
}

void wuss_treeview_expand(wuss_treeview_t *tv, int index, int expanded)
{
  if (index < 0 || index >= tv->nnodes)
    return;

  tv->nodes[index].open = expanded != 0;
  treeview_update(tv);
}

void wuss_treeview_expand_all(wuss_treeview_t *tv, int expanded)
{
  int i;

  for (i = 0; i < tv->nnodes; i++)
    tv->nodes[i].open = expanded != 0;

  treeview_update(tv);
}

int wuss_treeview_handle_event(wuss_treeview_t    *tv,
                               const wuss_event_t *event)
{
  int index;

  switch (event->kind)
  {
  case wuss_EVENT_OPEN:
    /* also sent for moves, which need no new layout */
    if (treeview_content_width(tv) != tv->avail)
      treeview_reflow(tv);
    return 0; /* other listeners may care too */

  case wuss_EVENT_RELAYOUT:
    treeview_reflow(tv);
    return 0;

  case wuss_EVENT_REDRAW:
    treeview_draw(tv, event);
    return 1;

  case wuss_EVENT_MOUSE:
    if (event->data.mouse.action != wuss_MOUSE_DOWN ||
        !(event->data.mouse.button & WUSS_BUTTON_CLICK))
      return 0;

    index = treeview_hit_branch(tv, event->data.mouse.point);
    if (index < 0)
      return 0;

    treeview_click(tv, index, event->data.mouse.button,
                   event->data.mouse.modifiers);
    return 1;

  default:
    return 0;
  }
}
