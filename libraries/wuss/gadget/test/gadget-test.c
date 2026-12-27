/* gadget/test/gadget-test.c -- wuss gadget tests */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef FORTIFY
#include "fortify/fortify.h"
#endif

#include "base/result.h"
#include "base/utils.h"
#include "framebuf/bitmap.h"
#include "framebuf/pixelfmt.h"
#include "framebuf/screen.h"
#include "geom/box.h"
#include "wuss/wuss.h"
#include "wuss/task.h"
#include "wuss/window.h"
#include "wuss/menu.h"
#include "wuss/icon-spec.h"
#include "wuss/gadget/stringset.h"
#include "wuss/gadget/gridview.h"
#include "wuss/gadget/nodeview.h"
#include "wuss/gadget/rubberband.h"
#include "wuss/gadget/swatches.h"
#include "wuss/gadget/tagcloud.h"
#include "wuss/gadget/treeview.h"

#include "wuss/test/all-tests.h"

#if defined(WUSS_FURNITURE) && defined(WUSS_GADGETS)

#include "../../core/impl.h"
#include "../../test/harness.h"

/* ----------------------------------------------------------------------- */

#ifdef WUSS_GADGETS
/* stringset changed callback: counts calls into the int at opaque */
static result_t stringset_test_changed(wuss_stringset_t *stringset,
                                       int               index,
                                       void             *opaque)
{
  NOT_USED(stringset);
  NOT_USED(index);

  (*(int *) opaque)++;
  return result_OK;
}

/* gridview item source: no glyphs, labels from this fixed table -- must
 * match the gridview test's gv_labels array */
static const char *const gridview_test_labels[] =
{
  "Alpha", "Beta", "A very long item name that must be truncated"
};

/* a point on item "index"'s label in a one-column grid of these label-only
 * cells, sized "size", with the default padding: a press in the padding
 * misses the item */
#define GV_ON_LABEL(size, index) \
  (POINT((size).w / 2, ((index) + 1) * (size).h - wuss_STD_GAP - 1))

static void gridview_test_item(wuss_gridview_t      *gridview,
                               int                   index,
                               wuss_gridview_item_t *out,
                               void                 *opaque)
{
  NOT_USED(gridview);
  NOT_USED(opaque);

  out->glyph = NULL;
  out->label = gridview_test_labels[index];
}

/* gridview activate callback: records the activated index at opaque, then
 * fails, to show that handle_event passes the failure on */
static result_t gridview_test_activate(wuss_gridview_t *gridview,
                                       int              index,
                                       wuss_button_t    button,
                                       void            *opaque)
{
  NOT_USED(gridview);
  NOT_USED(button);

  *(int *) opaque = index;

  return result_BAD_ARG;
}

/* nodeview activate callback: fails, to show that handle_event passes the
 * failure on */
static result_t nodeview_test_activate(wuss_nodeview_t *nodeview,
                                       nodegraph_node_t node,
                                       void            *opaque)
{
  NOT_USED(nodeview);
  NOT_USED(node);
  NOT_USED(opaque);

  return result_BAD_ARG;
}

/* nodeview changed callback: fails with a different code, so the test can
 * tell it from activate */
static result_t nodeview_test_changed(wuss_nodeview_t *nodeview,
                                      void            *opaque)
{
  NOT_USED(nodeview);
  NOT_USED(opaque);

  return result_NULL_ARG;
}

/* gridview drag callback: records the offered index at opaque, then declines
 * so no core drag starts */
static int gridview_test_drag(wuss_gridview_t *gridview,
                              int              index,
                              void            *opaque)
{
  NOT_USED(gridview);

  *(int *) opaque = index;
  return 0;
}

/* gridview drag callback that accepts, so a core drag starts */
static int gridview_test_accept_drag(wuss_gridview_t *gridview,
                                     int              index,
                                     void            *opaque)
{
  NOT_USED(gridview);
  NOT_USED(index);
  NOT_USED(opaque);

  return 1;
}

/* tagcloud toggle callback: records the toggled index at opaque, then fails,
 * to show that handle_event passes the failure on */
static result_t tagcloud_test_toggle(wuss_tagcloud_t *tagcloud,
                                     int              index,
                                     int              highlighted,
                                     void            *opaque)
{
  NOT_USED(tagcloud);
  NOT_USED(highlighted);

  *(int *) opaque = index;

  return result_BAD_ARG;
}

static struct
{
  int              gridview_test_drawn;     /* cells gridview_test_draw drew */
  wuss_gridview_t *gridview_forward_target; /* gridview_forward's recipient */
}
g;

/* gridview draw callback: counts the cells drawn and records the last index
 * at opaque */

static result_t gridview_test_draw(wuss_gridview_t    *gridview,
                                   const wuss_event_t *event,
                                   int                 index,
                                   const box_t        *screen_box,
                                   void               *opaque)
{
  NOT_USED(gridview);
  NOT_USED(event);
  NOT_USED(screen_box);

  g.gridview_test_drawn++;
  *(int *) opaque = index;

  return result_OK;
}

/* gridview item source like gridview_test_item, but with the bitmap at
 * opaque as every item's glyph */
static void gridview_test_glyph_item(wuss_gridview_t      *gridview,
                                     int                   index,
                                     wuss_gridview_item_t *out,
                                     void                 *opaque)
{
  NOT_USED(gridview);

  out->glyph = (const bitmap_t *) opaque;
  out->label = gridview_test_labels[index];
}
#endif

#ifdef WUSS_GADGETS
/* task handler that hands every event to g.g.gridview_forward_target */

static result_t gridview_forward(wuss_window_t      *window,
                                 const wuss_event_t *event,
                                 void               *task_data)
{
  result_t rc;

  NOT_USED(window);
  NOT_USED(task_data);

  rc = result_OK;
  if (g.gridview_forward_target != NULL)
    (void) wuss_gridview_handle_event(g.gridview_forward_target, event, &rc);

  return rc;
}
#endif /* WUSS_GADGETS */

/* What treeview_test_leaf was asked to draw. */
typedef struct tree_leaves
{
  int   count;
  int   first; /* index of the first leaf drawn */
  box_t box;   /* and its box */
}
tree_leaves_t;

/* Record the call; "opaque" is a tree_leaves_t. */
static void treeview_test_leaf(wuss_treeview_t *treeview,
                               screen_t        *scr,
                               int              index,
                               const box_t     *box,
                               colour_t         fg,
                               colour_t         bg,
                               void            *opaque)
{
  tree_leaves_t *leaves;

  NOT_USED(treeview);
  NOT_USED(scr);
  NOT_USED(fg);
  NOT_USED(bg);

  leaves = opaque;
  if (leaves->count++ == 0)
  {
    leaves->first = index;
    leaves->box   = *box;
  }
}

/* Forward events to the treeview at "task_data", a wuss_treeview_t **. */
static result_t treeview_test_handle(wuss_window_t      *window,
                                     const wuss_event_t *event,
                                     void               *task_data)
{
  wuss_treeview_t *tv;

  NOT_USED(window);

  tv = *(wuss_treeview_t **) task_data;
  if (tv != NULL)
    (void) wuss_treeview_handle_event(tv, event);

  return result_OK;
}

/* Whether any dirty region touches the "height" screen rows from "y". */
static int treeview_test_dirty(const wuss_t *wuss, int x, int y, int height)
{
  box_t row, dirty;
  int   i;

  row = (box_t) BOX_POS_SIZE(x, y, 1, height);
  for (i = 0; i < wuss_get_dirty_count(wuss); i++)
  {
    wuss_get_dirty(wuss, i, &dirty);
    if (box_intersects(&dirty, &row))
      return 1;
  }

  return 0;
}

/* Redraw what is dirty, then everything. Returns non-zero if the screen comes
 * out the same, so nothing that changed was missed. */
static int treeview_test_settled(wuss_fixture_t *fixture, void *copy)
{
  size_t size;

  size = (size_t) fixture->bm.rowbytes * fixture->bm.size.h;
  if (wuss_redraw_dirty(fixture->wuss) != result_OK)
    return 0;
  memcpy(copy, fixture->pixels, size);
  if (wuss_redraw(fixture->wuss) != result_OK)
    return 0;

  return memcmp(copy, fixture->pixels, size) == 0;
}

/* Change a tree in windows of several heights and scroll positions, checking
 * that the rows that move are not redrawn but still end up right. */
static result_t treeview_test_refresh(void)
{
  /* A (B (b1 b2) C (c)) D (d) E */
  static const int parents[] = { -1, 0, 1, 2, 2, 1, 5, 0, 7, 0 };

  static char *const labels[] =
  {
    "", "A", "B", "b1", "b2", "C", "c", "D", "d", "E"
  };

  static const int heights[] = { 160, 70, 30 };

  result_t         rc;
  wuss_fixture_t   fixture;
  void            *copy;
  wuss_treeview_t *tv;
  wuss_task_t     *owner;
  wuss_window_t   *win, *over;
  box_t            content;
  ntree_t         *nodes[NELEMS(parents)];
  int              i, h, step, cell, x, y;
  test_task_t      tc;
  wuss_event_t     ev;

  tv   = NULL;
  copy = NULL;
  rc = wuss_fixture_open(&fixture, 220, 220);
  if (rc != result_OK) return rc;

  rc   = result_TEST_FAILED;
  copy = malloc((size_t) fixture.bm.rowbytes * fixture.bm.size.h);
  if (copy == NULL) goto exit;

  owner = mk_task(fixture.wuss, treeview_test_handle, &tv);
  if (owner == NULL) goto exit;
  content = (box_t) BOX_POS_SIZE(10, 30, 150, 160);
  if (wuss_window_create(owner, &content, "TV", wuss_WINDOW_DEFAULT,
                         wuss_NO_BACKDROP, SIZE2D(150, 160), SIZE2D(0, 0),
                         &win) != result_OK) goto exit;
  if (wuss_treeview_create(win, &tv) != result_OK) goto exit;

  for (i = 0; i < (int) NELEMS(parents); i++)
  {
    if (ntree_new(NULL, &nodes[i]) != result_OK) goto exit;
    ntree_set_data(nodes[i], labels[i]);
    if (parents[i] >= 0 &&
        ntree_append(nodes[parents[i]], nodes[i]) != result_OK) goto exit;
  }
  rc = wuss_treeview_set_tree(tv, nodes[0]);
  ntree_delete(nodes[0]);
  if (rc != result_OK) goto exit;
  rc = result_TEST_FAILED;
  if (!treeview_test_settled(&fixture, copy)) goto exit;

  /* collapsing B redraws its row, but not A above it nor C and D below, which
   * move up two rows */
  cell = wuss__system_font_height(fixture.wuss) + wuss_STD_GAP;
  wuss_window_get_content_bounds(win, &content);
  x = content.x0 + wuss_STD_GAP + 1;
  y = content.y0 + wuss_STD_GAP;
  wuss_treeview_expand(tv, 1, 0);
  if (treeview_test_dirty(fixture.wuss, x, y, cell)) goto exit;
  if (!treeview_test_dirty(fixture.wuss, x, y + cell, cell)) goto exit;
  if (treeview_test_dirty(fixture.wuss, x, y + 2 * cell, 2 * cell)) goto exit;
  if (!treeview_test_settled(&fixture, copy)) goto exit;

  /* expanding it again also redraws the two rows that come back */
  wuss_treeview_expand(tv, 1, 1);
  if (treeview_test_dirty(fixture.wuss, x, y, cell)) goto exit;
  if (!treeview_test_dirty(fixture.wuss, x, y + 3 * cell, cell)) goto exit;
  if (treeview_test_dirty(fixture.wuss, x, y + 4 * cell, 2 * cell)) goto exit;
  if (!treeview_test_settled(&fixture, copy)) goto exit;

  /* no change, no redraw */
  wuss_treeview_expand(tv, 1, 1);
  wuss_treeview_expand_all(tv, 1);
  if (wuss_get_dirty_count(fixture.wuss) != 0) goto exit;

  /* a second window covers part of the tree for the rest */
  memset(&tc, 0, sizeof(tc));
  owner = mk_task(fixture.wuss, test_handle, &tc);
  if (owner == NULL) goto exit;
  content = (box_t) BOX_POS_SIZE(90, 70, 60, 40);
  if (wuss_window_create(owner, &content, "Over", wuss_WINDOW_DEFAULT,
                         wuss_BACKDROP_COLOUR(wuss_COLOUR_RED), SIZE2D(60, 40),
                         SIZE2D(0, 0), &over) != result_OK) goto exit;

  /* click on every row with each button and modifier, wherever it leads */
  memset(&ev, 0, sizeof(ev));
  ev.kind              = wuss_EVENT_MOUSE;
  ev.data.mouse.action = wuss_MOUSE_DOWN;
  for (h = 0; h < (int) NELEMS(heights); h++)
  {
    if (wuss_window_resize(win, SIZE2D(150, heights[h])) != result_OK)
      goto exit;
    if (!treeview_test_settled(&fixture, copy)) goto exit;

    for (step = 0; step < 400; step++)
    {
      ev.data.mouse.button    = (step & 1) ? wuss_BUTTON_ADJUST
                                           : wuss_BUTTON_SELECT;
      ev.data.mouse.modifiers = (step % 5 == 4) ? wuss_KEY_MOD_SHIFT
                                                : wuss_KEY_MOD_NONE;
      ev.data.mouse.point     = POINT(wuss_STD_GAP + (step / 3 % 2) * cell + 1,
                                      wuss_STD_GAP + (step * 7 % 9) * cell + 1);
      wuss_window_set_scroll(win, wuss__scroll_clamp(win,
                                                     POINT(0, step * 11 % 90)));
      (void) wuss_treeview_handle_event(tv, &ev);
      if (step % 4 == 0)
        wuss_treeview_expand(tv, step / 4 % 9, step & 8);
      if (step % 50 == 49)
        wuss_treeview_expand_all(tv, step % 100 == 99);

      /* leave some changes to pile up before the redraw */
      if (step % 3 != 0 && !treeview_test_settled(&fixture, copy)) goto exit;
    }
  }

  rc = result_OK;

exit:
  wuss_treeview_destroy(tv);
  tv = NULL;
  reap_test_tasks();
  free(copy);
  wuss_fixture_close(&fixture);
  return rc;
}

/* Forward events to the nodeview at "task_data", a wuss_nodeview_t **. */
static result_t nodeview_test_handle(wuss_window_t      *window,
                                     const wuss_event_t *event,
                                     void               *task_data)
{
  wuss_nodeview_t *nv;
  result_t         rc;

  NOT_USED(window);

  rc = result_OK;
  nv = *(wuss_nodeview_t **) task_data;
  if (nv != NULL)
    (void) wuss_nodeview_handle_event(nv, event, &rc);

  return rc;
}

/* Scroll and resize a nodeview with a legend, checking that the legend stays
 * in its corner and leaves nothing behind. */
static result_t nodeview_test_legend(const char *resources)
{
  static const nodegraph_class_t cls = { "Src", 0, { 0 }, 0, NULL, NULL };

  static const char *const names[] = { "One", "Two" };

  static const struct
  {
    int x, y; /* scroll offset */
    int w, h; /* content size */
  }
  steps[] =
  {
    {   0,   0, 150, 120 },
    {   5,   0, 150, 120 },
    {   9,  40, 150, 120 },
    {   9,  33, 150, 160 }, /* taller */
    {  60,  90, 120, 100 }, /* shorter and narrower */
    { 9999, 9999, 120, 100 }, /* the far corner, so that growing scrolls */
    { 9999, 9999, 140, 150 },
    {   0,   0, 150, 120 }
  };

  result_t         rc;
  wuss_fixture_t   fixture;
  void            *copy;
  bmfont_t        *font;
  wuss_font_desc_t desc;
  nodegraph_t     *graph;
  wuss_nodeview_t *nv;
  wuss_task_t     *owner;
  box_t            content;
  wuss_window_t   *win;
  nodegraph_node_t n;
  int              settle;
  int              i;

  copy  = NULL;
  font  = NULL;
  graph = NULL;
  nv    = NULL;
  rc = wuss_fixture_open(&fixture, 220, 220);
  if (rc != result_OK) return rc;

  rc   = result_TEST_FAILED;
  copy = malloc((size_t) fixture.bm.rowbytes * fixture.bm.size.h);
  if (copy == NULL) goto exit;

  if (bmfont_create(NULL, pathf("%s/resources/bmfonts/Tiny/Regular.png",
                                resources), &font) != result_OK) goto exit;
  desc.font       = font;
  desc.font_class = wuss_FONT_CLASS_NONE;
  desc.name       = NULL;
  if (wuss_set_font_n(fixture.wuss, wuss_FONT_SLOT_REGULAR, &desc) !=
      result_OK) goto exit;

  owner = mk_task(fixture.wuss, nodeview_test_handle, &nv);
  if (owner == NULL) goto exit;
  content = (box_t) BOX_POS_SIZE(10, 30, 150, 120);
  if (wuss_window_create(owner, &content, "NV", wuss_WINDOW_DEFAULT,
                         wuss_NO_BACKDROP, SIZE2D(150, 120), SIZE2D(0, 0),
                         &win) != result_OK) goto exit;
  if (nodegraph_create(NULL, &graph) != result_OK) goto exit;
  if (nodegraph_add(graph, &cls, NULL, 20, 70, &n) != result_OK) goto exit;
  if (wuss_nodeview_create(win, graph, NULL, NULL, NULL, &nv) != result_OK)
    goto exit;
  wuss_nodeview_set_legend(nv, names, NELEMS(names));
  if (!treeview_test_settled(&fixture, copy)) goto exit;
  if (win->overlay.w <= 0 || win->overlay.h <= 0) goto exit;

  /* redraw after every change, then let two pile up before each redraw */
  for (settle = 1; settle >= 0; settle--)
    for (i = 0; i < (int) NELEMS(steps); i++)
    {
      if (wuss_window_resize(win, SIZE2D(steps[i].w, steps[i].h)) !=
          result_OK) goto exit;
      if (settle && !treeview_test_settled(&fixture, copy)) goto exit;
      wuss_window_set_scroll(win, wuss__scroll_clamp(win, POINT(steps[i].x,
                                                                steps[i].y)));
      if (!treeview_test_settled(&fixture, copy)) goto exit;
    }

  /* maximise, then restore */
  for (i = 0; i < 2; i++)
  {
    wuss_window_toggle_size(win);
    if (!treeview_test_settled(&fixture, copy)) goto exit;
  }

  rc = result_OK;

exit:
  wuss_nodeview_destroy(nv);
  nv = NULL;
  nodegraph_destroy(graph);
  reap_test_tasks();
  free(copy);
  wuss_fixture_close(&fixture);
  bmfont_destroy(font);
  return rc;
}

/* ----------------------------------------------------------------------- */

result_t wuss_gadget_test(const char *resources)
{
  result_t       rc;
  wuss_fixture_t fixture;
  wuss_t        *wuss;
  int            rowbytes;

  rowbytes = 200 * 4;

  rc = wuss_fixture_open(&fixture, 200, 200);
  if (rc != result_OK)
    goto Failure;
  wuss = fixture.wuss;

  printf("test: wuss_stringset opens its menu and tracks picks\n");
  {
    static const char *const ss_strings[] = { "Red", "Green", "Blue" };

    const char       *ssfontfile;
    bmfont_t         *ssfont;
    screen_t          ssscr;
    bitmap_t          ssbm;
    void             *sspixels;
    wuss_t           *sswuss;
    wuss_font_desc_t  ssfdesc;
    test_task_t       sstc;
    wuss_task_t      *ssowner;
    wuss_window_t    *sswin;
    wuss_stringset_t *ss;
    wuss_icon_t      *arrow;
    box_t             ssbox;
    wuss_event_t      ev;
    box_t             sscontent;
    result_t          ssrc;
    int               calls;
    int               i;

    /* a menu needs a font, and the arrow the icon set, so neither the
     * shared fontless wuss nor a resource-less one will do */
    ssfontfile = pathf("%s/resources/bmfonts/Tiny/Regular.png", resources);
    rc = bmfont_create(NULL, ssfontfile, &ssfont);
    if (rc != result_OK) goto StringSetFail;

    sspixels = malloc((size_t) rowbytes * 200);
    if (sspixels == NULL) { rc = result_OOM; goto StringSetFail; }
    rc = bitmap_init(NULL, &ssbm, SIZE2D(200, 200), pixelfmt_bgrx8888, rowbytes,
                     NULL, sspixels);
    if (rc != result_OK) goto StringSetFail;
    screen_for_bitmap(&ssscr, &ssbm);

    ssfdesc.font       = ssfont;
    ssfdesc.font_class = wuss_FONT_CLASS_NONE;
    ssfdesc.name       = NULL;
    rc = wuss_create(&ssscr, &ssfdesc, 1, NULL, 0, NULL, NULL, resources,
                     &sswuss);
    if (rc != result_OK) goto StringSetFail;

    memset(&sstc, 0, sizeof(sstc));
    ssowner = mk_task(sswuss, test_handle, &sstc);
    if (ssowner == NULL) { rc = result_OOM; goto StringSetFail; }

    sscontent = (box_t) BOX_POS_SIZE(10, 10, 150, 100);
    rc = wuss_window_create(ssowner, &sscontent, "SS", wuss_WINDOW_DEFAULT,
                            wuss_NO_BACKDROP, SIZE2D(150, 100), SIZE2D(0, 0),
                            &sswin);
    if (rc != result_OK) goto StringSetFail;

    /* a zero count is refused */
    if (wuss_stringset_create(sswin, (box_t) BOX_POS_SIZE(4, 4, 120, 22),
                              "Colour", -1, ss_strings, 0, NULL, NULL,
                              &ss) != result_BAD_ARG)
      goto StringSetFail;

    calls = 0;
    rc = wuss_stringset_create(sswin, (box_t) BOX_POS_SIZE(4, 4, 120, 22),
                               "Colour", 40, ss_strings, NELEMS(ss_strings),
                               stringset_test_changed, &calls, &ss);
    if (rc != result_OK) goto StringSetFail;
    /* the field starts after the title */
    if (sswin->icons[0]->spec.bbox.x0 != 4 + 40 + wuss_STD_GAP)
      goto StringSetFail;
    if (wuss_stringset_get_index(ss) != 0) goto StringSetFail;

    /* the arrow sits at the right edge, drawn from the icon set */
    arrow = wuss__icon_hit_test(sswin, POINT(4 + 120 - 2, 4 + 11));
    if (arrow == NULL || wuss_icon_get_type(arrow) != wuss_ICON_TYPE_BITMAP)
      goto StringSetFail;

    /* a foreign event is declined */
    ev.kind = wuss_EVENT_IDLE;
    if (wuss_stringset_handle_event(ss, &ev, &ssrc)) goto StringSetFail;

    /* a SELECT press on the arrow opens the gadget's menu */
    ev.kind              = wuss_EVENT_ICON;
    ev.data.icon.icon    = arrow;
    ev.data.icon.action  = wuss_MOUSE_DOWN;
    ev.data.icon.button  = wuss_BUTTON_SELECT;
    ev.data.icon.value   = 0;
    if (!wuss_stringset_handle_event(ss, &ev, &ssrc) || ssrc != result_OK)
      goto StringSetFail;
    if (wuss__menu_chain(sswuss) == NULL) goto StringSetFail;

    /* a pick of another entry updates the index and fires the callback */
    ev.kind                    = wuss_EVENT_MENU_SELECT;
    ev.data.menu_select.menu   = wuss_menu_handle_menu(wuss__menu_chain(sswuss));
    ev.data.menu_select.index  = 2;
    ev.data.menu_select.button = wuss_BUTTON_ADJUST;
    if (!wuss_stringset_handle_event(ss, &ev, &ssrc) || ssrc != result_OK)
      goto StringSetFail;
    if (wuss_stringset_get_index(ss) != 2 || calls != 1) goto StringSetFail;

    /* re-picking the current entry does not */
    if (!wuss_stringset_handle_event(ss, &ev, &ssrc) || calls != 1)
      goto StringSetFail;

    /* the programmatic path is range-checked and silent */
    if (wuss_stringset_set_index(ss, 3) != result_BAD_ARG) goto StringSetFail;
    if (wuss_stringset_set_index(ss, 1) != result_OK)      goto StringSetFail;
    if (wuss_stringset_get_index(ss) != 1 || calls != 1)   goto StringSetFail;

    /* moving it carries the title, field and arrow along, keeping the
     * entry; the arrow stays vertically centred in a taller box */
    wuss_stringset_set_bbox(ss, &(box_t) BOX_POS_SIZE(8, 50, 130, 30));
    if (sswin->icons[0]->spec.bbox.x0 != 8 + 40 + wuss_STD_GAP ||
        sswin->icons[0]->spec.bbox.y0 != 50 ||
        sswin->icons[0]->spec.bbox.y1 != 80)
      goto StringSetFail;
    if (wuss__icon_hit_test(sswin, POINT(8 + 130 - 2, 50 + 15)) != arrow)
      goto StringSetFail;
    if (wuss_stringset_get_index(ss) != 1) goto StringSetFail;

    /* a suffix takes the right edge, moving the arrow left of it; removing
     * it gives the edge back */
    if (wuss_stringset_set_suffix(ss, "px") != result_OK) goto StringSetFail;
    wuss_icon_get_bbox(arrow, &ssbox);
    if (ssbox.x1 >= 8 + 130 - wuss_STD_GAP) goto StringSetFail;
    if (wuss_stringset_set_suffix(ss, NULL) != result_OK) goto StringSetFail;
    if (wuss__icon_hit_test(sswin, POINT(8 + 130 - 2, 50 + 15)) != arrow)
      goto StringSetFail;

    /* destroying it closes the menu */
    wuss_stringset_destroy(ss);
    if (wuss__menu_chain(sswuss) != NULL) goto StringSetFail;

    /* once the chain is freed behind the gadget -- after a SELECT pick, or
     * a wuss-initiated close reported by MENU_CLOSED -- destroying it must
     * not touch the dead handle (ASan catches it) */
    for (i = 0; i < 2; i++)
    {
      rc = wuss_stringset_create(sswin, (box_t) BOX_POS_SIZE(4, 40, 120, 22),
                                 "Colour", -1, ss_strings, NELEMS(ss_strings),
                                 NULL, NULL, &ss);
      if (rc != result_OK) goto StringSetFail;

      ev.kind             = wuss_EVENT_ICON;
      ev.data.icon.icon   = wuss__icon_hit_test(sswin, POINT(122, 51));
      ev.data.icon.action = wuss_MOUSE_DOWN;
      ev.data.icon.button = wuss_BUTTON_SELECT;
      ev.data.icon.value  = 0;
      if (!wuss_stringset_handle_event(ss, &ev, &ssrc) || ssrc != result_OK)
        goto StringSetFail;
      if (wuss__menu_chain(sswuss) == NULL) goto StringSetFail;

      if (i == 0)
      {
        ev.kind                    = wuss_EVENT_MENU_SELECT;
        ev.data.menu_select.menu   = wuss_menu_handle_menu(wuss__menu_chain(sswuss));
        ev.data.menu_select.index  = 1;
        ev.data.menu_select.button = wuss_BUTTON_SELECT;
        if (!wuss_stringset_handle_event(ss, &ev, &ssrc)) goto StringSetFail;
        wuss_menu_close(wuss__menu_chain(sswuss)); /* as wuss does after SELECT */
      }
      else
      {
        wuss_menu_close(wuss__menu_chain(sswuss)); /* as a click outside does */
        ev.kind = wuss_EVENT_MENU_CLOSED;
        if (wuss_stringset_handle_event(ss, &ev, &ssrc)) goto StringSetFail;
      }

      wuss_stringset_destroy(ss);
    }

    reap_test_tasks();
    wuss_destroy(sswuss);
    free(sspixels);
    bmfont_destroy(ssfont);
    goto StringSetOK;

StringSetFail:
    printf("wuss_test: stringset check failed\n");
    return result_TEST_FAILED;
StringSetOK: ;
  }

  printf("test: wuss_gridview reflows, hit-tests and tracks selection\n");
  {
    const char      *gvfontfile;
    bmfont_t        *gvfont;
    screen_t         gvscr;
    bitmap_t         gvbm;
    void            *gvpixels;
    wuss_t          *gvwuss;
    wuss_font_desc_t gvfdesc;
    test_task_t      gvtc;
    wuss_task_t     *gvowner;
    wuss_window_t   *gvwin;
    wuss_gridview_t *gv;
    wuss_event_t     ev;
    box_t            gvcontent;
    int              cell_h;
    size2d_t         gvcell;
    int              cell_w;
    box_t            gvbox;
    int              activated;
    result_t         gvrc;

    gvfontfile = pathf("%s/resources/bmfonts/Tiny/Regular.png", resources);
    rc = bmfont_create(NULL, gvfontfile, &gvfont);
    if (rc != result_OK) goto GridViewFail;

    gvpixels = malloc((size_t) rowbytes * 200);
    if (gvpixels == NULL) { rc = result_OOM; goto GridViewFail; }
    rc = bitmap_init(NULL, &gvbm, SIZE2D(200, 200), pixelfmt_bgrx8888, rowbytes,
                     NULL, gvpixels);
    if (rc != result_OK) goto GridViewFail;
    screen_for_bitmap(&gvscr, &gvbm);

    gvfdesc.font       = gvfont;
    gvfdesc.font_class = wuss_FONT_CLASS_NONE;
    gvfdesc.name       = NULL;
    rc = wuss_create(&gvscr, &gvfdesc, 1, NULL, 0, NULL, NULL, resources,
                     &gvwuss);
    if (rc != result_OK) goto GridViewFail;

    memset(&gvtc, 0, sizeof(gvtc));
    gvowner = mk_task(gvwuss, test_handle, &gvtc);
    if (gvowner == NULL) { rc = result_OOM; goto GridViewFail; }

    /* narrower than two cells, so the grid reflows to a single column and
     * item 1 lands directly below item 0 -- a known hit-test point without
     * reaching into the gadget's opaque cell-size state */
    gvcontent = (box_t) BOX_POS_SIZE(10, 10, 40, 100);
    rc = wuss_window_create(gvowner, &gvcontent, "GV", wuss_WINDOW_DEFAULT,
                            wuss_NO_BACKDROP, SIZE2D(40, 100), SIZE2D(0, 0),
                            &gvwin);
    if (rc != result_OK) goto GridViewFail;

    /* a negative count is refused */
    if (wuss_gridview_create(gvwin, -1, gridview_test_item, 8, NULL, NULL,
                             &gv) != result_BAD_ARG)
      goto GridViewFail;

    activated = -1;
    rc = wuss_gridview_create(gvwin, NELEMS(gridview_test_labels),
                              gridview_test_item, 8, gridview_test_activate,
                              &activated, &gv);
    if (rc != result_OK) goto GridViewFail;

    /* an OPEN reflows to one column and sets the doc extent to fit every
     * row (white-box: struct wuss_window is visible via impl.h above) */
    ev.kind = wuss_EVENT_OPEN;
    (void) wuss_gridview_handle_event(gv, &ev, &gvrc);
    if (gvwin->doc.w <= 0 || gvwin->doc.h <= 0) goto GridViewFail;
    if (gvwin->doc.h % (int) NELEMS(gridview_test_labels) != 0) goto GridViewFail;
    cell_h = gvwin->doc.h / (int) NELEMS(gridview_test_labels);

    /* one column fits, and natural sizing and cell boxes follow the
     * layout */
    wuss_gridview_get_cell_size(gv, &gvcell);
    cell_w = gvcell.w;
    if (wuss_gridview_get_columns(gv) != 1) goto GridViewFail;

    /* the minimum is one cell (already label_chars wide here, from the long
     * label); wuss_KEEP leaves an axis alone */
    if (gvwin->min_doc.w != wuss_gridview_width_for_columns(gv, 1) ||
        gvwin->min_doc.h != cell_h) goto GridViewFail;
    if (wuss_window_set_min_size(gvwin, SIZE2D(wuss_KEEP, 9)) != result_OK) goto GridViewFail;
    if (gvwin->min_doc.h != 9 ||
        gvwin->min_doc.w != wuss_gridview_width_for_columns(gv, 1)) goto GridViewFail;
    if (wuss_window_set_min_size(gvwin, SIZE2D(-2, 0)) != result_BAD_ARG) goto GridViewFail;
    if (wuss_gridview_width_for_columns(gv, 3) != 3 * cell_w) goto GridViewFail;
    if (wuss_gridview_natural_size(gv, 3, 1).h != cell_h) goto GridViewFail;
    wuss_gridview_cell_box(gv, 1, &gvbox);
    if (gvbox.y0 != cell_h) goto GridViewFail;

    /* RELAYOUT and PALETTE re-measure without consuming the event */
    ev.kind = wuss_EVENT_RELAYOUT;
    if (wuss_gridview_handle_event(gv, &ev, &gvrc)) goto GridViewFail;

    /* an inset widens the width for a column count */
    wuss_gridview_set_layout(gv, 0, 1, 4);
    if (wuss_gridview_width_for_columns(gv, 2) != 2 * cell_w + 8) goto GridViewFail;
    wuss_gridview_set_layout(gv, 0, 0, 0);

    /* a foreign event is declined */
    ev.kind = wuss_EVENT_IDLE;
    if (wuss_gridview_handle_event(gv, &ev, &gvrc)) goto GridViewFail;

    /* one short label: the minimum is still wide enough for a ten-character
     * label, so wider than the one narrow column, and so is the natural
     * size; gv then reflows the window back */
    {
      wuss_gridview_t *short_gv;
      int              one_col;

      rc = wuss_gridview_create(gvwin, 1, gridview_test_item, 12, NULL, NULL,
                                &short_gv);
      if (rc != result_OK) goto GridViewFail;
      one_col = wuss_gridview_width_for_columns(short_gv, 1);
      if (gvwin->min_doc.w <= one_col ||
          wuss_gridview_natural_size(short_gv, 1, 1).w != gvwin->min_doc.w)
      {
        wuss_gridview_destroy(short_gv);
        goto GridViewFail;
      }
      wuss_gridview_destroy(short_gv);

      /* no items: no glyph to measure, yet the minimum keeps room for an
       * icon above the label */
      rc = wuss_gridview_create(gvwin, 0, gridview_test_item, 12, NULL, NULL,
                                &short_gv);
      if (rc != result_OK) goto GridViewFail;
      if (gvwin->min_doc.h < 34)
      {
        wuss_gridview_destroy(short_gv);
        goto GridViewFail;
      }

      /* told its items have no glyphs, an empty grid is one row of items
       * tall */
      wuss_gridview_set_empty_glyph_height(short_gv, 0);
      if (gvwin->min_doc.h != cell_h)
      {
        wuss_gridview_destroy(short_gv);
        goto GridViewFail;
      }
      wuss_gridview_destroy(short_gv);

      ev.kind = wuss_EVENT_OPEN;
      (void) wuss_gridview_handle_event(gv, &ev, &gvrc);
    }

    /* a redraw is consumed and draws without crashing (ASan-checked) */
    ev.kind                = wuss_EVENT_REDRAW;
    ev.data.redraw.scr     = &gvscr;
    ev.data.redraw.content = &gvcontent;
    ev.data.redraw.bounds  = &gvcontent;
    ev.data.redraw.scroll  = POINT(0, 0);
    if (!wuss_gridview_handle_event(gv, &ev, &gvrc)) goto GridViewFail;

    /* a SELECT DOWN on item 0's label selects only it */
    ev.kind              = wuss_EVENT_MOUSE;
    ev.data.mouse.action = wuss_MOUSE_DOWN;
    ev.data.mouse.point  = GV_ON_LABEL(gvcell, 0);
    ev.data.mouse.button = wuss_BUTTON_SELECT;
    if (!wuss_gridview_handle_event(gv, &ev, &gvrc)) goto GridViewFail;
    if (!wuss_gridview_is_selected(gv, 0)) goto GridViewFail;
    if (wuss_gridview_is_selected(gv, 1)) goto GridViewFail;

    /* ADJUST on item 1 toggles it on without clearing item 0 */
    ev.data.mouse.point  = GV_ON_LABEL(gvcell, 1);
    ev.data.mouse.button = wuss_BUTTON_ADJUST;
    if (!wuss_gridview_handle_event(gv, &ev, &gvrc)) goto GridViewFail;
    if (!wuss_gridview_is_selected(gv, 0)) goto GridViewFail;
    if (!wuss_gridview_is_selected(gv, 1)) goto GridViewFail;

    /* ADJUST again toggles item 1 back off */
    if (!wuss_gridview_handle_event(gv, &ev, &gvrc)) goto GridViewFail;
    if (wuss_gridview_is_selected(gv, 1)) goto GridViewFail;

    /* SELECT on item 1, then a double-click on it activates it */
    ev.data.mouse.button = wuss_BUTTON_SELECT;
    if (!wuss_gridview_handle_event(gv, &ev, &gvrc)) goto GridViewFail;
    if (wuss_gridview_is_selected(gv, 0)) goto GridViewFail;
    if (!wuss_gridview_is_selected(gv, 1)) goto GridViewFail;
    if (gvrc != result_OK) goto GridViewFail;

    /* the activate callback's failure is passed on */
    ev.data.mouse.button = wuss_BUTTON_SELECT | wuss_BUTTON_DOUBLE;
    if (!wuss_gridview_handle_event(gv, &ev, &gvrc)) goto GridViewFail;
    if (activated != 1 || gvrc != result_BAD_ARG) goto GridViewFail;

    /* the activated item is deselected */
    if (wuss_gridview_is_selected(gv, 1)) goto GridViewFail;

    /* a hit test finds items by document point, and misses past the last */
    if (wuss_gridview_hit_test(gv, POINT(2, 2 + cell_h)) != 1) goto GridViewFail;
    if (wuss_gridview_hit_test(gv, POINT(2, 2 + cell_h * (int) NELEMS(gridview_test_labels))) != -1)
      goto GridViewFail;

    /* SELECT on an already-selected item changes nothing: the rest of the
     * selection stays */
    ev.data.mouse.button = wuss_BUTTON_SELECT;
    if (!wuss_gridview_handle_event(gv, &ev, &gvrc)) goto GridViewFail;
    ev.data.mouse.point  = GV_ON_LABEL(gvcell, 0);
    ev.data.mouse.button = wuss_BUTTON_ADJUST;
    if (!wuss_gridview_handle_event(gv, &ev, &gvrc)) goto GridViewFail;
    ev.data.mouse.button = wuss_BUTTON_SELECT;
    if (!wuss_gridview_handle_event(gv, &ev, &gvrc)) goto GridViewFail;
    if (!wuss_gridview_is_selected(gv, 0) ||
        !wuss_gridview_is_selected(gv, 1)) goto GridViewFail;

    /* ADJUST on empty space starts a band and leaves the selection alone;
     * released there, it touches no item */
    ev.data.mouse.point  = POINT(2, 2 + cell_h * (int) NELEMS(gridview_test_labels));
    ev.data.mouse.button = wuss_BUTTON_ADJUST;
    if (!wuss_gridview_handle_event(gv, &ev, &gvrc)) goto GridViewFail;
    ev.data.mouse.action = wuss_MOUSE_UP;
    if (!wuss_gridview_handle_event(gv, &ev, &gvrc)) goto GridViewFail;
    if (wuss_gridview_selected_count(gv) != 2 ||
        !wuss_gridview_is_selected(gv, 0) ||
        !wuss_gridview_is_selected(gv, 1)) goto GridViewFail;

    /* SELECT on empty space clears the selection */
    ev.data.mouse.action = wuss_MOUSE_DOWN;
    ev.data.mouse.button = wuss_BUTTON_SELECT;
    if (!wuss_gridview_handle_event(gv, &ev, &gvrc)) goto GridViewFail;
    if (wuss_gridview_is_selected(gv, 0) ||
        wuss_gridview_is_selected(gv, 1)) goto GridViewFail;

    /* dragged up to item 1 and released, the band selects every item whose
     * label it touches: 1 to the last, not 0; a redraw draws it meanwhile */
    ev.data.mouse.action = wuss_MOUSE_MOVE;
    ev.data.mouse.point  = POINT(cell_w / 2, 2 + cell_h);
    if (!wuss_gridview_handle_event(gv, &ev, &gvrc)) goto GridViewFail;
    {
      wuss_event_t redraw;

      redraw.kind                = wuss_EVENT_REDRAW;
      redraw.data.redraw.scr     = &gvscr;
      redraw.data.redraw.content = &gvcontent;
      redraw.data.redraw.bounds  = &gvcontent;
      redraw.data.redraw.scroll  = POINT(0, 0);
      if (!wuss_gridview_handle_event(gv, &redraw, &gvrc)) goto GridViewFail;
    }
    ev.data.mouse.action = wuss_MOUSE_UP;
    if (!wuss_gridview_handle_event(gv, &ev, &gvrc)) goto GridViewFail;
    if (wuss_gridview_is_selected(gv, 0) ||
        !wuss_gridview_is_selected(gv, 1) ||
        wuss_gridview_selected_count(gv) != (int) NELEMS(gridview_test_labels) - 1)
      goto GridViewFail;

    /* a move after the release no longer stretches a band */
    ev.data.mouse.action = wuss_MOUSE_MOVE;
    if (wuss_gridview_handle_event(gv, &ev, &gvrc)) goto GridViewFail;
    wuss_gridview_clear_selection(gv);

    /* a press in item 0's padding misses it and starts a band: one across
     * only the padding selects nothing, one reaching the label selects it */
    ev.data.mouse.action = wuss_MOUSE_DOWN;
    ev.data.mouse.point  = POINT(2, 2);
    ev.data.mouse.button = wuss_BUTTON_SELECT;
    if (!wuss_gridview_handle_event(gv, &ev, &gvrc)) goto GridViewFail;
    ev.data.mouse.action = wuss_MOUSE_MOVE;
    ev.data.mouse.point  = POINT(cell_w - 2, 3);
    if (!wuss_gridview_handle_event(gv, &ev, &gvrc)) goto GridViewFail;
    ev.data.mouse.action = wuss_MOUSE_UP;
    if (!wuss_gridview_handle_event(gv, &ev, &gvrc)) goto GridViewFail;
    if (wuss_gridview_selected_count(gv) != 0) goto GridViewFail;
    ev.data.mouse.action = wuss_MOUSE_DOWN;
    ev.data.mouse.point  = POINT(2, 2);
    if (!wuss_gridview_handle_event(gv, &ev, &gvrc)) goto GridViewFail;
    ev.data.mouse.action = wuss_MOUSE_MOVE;
    ev.data.mouse.point  = GV_ON_LABEL(gvcell, 0);
    if (!wuss_gridview_handle_event(gv, &ev, &gvrc)) goto GridViewFail;
    ev.data.mouse.action = wuss_MOUSE_UP;
    if (!wuss_gridview_handle_event(gv, &ev, &gvrc)) goto GridViewFail;
    if (wuss_gridview_selected_count(gv) != 1 ||
        !wuss_gridview_is_selected(gv, 0)) goto GridViewFail;
    wuss_gridview_clear_selection(gv);

    /* a press and a move past the drag threshold offers the item to the drag
     * callback, once */
    wuss_gridview_set_drag(gv, gridview_test_drag);
    ev.data.mouse.point  = GV_ON_LABEL(gvcell, 1);
    ev.data.mouse.button = wuss_BUTTON_SELECT;
    ev.data.mouse.action = wuss_MOUSE_DOWN;
    (void) wuss_gridview_handle_event(gv, &ev, &gvrc);
    activated            = -1;
    ev.data.mouse.action = wuss_MOUSE_MOVE;
    ev.data.mouse.point.x += 1;
    (void) wuss_gridview_handle_event(gv, &ev, &gvrc);
    if (activated != -1) goto GridViewFail;
    ev.data.mouse.point.x += 30;
    (void) wuss_gridview_handle_event(gv, &ev, &gvrc);
    if (activated != 1) goto GridViewFail;
    activated = -1;
    (void) wuss_gridview_handle_event(gv, &ev, &gvrc);
    if (activated != -1) goto GridViewFail;

    /* leaving the window forgets a press */
    ev.data.mouse.action = wuss_MOUSE_DOWN;
    ev.data.mouse.point  = GV_ON_LABEL(gvcell, 1);
    (void) wuss_gridview_handle_event(gv, &ev, &gvrc);
    ev.kind = wuss_EVENT_POINTER_EXIT;
    (void) wuss_gridview_handle_event(gv, &ev, &gvrc);
    ev.kind              = wuss_EVENT_MOUSE;
    ev.data.mouse.action = wuss_MOUSE_MOVE;
    ev.data.mouse.point  = POINT(30, 2 + cell_h);
    (void) wuss_gridview_handle_event(gv, &ev, &gvrc);
    if (activated != -1) goto GridViewFail;
    wuss_gridview_set_drag(gv, NULL);

    /* select all, then clear */
    wuss_gridview_select_all(gv);
    if (wuss_gridview_selected_count(gv) != (int) NELEMS(gridview_test_labels))
      goto GridViewFail;
    wuss_gridview_clear_selection(gv);
    if (wuss_gridview_selected_count(gv) != 0) goto GridViewFail;

    /* select replaces the selection; out of range is ignored */
    wuss_gridview_select(gv, 1);
    wuss_gridview_select(gv, 2);
    if (wuss_gridview_selected_count(gv) != 1 ||
        wuss_gridview_is_selected(gv, 1) || !wuss_gridview_is_selected(gv, 2))
      goto GridViewFail;
    wuss_gridview_select(gv, -1);
    wuss_gridview_select(gv, (int) NELEMS(gridview_test_labels));
    if (!wuss_gridview_is_selected(gv, 2)) goto GridViewFail;

    /* SHIFT clicks act on the range from the last plain click, but only once
     * asked to */
    {
      static const struct
      {
        int           item;
        wuss_button_t button;
        int           shift;
        int           ranges;
        int           expect; /* selected items, as bits */
      }
      clicks[] =
      {
        { 0, wuss_BUTTON_SELECT, 0, 1, 1 },
        { 2, wuss_BUTTON_SELECT, 1, 0, 4 }, /* not asked to: a plain click */
        { 0, wuss_BUTTON_SELECT, 1, 1, 7 }, /* backwards from item 2 */
        { 1, wuss_BUTTON_SELECT, 1, 1, 6 }, /* same origin, shorter range */
        { 0, wuss_BUTTON_ADJUST, 0, 1, 7 },
        { 1, wuss_BUTTON_ADJUST, 1, 1, 4 }, /* deselects 0 and 1 only */
        { 1, wuss_BUTTON_ADJUST, 1, 1, 7 }, /* and selects them again */
        { 1, wuss_BUTTON_SELECT, 0, 1, 7 }, /* selected: moves the origin */
        { 2, wuss_BUTTON_SELECT, 1, 1, 6 }
      };

      int i, j, got;

      wuss_gridview_clear_selection(gv);
      ev.kind              = wuss_EVENT_MOUSE;
      ev.data.mouse.action = wuss_MOUSE_DOWN;
      for (i = 0; i < (int) NELEMS(clicks); i++)
      {
        wuss_gridview_set_ranges(gv, clicks[i].ranges);
        wuss_set_modifiers(gvwuss, clicks[i].shift ? wuss_KEY_MOD_SHIFT
                                                   : wuss_KEY_MOD_NONE);
        ev.data.mouse.point  = GV_ON_LABEL(gvcell, clicks[i].item);
        ev.data.mouse.button = clicks[i].button;
        if (!wuss_gridview_handle_event(gv, &ev, &gvrc)) goto GridViewFail;

        got = 0;
        for (j = 0; j < (int) NELEMS(gridview_test_labels); j++)
          if (wuss_gridview_is_selected(gv, j))
            got |= 1 << j;
        if (got != clicks[i].expect) goto GridViewFail;
      }
      wuss_set_modifiers(gvwuss, wuss_KEY_MOD_NONE);
      wuss_gridview_set_ranges(gv, 0);
      wuss_gridview_select(gv, 2);
    }

    /* arrows move the selection from item 2 in the one column: Up selects
     * only item 1; Down stops at the last item and Left at the column's
     * edge, both still consumed; a Ctrl chord is declined */
    ev.kind               = wuss_EVENT_KEY;
    ev.data.key.code      = wuss_KEY_UP;
    ev.data.key.modifiers = 0;
    if (!wuss_gridview_handle_event(gv, &ev, &gvrc)) goto GridViewFail;
    if (wuss_gridview_selected_count(gv) != 1 ||
        !wuss_gridview_is_selected(gv, 1)) goto GridViewFail;
    ev.data.key.code = wuss_KEY_DOWN;
    (void) wuss_gridview_handle_event(gv, &ev, &gvrc);
    if (!wuss_gridview_handle_event(gv, &ev, &gvrc)) goto GridViewFail;
    if (!wuss_gridview_is_selected(gv, 2)) goto GridViewFail;
    ev.data.key.code = wuss_KEY_LEFT;
    if (!wuss_gridview_handle_event(gv, &ev, &gvrc)) goto GridViewFail;
    if (!wuss_gridview_is_selected(gv, 2)) goto GridViewFail;
    ev.data.key.code      = wuss_KEY_UP;
    ev.data.key.modifiers = wuss_KEY_MOD_CTRL;
    if (wuss_gridview_handle_event(gv, &ev, &gvrc)) goto GridViewFail;
    if (!wuss_gridview_is_selected(gv, 2)) goto GridViewFail;

    /* Return activates and deselects item 2; with nothing selected it is
     * declined */
    activated             = -1;
    ev.data.key.code      = wuss_KEY_RETURN;
    ev.data.key.modifiers = 0;
    if (!wuss_gridview_handle_event(gv, &ev, &gvrc)) goto GridViewFail;
    if (activated != 2 || wuss_gridview_selected_count(gv) != 0)
      goto GridViewFail;
    if (wuss_gridview_handle_event(gv, &ev, &gvrc)) goto GridViewFail;
    wuss_gridview_select(gv, 2);
    wuss_gridview_clear_selection(gv);

    /* a changed item list re-measures the cell: dropping the long label
     * narrows it, bringing the label back widens it again */
    rc = wuss_gridview_set_count(gv, 2);
    if (rc != result_OK) goto GridViewFail;
    wuss_gridview_get_cell_size(gv, &gvcell);
    if (gvcell.w >= cell_w) goto GridViewFail;
    rc = wuss_gridview_set_count(gv, NELEMS(gridview_test_labels));
    if (rc != result_OK) goto GridViewFail;
    wuss_gridview_get_cell_size(gv, &gvcell);
    if (gvcell.w != cell_w) goto GridViewFail;
    if (wuss_gridview_set_count(gv, -1) != result_BAD_ARG) goto GridViewFail;

    /* a fixed cell size holds across a change of count; with three short
     * rows the rest of the window shows the background */
    {
      unsigned int    *px;
      unsigned int     plain;
      int              claimed;
      bitmap_t         glyph;
      unsigned int     glyph_px[4 * 4];
      wuss_gridview_t *glyph_gv;
      wuss_window_t   *glyph_win;
      box_t            glyph_content;

      px = (unsigned int *) gvpixels;

      wuss_gridview_set_cell_size(gv, SIZE2D(30, 10));
      rc = wuss_gridview_set_count(gv, NELEMS(gridview_test_labels));
      if (rc != result_OK) goto GridViewFail;
      wuss_gridview_get_cell_size(gv, &gvcell);
      if (gvcell.w != 30 ||
          wuss_gridview_get_columns(gv) != 1) goto GridViewFail;

      /* a full redraw paints the selected cell 0 unlike the plain cell 1,
       * truncating the long label to fit */
      wuss_gridview_select(gv, 0);
      gvscr.clip             = gvcontent;
      ev.kind                = wuss_EVENT_REDRAW;
      ev.data.redraw.scr     = &gvscr;
      ev.data.redraw.content = &gvcontent;
      ev.data.redraw.bounds  = &gvcontent;
      ev.data.redraw.scroll  = POINT(0, 0);
      if (!wuss_gridview_handle_event(gv, &ev, &gvrc)) goto GridViewFail;
      if (px[11 * 200 + 11] == px[21 * 200 + 11]) goto GridViewFail;
      plain = px[100 * 200 + 12];

      wuss_gridview_set_background(gv, colour_rgba(0xFF, 0x00, 0x00, 0xFF));
      if (!wuss_gridview_handle_event(gv, &ev, &gvrc)) goto GridViewFail;
      if (px[100 * 200 + 12] == plain) goto GridViewFail;
      wuss_gridview_clear_selection(gv);

      /* a draw callback replaces the cell drawing, and a clip over the
       * second row draws only item 1 */
      g.gridview_test_drawn = 0;
      activated           = -1;
      wuss_gridview_set_draw(gv, gridview_test_draw, 1);
      gvscr.clip = (box_t) BOX_POS_SIZE(10, 20, 40, 10);
      if (!wuss_gridview_handle_event(gv, &ev, &gvrc)) goto GridViewFail;
      if (g.gridview_test_drawn != 1 || activated != 1) goto GridViewFail;
      gvscr.clip = gvcontent;
      wuss_gridview_set_draw(gv, NULL, 1);

      /* a MENU click on an item, with nothing selected, selects it until
       * the menu closes unpicked; it is not consumed */
      ev.kind              = wuss_EVENT_MOUSE;
      ev.data.mouse.action = wuss_MOUSE_DOWN;
      ev.data.mouse.point  = GV_ON_LABEL(gvcell, 1);
      ev.data.mouse.button = wuss_BUTTON_MENU;
      if (wuss_gridview_handle_event(gv, &ev, &gvrc)) goto GridViewFail;
      if (wuss_gridview_selected_count(gv) != 1 ||
          !wuss_gridview_is_selected(gv, 1)) goto GridViewFail;
      ev.kind                    = wuss_EVENT_MENU_CLOSED;
      ev.data.menu_closed.picked = 0;
      (void) wuss_gridview_handle_event(gv, &ev, &gvrc);
      if (wuss_gridview_selected_count(gv) != 0) goto GridViewFail;

      /* after a pick the selection lasts until the next event, so the
       * menu's action still sees it */
      ev.kind              = wuss_EVENT_MOUSE;
      ev.data.mouse.action = wuss_MOUSE_DOWN;
      ev.data.mouse.point  = GV_ON_LABEL(gvcell, 1);
      ev.data.mouse.button = wuss_BUTTON_MENU;
      (void) wuss_gridview_handle_event(gv, &ev, &gvrc);
      ev.kind                    = wuss_EVENT_MENU_CLOSED;
      ev.data.menu_closed.picked = 1;
      (void) wuss_gridview_handle_event(gv, &ev, &gvrc);
      if (wuss_gridview_selected_count(gv) != 1) goto GridViewFail;
      ev.kind = wuss_EVENT_IDLE;
      (void) wuss_gridview_handle_event(gv, &ev, &gvrc);
      if (wuss_gridview_selected_count(gv) != 0) goto GridViewFail;

      /* with an existing selection a MENU click leaves it alone */
      wuss_gridview_select(gv, 0);
      ev.kind              = wuss_EVENT_MOUSE;
      ev.data.mouse.action = wuss_MOUSE_DOWN;
      ev.data.mouse.point  = GV_ON_LABEL(gvcell, 1);
      ev.data.mouse.button = wuss_BUTTON_MENU;
      (void) wuss_gridview_handle_event(gv, &ev, &gvrc);
      if (wuss_gridview_selected_count(gv) != 1 ||
          !wuss_gridview_is_selected(gv, 0)) goto GridViewFail;
      wuss_gridview_clear_selection(gv);

      /* an accepting drag callback starts a core drag; Escape cancels it */
      wuss_gridview_set_drag(gv, gridview_test_accept_drag);
      ev.data.mouse.button = wuss_BUTTON_SELECT;
      (void) wuss_gridview_handle_event(gv, &ev, &gvrc);
      ev.data.mouse.action = wuss_MOUSE_MOVE;
      ev.data.mouse.point.x += 30;
      (void) wuss_gridview_handle_event(gv, &ev, &gvrc);
      if (!wuss_is_dragging(gvwuss)) goto GridViewFail;
      rc = wuss_key(gvwuss, wuss_KEY_ESCAPE, wuss_KEY_MOD_NONE, &claimed);
      if (rc != result_OK || wuss_is_dragging(gvwuss)) goto GridViewFail;

      /* an ADJUST press deselects a selected item, but a drag of it selects
       * it again and keeps the rest of the selection */
      wuss_gridview_select_range(gv, 0, 2);
      ev.data.mouse.action = wuss_MOUSE_DOWN;
      ev.data.mouse.point  = GV_ON_LABEL(gvcell, 1);
      ev.data.mouse.button = wuss_BUTTON_ADJUST;
      (void) wuss_gridview_handle_event(gv, &ev, &gvrc);
      if (wuss_gridview_is_selected(gv, 1)) goto GridViewFail;
      ev.data.mouse.action = wuss_MOUSE_MOVE;
      ev.data.mouse.point.x += 30;
      (void) wuss_gridview_handle_event(gv, &ev, &gvrc);
      if (!wuss_is_dragging(gvwuss) || wuss_gridview_selected_count(gv) != 2 ||
          !wuss_gridview_is_selected(gv, 1))
        goto GridViewFail;
      (void) wuss_key(gvwuss, wuss_KEY_ESCAPE, wuss_KEY_MOD_NONE, &claimed);

      /* an ordered grid marks where dragged item 1 would land: above item 0,
       * below item 2, nowhere over itself or once the drag ends. The cells
       * are 10 tall from y=10, so those edges are rows 10 and 39 */
      {
        static const struct
        {
          int y;     /* pointer */
          int above; /* marker expected on row 10 */
          int below; /* marker expected on row 39 */
        }
        steps[] =
        {
          { 15, 1, 0 }, { 25, 0, 0 }, { 35, 0, 1 }, { 35, 0, 0 }
        };

        wuss_event_t  redraw;
        wuss_colour_t fg;
        unsigned int  top, bottom;
        int           i;

        /* the default theme's marker would be white on white */
        fg                = gvwuss->button.fg;
        gvwuss->button.fg = gvwuss->button.bg;

        redraw.kind               = wuss_EVENT_REDRAW;
        redraw.data.redraw.scr     = &gvscr;
        redraw.data.redraw.content = &gvcontent;
        redraw.data.redraw.bounds  = &gvcontent;
        redraw.data.redraw.scroll  = POINT(0, 0);
        wuss_gridview_clear_selection(gv);
        gvscr.clip = gvcontent;
        (void) wuss_gridview_handle_event(gv, &redraw, &gvrc);
        top    = px[10 * 200 + 10];
        bottom = px[39 * 200 + 10];

        wuss_gridview_set_ordered(gv, 1);
        ev.kind              = wuss_EVENT_MOUSE;
        ev.data.mouse.action = wuss_MOUSE_DOWN;
        ev.data.mouse.point  = GV_ON_LABEL(gvcell, 1);
        ev.data.mouse.button = wuss_BUTTON_SELECT;
        (void) wuss_gridview_handle_event(gv, &ev, &gvrc);
        ev.data.mouse.action = wuss_MOUSE_MOVE;
        ev.data.mouse.point.x += 30;
        (void) wuss_gridview_handle_event(gv, &ev, &gvrc);
        if (!wuss_is_dragging(gvwuss)) goto GridViewFail;

        for (i = 0; i < (int) NELEMS(steps); i++)
        {
          if (i == (int) NELEMS(steps) - 1)
            (void) wuss_key(gvwuss, wuss_KEY_ESCAPE, wuss_KEY_MOD_NONE,
                            &claimed);
          (void) wuss_mouse_move(gvwuss, POINT(20, steps[i].y), NULL);
          ev.kind = wuss_EVENT_IDLE;
          (void) wuss_gridview_handle_event(gv, &ev, &gvrc);
          gvscr.clip = gvcontent;
          (void) wuss_gridview_handle_event(gv, &redraw, &gvrc);
          if ((px[10 * 200 + 10] != top) != steps[i].above ||
              (px[39 * 200 + 10] != bottom) != steps[i].below)
            goto GridViewFail;
        }

        /* a selection lands as one, whichever of its items is dragged, and
         * nowhere over itself */
        wuss_gridview_select_range(gv, 0, 2);
        if (wuss_gridview_selected_count(gv) != 2 ||
            wuss_gridview_insertion(gv, 0, POINT(5, 25)) != 3 ||
            wuss_gridview_insertion(gv, 1, POINT(5, 25)) != 3 ||
            wuss_gridview_insertion(gv, 0, POINT(5, 15)) != -1)
          goto GridViewFail;
        wuss_gridview_select_range(gv, 1, 9);
        if (wuss_gridview_selected_count(gv) != 2 ||
            wuss_gridview_insertion(gv, 2, POINT(5, 5)) != 0)
          goto GridViewFail;

        /* ADJUST deselects the item it presses, which is then dragged alone */
        ev.kind              = wuss_EVENT_MOUSE;
        ev.data.mouse.action = wuss_MOUSE_DOWN;
        ev.data.mouse.point  = GV_ON_LABEL(gvcell, 1);
        ev.data.mouse.button = wuss_BUTTON_ADJUST;
        (void) wuss_gridview_handle_event(gv, &ev, &gvrc);
        ev.data.mouse.action = wuss_MOUSE_MOVE;
        ev.data.mouse.point.x += 30;
        (void) wuss_gridview_handle_event(gv, &ev, &gvrc);
        if (!wuss_is_dragging(gvwuss) ||
            wuss_gridview_selected_count(gv) != 1 ||
            !wuss_gridview_is_selected(gv, 1))
          goto GridViewFail;
        (void) wuss_key(gvwuss, wuss_KEY_ESCAPE, wuss_KEY_MOD_NONE, &claimed);

        wuss_gridview_set_ordered(gv, 0);
        gvwuss->button.fg = fg;
      }
      wuss_gridview_set_drag(gv, NULL);
      wuss_gridview_clear_selection(gv);

      /* a gridview window needs somewhere to return both handles */
      if (wuss_gridview_window_create(gvowner, NULL, "Grid", 1,
                                      gridview_test_item, 8, NULL, NULL, 0,
                                      NULL, &glyph_win) != result_NULL_ARG)
        goto GridViewFail;

      /* fitting three of the wide cells across the screen drops to the
       * columns that fit; glyphs draw above the labels */
      memset(glyph_px, 0xFF, sizeof(glyph_px));
      rc = bitmap_init(NULL, &glyph, SIZE2D(4, 4), pixelfmt_bgrx8888, 4 * 4,
                       NULL, glyph_px);
      if (rc != result_OK) goto GridViewFail;
      rc = wuss_gridview_window_create(gvowner, NULL, "Grid",
                                       NELEMS(gridview_test_labels),
                                       gridview_test_glyph_item, 8, NULL,
                                       &glyph, 0, &glyph_gv, &glyph_win);
      if (rc != result_OK) goto GridViewFail;
      wuss_gridview_fit_window(glyph_gv, 3, 1, NULL);
      wuss_window_get_content_bounds(glyph_win, &glyph_content);
      wuss_gridview_get_cell_size(glyph_gv, &gvcell);
      if (glyph_content.x1 - glyph_content.x0 < gvcell.w ||
          glyph_content.x1 > 200)
      {
        wuss_gridview_destroy(glyph_gv);
        goto GridViewFail;
      }

      gvscr.clip             = glyph_content;
      ev.kind                = wuss_EVENT_REDRAW;
      ev.data.redraw.scr     = &gvscr;
      ev.data.redraw.content = &glyph_content;
      ev.data.redraw.bounds  = &glyph_content;
      ev.data.redraw.scroll  = POINT(0, 0);
      if (!wuss_gridview_handle_event(glyph_gv, &ev, &gvrc))
      {
        wuss_gridview_destroy(glyph_gv);
        goto GridViewFail;
      }

      /* dragging an item with a glyph drags the glyph, not the cell */
      wuss_gridview_set_drag(glyph_gv, gridview_test_accept_drag);
      ev.kind              = wuss_EVENT_MOUSE;
      ev.data.mouse.action = wuss_MOUSE_DOWN;
      ev.data.mouse.point  = POINT(gvcell.w / 2, wuss_STD_GAP + 2);
      ev.data.mouse.button = wuss_BUTTON_SELECT;
      (void) wuss_gridview_handle_event(glyph_gv, &ev, &gvrc);
      ev.data.mouse.action = wuss_MOUSE_MOVE;
      ev.data.mouse.point.x += 30;
      (void) wuss_gridview_handle_event(glyph_gv, &ev, &gvrc);
      if (!wuss_is_dragging(gvwuss) || gvwuss->drag.draw == NULL ||
          gvwuss->drag.opaque != &glyph ||
          gvwuss->drag.size.w != 4 || gvwuss->drag.size.h != 4)
      {
        wuss_gridview_destroy(glyph_gv);
        goto GridViewFail;
      }
      rc = wuss_key(gvwuss, wuss_KEY_ESCAPE, wuss_KEY_MOD_NONE, &claimed);
      if (rc != result_OK || wuss_is_dragging(gvwuss))
      {
        wuss_gridview_destroy(glyph_gv);
        goto GridViewFail;
      }

      /* small icons put the glyph beside the label, so rows are shorter;
       * full info is a single column; both draw */
      wuss_gridview_get_cell_size(glyph_gv, &gvcell);
      cell_h = gvcell.h;
      wuss_gridview_set_mode(glyph_gv, wuss_GRIDVIEW_SMALL);
      wuss_gridview_get_cell_size(glyph_gv, &gvcell);
      ev.kind                = wuss_EVENT_REDRAW;
      ev.data.redraw.scr     = &gvscr;
      ev.data.redraw.content = &glyph_content;
      ev.data.redraw.bounds  = &glyph_content;
      ev.data.redraw.scroll  = POINT(0, 0);
      if (wuss_gridview_get_mode(glyph_gv) != wuss_GRIDVIEW_SMALL ||
          gvcell.h >= cell_h ||
          !wuss_gridview_handle_event(glyph_gv, &ev, &gvrc))
      {
        wuss_gridview_destroy(glyph_gv);
        goto GridViewFail;
      }
      wuss_gridview_set_mode(glyph_gv, wuss_GRIDVIEW_FULL);
      wuss_gridview_fit_window(glyph_gv, 3, 4, NULL);
      if (wuss_gridview_get_columns(glyph_gv) != 1 ||
          !wuss_gridview_handle_event(glyph_gv, &ev, &gvrc))
      {
        wuss_gridview_destroy(glyph_gv);
        goto GridViewFail;
      }

      wuss_gridview_destroy(glyph_gv);
      wuss_window_destroy(glyph_win);
    }

    /* the gridview's band autoscrolls, vertically only: an ADJUST press
     * below the rows, held below and right of the content, scrolls down at
     * once but never right; once released, it scrolls no more. The window's
     * task is not the gridview, so the press is handed to both */
    {
      point_t scroll;

      wuss_gridview_clear_selection(gv);
      if (wuss_window_set_doc(gvwin, SIZE2D(100, 300)) != result_OK) goto GridViewFail;
      wuss_window_set_scroll(gvwin, POINT(0, 0));
      wuss_mouse_click(gvwuss, POINT(gvcontent.x0 + 2, gvcontent.y0 + 50),
                       wuss_BUTTON_ADJUST, wuss_MOUSE_DOWN, NULL);
      if (!wuss_is_capturing(gvwuss)) goto GridViewFail;
      ev.kind              = wuss_EVENT_MOUSE;
      ev.data.mouse.action = wuss_MOUSE_DOWN;
      ev.data.mouse.point  = POINT(2, 50);
      ev.data.mouse.button = wuss_BUTTON_ADJUST;
      if (!wuss_gridview_handle_event(gv, &ev, &gvrc)) goto GridViewFail;
      wuss_mouse_move(gvwuss, POINT(gvcontent.x1 + 20, gvcontent.y1 + 20),
                      NULL);
      (void) wuss_idle(gvwuss);
      wuss_window_get_scroll(gvwin, &scroll);
      if (scroll.x != 0 || scroll.y <= 0) goto GridViewFail;
      wuss_mouse_click(gvwuss, POINT(gvcontent.x1 + 20, gvcontent.y1 + 20),
                       wuss_BUTTON_ADJUST, wuss_MOUSE_UP, NULL);
      ev.data.mouse.action = wuss_MOUSE_UP;
      if (!wuss_gridview_handle_event(gv, &ev, &gvrc)) goto GridViewFail;
      if (wuss_gridview_selected_count(gv) != 0) goto GridViewFail;
      wuss_window_set_scroll(gvwin, POINT(0, 0));
      (void) wuss_idle(gvwuss);
      wuss_window_get_scroll(gvwin, &scroll);
      if (scroll.x != 0 || scroll.y != 0) goto GridViewFail;
    }

    wuss_gridview_destroy(gv);

    /* a band starts one pixel square, stretches to either side of its
     * anchor, ignores moves once ended and keeps its final box; it draws
     * its outline only while active */
    {
      wuss_rubberband_t band;
      unsigned int     *px;
      unsigned int      edge, inside;
      colour_t          green;
      int               i;
      box_t             dirty;

      wuss_window_set_scroll(gvwin, POINT(0, 0));
      band.active = 0;
      wuss_rubberband_to(&band, gvwin, POINT(1, 1));
      if (band.active) goto GridViewFail;
      wuss_rubberband_start(&band, gvwin, POINT(5, 5));
      if (!band.active || band.box.x0 != 5 || band.box.y0 != 5 ||
          band.box.x1 != 6 || band.box.y1 != 6) goto GridViewFail;
      wuss_rubberband_to(&band, gvwin, POINT(2, 3));
      if (band.box.x0 != 2 || band.box.y0 != 3 ||
          band.box.x1 != 6 || band.box.y1 != 6) goto GridViewFail;
      /* a stretch dirties only the old and new outlines, never the inside */
      if (wuss_redraw_dirty(gvwuss) != result_OK) goto GridViewFail;
      wuss_rubberband_to(&band, gvwin, POINT(14, 24));
      if (band.box.x0 != 5 || band.box.y0 != 5 ||
          band.box.x1 != 15 || band.box.y1 != 25) goto GridViewFail;
      if (wuss_get_dirty_count(gvwuss) == 0) goto GridViewFail;
      for (i = 0; i < wuss_get_dirty_count(gvwuss); i++)
      {
        wuss_get_dirty(gvwuss, i, &dirty);
        if (dirty.x1 - dirty.x0 > 1 && dirty.y1 - dirty.y0 > 1)
          goto GridViewFail;
      }

      /* (5,5)-(15,25) in the work area is (15,15) 10x20 on screen */
      px                    = (unsigned int *) gvpixels;
      green                 = colour_rgba(0x00, 0xFF, 0x00, 0xFF);
      gvscr.clip            = gvcontent;
      ev.kind               = wuss_EVENT_REDRAW;
      ev.data.redraw.scr    = &gvscr;
      ev.data.redraw.bounds = &gvcontent;
      ev.data.redraw.scroll = POINT(0, 0);
      memset(gvpixels, 0, (size_t) rowbytes * 200);
      wuss_rubberband_draw(&band, &ev, green);
      edge   = px[15 * 200 + 15];
      inside = px[20 * 200 + 20];
      if (edge == 0 || px[34 * 200 + 24] != edge || inside != 0)
        goto GridViewFail;
      /* the outline is dashed: two on, two off along the top edge */
      if (px[15 * 200 + 16] != edge || px[15 * 200 + 17] != 0 ||
          px[15 * 200 + 18] != 0 || px[15 * 200 + 19] != edge)
        goto GridViewFail;

      wuss_rubberband_end(&band, gvwin);
      if (band.active || band.box.x1 != 15 || band.box.y1 != 25)
        goto GridViewFail;
      wuss_rubberband_to(&band, gvwin, POINT(1, 1));
      if (band.box.x0 != 5) goto GridViewFail;
      memset(gvpixels, 0, (size_t) rowbytes * 200);
      wuss_rubberband_draw(&band, &ev, green);
      if (px[15 * 200 + 15] != 0) goto GridViewFail;
    }

    reap_test_tasks();
    wuss_destroy(gvwuss);
    free(gvpixels);
    bmfont_destroy(gvfont);
    goto GridViewOK;

GridViewFail:
    printf("wuss_test: gridview check failed\n");
    return result_TEST_FAILED;
GridViewOK: ;
  }

  printf("test: wuss_tagcloud sorts, hit-tests and toggles\n");
  {
    static const wuss_tagcloud_tag_t tctags[] =
    {
      { "cherry", 9, 0 },
      { "apple",  5, 0 },
      { "Banana", 3, 0 }
    };

    const char             *tcfontfile;
    bmfont_t               *tcfont;
    screen_t                tcscr;
    bitmap_t                tcbm;
    void                   *tcpixels;
    wuss_t                 *tcwuss;
    wuss_font_desc_t        tcfdesc;
    test_task_t             tctc;
    wuss_task_t            *tcowner;
    wuss_window_t          *tcwin;
    wuss_tagcloud_t        *tc;
    wuss_tagcloud_options_t opts;
    wuss_event_t            ev;
    box_t                   tccontent;
    point_t                 first;
    int                     toggled;
    result_t                tcrc;

    tcfontfile = pathf("%s/resources/bmfonts/Tiny/Regular.png", resources);
    rc = bmfont_create(NULL, tcfontfile, &tcfont);
    if (rc != result_OK) goto TagCloudFail;

    tcpixels = malloc((size_t) rowbytes * 200);
    if (tcpixels == NULL) { rc = result_OOM; goto TagCloudFail; }
    rc = bitmap_init(NULL, &tcbm, SIZE2D(200, 200), pixelfmt_bgrx8888, rowbytes,
                     NULL, tcpixels);
    if (rc != result_OK) goto TagCloudFail;
    screen_for_bitmap(&tcscr, &tcbm);

    tcfdesc.font       = tcfont;
    tcfdesc.font_class = wuss_FONT_CLASS_NONE;
    tcfdesc.name       = NULL;
    rc = wuss_create(&tcscr, &tcfdesc, 1, NULL, 0, NULL, NULL, resources,
                     &tcwuss);
    if (rc != result_OK) goto TagCloudFail;

    memset(&tctc, 0, sizeof(tctc));
    tcowner = mk_task(tcwuss, test_handle, &tctc);
    if (tcowner == NULL) { rc = result_OOM; goto TagCloudFail; }

    tccontent = (box_t) BOX_POS_SIZE(10, 10, 150, 100);
    rc = wuss_window_create(tcowner, &tccontent, "TC", wuss_WINDOW_DEFAULT,
                            wuss_NO_BACKDROP, SIZE2D(150, 100), SIZE2D(0, 0),
                            &tcwin);
    if (rc != result_OK) goto TagCloudFail;

    toggled = -1;
    rc = wuss_tagcloud_create(tcwin, tagcloud_test_toggle, &toggled, &tc);
    if (rc != result_OK) goto TagCloudFail;
    rc = wuss_tagcloud_set_tags(tc, tctags, NELEMS(tctags));
    if (rc != result_OK) goto TagCloudFail;

    /* in a list the first tag in sort order sits at the top-left inset */
    first                = POINT(wuss_STD_GAP * 2 + 1, wuss_STD_GAP * 2 + 1);
    opts.display         = wuss_TAGCLOUD_DISPLAY_LIST;
    opts.sort            = wuss_TAGCLOUD_SORT_NAME;
    opts.selected_first  = 0;
    opts.scaling         = 1;
    wuss_tagcloud_set_options(tc, &opts);
    if (wuss_tagcloud_hit_test(tc, first) != 1) goto TagCloudFail;
    if (wuss_tagcloud_hit_test(tc, POINT(0, 0)) != -1) goto TagCloudFail;

    opts.sort = wuss_TAGCLOUD_SORT_COUNT;
    wuss_tagcloud_set_options(tc, &opts);
    if (wuss_tagcloud_hit_test(tc, first) != 0) goto TagCloudFail;

    wuss_tagcloud_set_highlight(tc, 2, 1);
    opts.selected_first = 1;
    wuss_tagcloud_set_options(tc, &opts);
    if (wuss_tagcloud_hit_test(tc, first) != 2) goto TagCloudFail;

    /* a click toggles the highlight off; the tag then sorts back. The
     * toggle callback's failure comes back through out_result. */
    memset(&ev, 0, sizeof(ev));
    ev.kind              = wuss_EVENT_MOUSE;
    ev.data.mouse.action = wuss_MOUSE_DOWN;
    ev.data.mouse.button = wuss_BUTTON_SELECT;
    ev.data.mouse.point  = first;
    if (!wuss_tagcloud_handle_event(tc, &ev, &tcrc) || toggled != 2)
      goto TagCloudFail;
    if (tcrc != result_BAD_ARG) goto TagCloudFail;
    if (wuss_tagcloud_hit_test(tc, first) != 0) goto TagCloudFail;

    /* the pointer is a pointing hand over a tag only */
    wuss_window_get_content_bounds(tcwin, &tccontent);
    wuss_mouse_move(tcwuss, POINT(tccontent.x0 + first.x,
                                  tccontent.y0 + first.y), NULL);
    ev.data.mouse.action = wuss_MOUSE_MOVE;
    (void) wuss_tagcloud_handle_event(tc, &ev, &tcrc);
    if (wuss_get_pointer_shape(tcwuss) != wuss_POINTER_SHAPE_POINT)
      goto TagCloudFail;
    ev.data.mouse.point = POINT(0, 0);
    (void) wuss_tagcloud_handle_event(tc, &ev, &tcrc);
    if (wuss_get_pointer_shape(tcwuss) != wuss_POINTER_SHAPE_ARROW)
      goto TagCloudFail;

    wuss_tagcloud_destroy(tc);

    reap_test_tasks();
    wuss_destroy(tcwuss);
    free(tcpixels);
    bmfont_destroy(tcfont);
    goto TagCloudOK;

TagCloudFail:
    printf("wuss_test: tagcloud check failed\n");
    return result_TEST_FAILED;
TagCloudOK: ;
  }

  printf("test: wuss_treeview wraps, collapses and draws\n");
  {
    /* depth-first; the root's label must not show */
    static const struct
    {
      int   parent;
      char *label;
    }
    tvlabels[] =
    {
      { -1, "root"         },
      {  0, "Camera"       },
      {  1, "Make"         },
      {  2, "Acorn"        },
      {  0, "one\r\ntwo\n" },
      {  0, NULL           }
    };

    static const int tvparents[] = { -1, 0, 1, 2, 0, 4 };

    /* clicks on labels, and the number of rows each leaves */
    static const struct
    {
      int                  row;
      wuss_button_t        button;
      wuss_key_modifiers_t modifiers;
      int                  nrows;
    }
    tvclicks[] =
    {
      { 0, wuss_BUTTON_SELECT, wuss_KEY_MOD_SHIFT, 3 }, /* A C c */
      { 0, wuss_BUTTON_SELECT, wuss_KEY_MOD_NONE,  4 }, /* A B C c */
      { 0, wuss_BUTTON_SELECT, wuss_KEY_MOD_NONE,  3 }, /* A C c */
      { 0, wuss_BUTTON_SELECT, wuss_KEY_MOD_SHIFT, 5 }, /* A B b C c */
      { 3, wuss_BUTTON_ADJUST, wuss_KEY_MOD_NONE,  2 }, /* A C */
      { 0, wuss_BUTTON_ADJUST, wuss_KEY_MOD_NONE,  4 }, /* A B b C */
      { 3, wuss_BUTTON_ADJUST, wuss_KEY_MOD_NONE,  3 }, /* A C c */
      { 0, wuss_BUTTON_ADJUST, wuss_KEY_MOD_SHIFT, 5 }, /* A B b C c */
      { 0, wuss_BUTTON_ADJUST, wuss_KEY_MOD_SHIFT, 2 }  /* A C */
    };

    const char      *tvfontfile;
    bmfont_t        *tvfont;
    screen_t         tvscr;
    bitmap_t         tvbm;
    void            *tvpixels;
    unsigned int    *px;
    wuss_t          *tvwuss;
    wuss_font_desc_t tvfdesc;
    test_task_t      tvtc;
    wuss_task_t     *tvowner;
    wuss_window_t   *tvwin;
    wuss_treeview_t *tv;
    ntree_t         *tvnodes[NELEMS(tvlabels)];
    wuss_event_t     ev;
    box_t            tvcontent;
    int              cell, base, i, x, y;
    tree_leaves_t    tvleaves;

    tvfontfile = pathf("%s/resources/bmfonts/Tiny/Regular.png", resources);
    rc = bmfont_create(NULL, tvfontfile, &tvfont);
    if (rc != result_OK) goto TreeViewFail;

    tvpixels = calloc(200, (size_t) rowbytes);
    if (tvpixels == NULL) { rc = result_OOM; goto TreeViewFail; }
    rc = bitmap_init(NULL, &tvbm, SIZE2D(200, 200), pixelfmt_bgrx8888, rowbytes,
                     NULL, tvpixels);
    if (rc != result_OK) goto TreeViewFail;
    screen_for_bitmap(&tvscr, &tvbm);

    tvfdesc.font       = tvfont;
    tvfdesc.font_class = wuss_FONT_CLASS_NONE;
    tvfdesc.name       = NULL;
    rc = wuss_create(&tvscr, &tvfdesc, 1, NULL, 0, NULL, NULL, resources,
                     &tvwuss);
    if (rc != result_OK) goto TreeViewFail;

    memset(&tvtc, 0, sizeof(tvtc));
    tvowner = mk_task(tvwuss, test_handle, &tvtc);
    if (tvowner == NULL) { rc = result_OOM; goto TreeViewFail; }

    tvcontent = (box_t) BOX_POS_SIZE(10, 30, 150, 120);
    rc = wuss_window_create(tvowner, &tvcontent, "TV", wuss_WINDOW_DEFAULT,
                            wuss_NO_BACKDROP, SIZE2D(150, 120), SIZE2D(0, 0),
                            &tvwin);
    if (rc != result_OK) goto TreeViewFail;

    rc = wuss_treeview_create(tvwin, &tv);
    if (rc != result_OK) goto TreeViewFail;

    for (i = 0; i < (int) NELEMS(tvlabels); i++)
    {
      rc = ntree_new(NULL, &tvnodes[i]);
      if (rc != result_OK) goto TreeViewFail;
      ntree_set_data(tvnodes[i], tvlabels[i].label);
      if (tvlabels[i].parent >= 0)
      {
        rc = ntree_append(tvnodes[tvlabels[i].parent], tvnodes[i]);
        if (rc != result_OK) goto TreeViewFail;
      }
    }
    rc = wuss_treeview_set_tree(tv, tvnodes[0]);
    if (rc != result_OK) goto TreeViewFail;
    ntree_delete(tvnodes[0]); /* the gadget has its own copy */

    /* six rows: one each, bar two for the label with a newline in it. The
     * trailing newline adds none, and the blank label still has its row. */
    cell = wuss__system_font_height(tvwuss) + wuss_STD_GAP;
    base = wuss_STD_GAP;
    if (tvwin->doc.h != 2 * base + 6 * cell) goto TreeViewFail;

    /* drawing marks the first expander's cell, and at the far left of the
     * third row only the line from Camera down to its next sibling */
    wuss_window_get_content_bounds(tvwin, &tvcontent);
    tvscr.clip = tvcontent;
    memset(&ev, 0, sizeof(ev));
    ev.kind                = wuss_EVENT_REDRAW;
    ev.data.redraw.scr     = &tvscr;
    ev.data.redraw.bounds  = &tvcontent;
    ev.data.redraw.content = &tvcontent;
    ev.data.redraw.scroll  = POINT(0, 0);
    wuss_treeview_set_highlight(tv, wuss_COLOUR_YELLOW);
    if (!wuss_treeview_handle_event(tv, &ev)) goto TreeViewFail;
    px = tvpixels;
    x  = tvcontent.x0 + base + cell / 2;
    y  = tvcontent.y0 + base + 2 * cell + cell / 2;
    if (px[y * 200 + x] == px[y * 200 + x - 1]) goto TreeViewFail;
    if (px[y * 200 + x + 1] != px[y * 200 + x - 1]) goto TreeViewFail;

    /* the task draws the three leaves, "Acorn" first, each one row tall */
    memset(&tvleaves, 0, sizeof(tvleaves));
    wuss_treeview_set_leaf_draw(tv, treeview_test_leaf, 40, &tvleaves);
    if (tvwin->doc.h != 2 * base + 5 * cell) goto TreeViewFail;
    if (!wuss_treeview_handle_event(tv, &ev)) goto TreeViewFail;
    if (tvleaves.count != 3 || tvleaves.first != 2) goto TreeViewFail;
    if (tvleaves.box.x0 != tvcontent.x0 + base + 3 * cell ||
        tvleaves.box.x1 != tvleaves.box.x0 + 40 ||
        tvleaves.box.y0 != tvcontent.y0 + base + 2 * cell ||
        tvleaves.box.y1 != tvleaves.box.y0 + cell) goto TreeViewFail;
    wuss_treeview_set_leaf_draw(tv, NULL, 0, NULL);

    /* a click on a leaf's label or connector does nothing */
    memset(&ev, 0, sizeof(ev));
    ev.kind              = wuss_EVENT_MOUSE;
    ev.data.mouse.action = wuss_MOUSE_DOWN;
    ev.data.mouse.button = wuss_BUTTON_SELECT;
    ev.data.mouse.point  = POINT(base + 3 * cell + 1, base + 2 * cell + 1);
    if (wuss_treeview_handle_event(tv, &ev)) goto TreeViewFail;
    ev.data.mouse.point  = POINT(base + 1, base + 3 * cell + 1);
    if (wuss_treeview_handle_event(tv, &ev)) goto TreeViewFail;

    /* collapsing Make hides Acorn; collapsing Camera hides Make too, and
     * expanding Camera again leaves Make collapsed */
    ev.data.mouse.point = POINT(base + cell + 1, base + cell + 1);
    if (!wuss_treeview_handle_event(tv, &ev)) goto TreeViewFail;
    if (tvwin->doc.h != 2 * base + 5 * cell) goto TreeViewFail;
    ev.data.mouse.point = POINT(base + 1, base + 1);
    if (!wuss_treeview_handle_event(tv, &ev)) goto TreeViewFail;
    if (tvwin->doc.h != 2 * base + 4 * cell) goto TreeViewFail;
    if (!wuss_treeview_handle_event(tv, &ev)) goto TreeViewFail;
    if (tvwin->doc.h != 2 * base + 5 * cell) goto TreeViewFail;

    wuss_treeview_expand_all(tv, 1);
    if (tvwin->doc.h != 2 * base + 6 * cell) goto TreeViewFail;
    wuss_treeview_expand_all(tv, 0);
    if (tvwin->doc.h != 2 * base + 4 * cell) goto TreeViewFail;

    /* expanding only Camera shows Make, still collapsed */
    wuss_treeview_expand(tv, 0, 1);
    if (tvwin->doc.h != 2 * base + 5 * cell) goto TreeViewFail;

    /* a full width counts the collapsed nodes, but the height does not */
    wuss_treeview_set_full_width(tv, 1);
    if (tvwin->doc.h != 2 * base + 5 * cell) goto TreeViewFail;
    i = tvwin->doc.w;
    wuss_treeview_expand_all(tv, 1);
    if (tvwin->doc.h != 2 * base + 6 * cell) goto TreeViewFail;
    if (tvwin->doc.w != i) goto TreeViewFail;
    wuss_treeview_set_full_width(tv, 0);

    /* a new background repaints the content's corner */
    i = (int) px[tvcontent.y0 * 200 + tvcontent.x0];
    wuss_treeview_set_background(tv, wuss_COLOUR_RED);
    memset(&ev, 0, sizeof(ev));
    ev.kind                = wuss_EVENT_REDRAW;
    ev.data.redraw.scr     = &tvscr;
    ev.data.redraw.bounds  = &tvcontent;
    ev.data.redraw.content = &tvcontent;
    if (!wuss_treeview_handle_event(tv, &ev)) goto TreeViewFail;
    if ((int) px[tvcontent.y0 * 200 + tvcontent.x0] == i) goto TreeViewFail;

    /* a tree of A (B (b)) and C (c), for clicks that change several nodes */
    for (i = 0; i < (int) NELEMS(tvparents); i++)
    {
      rc = ntree_new(NULL, &tvnodes[i]);
      if (rc != result_OK) goto TreeViewFail;
      ntree_set_data(tvnodes[i], "label");
      if (tvparents[i] >= 0)
      {
        rc = ntree_append(tvnodes[tvparents[i]], tvnodes[i]);
        if (rc != result_OK) goto TreeViewFail;
      }
    }
    rc = wuss_treeview_set_tree(tv, tvnodes[0]);
    if (rc != result_OK) goto TreeViewFail;
    ntree_delete(tvnodes[0]);

    memset(&ev, 0, sizeof(ev));
    ev.kind              = wuss_EVENT_MOUSE;
    ev.data.mouse.action = wuss_MOUSE_DOWN;
    for (i = 0; i < (int) NELEMS(tvclicks); i++)
    {
      ev.data.mouse.button    = tvclicks[i].button;
      ev.data.mouse.modifiers = tvclicks[i].modifiers;
      ev.data.mouse.point     = POINT(base + cell + 1,
                                      base + tvclicks[i].row * cell + 1);
      if (!wuss_treeview_handle_event(tv, &ev)) goto TreeViewFail;
      if (tvwin->doc.h != 2 * base + tvclicks[i].nrows * cell)
        goto TreeViewFail;
    }

    /* in a window one row tall, C stays in view as A collapses above it */
    wuss_treeview_expand_all(tv, 1);
    wuss_treeview_expand(tv, 3, 0);
    rc = wuss_window_resize(tvwin, SIZE2D(150, 2 * base + cell));
    if (rc != result_OK) goto TreeViewFail;
    wuss_window_set_scroll(tvwin, POINT(0, 3 * cell));
    ev.data.mouse.button    = wuss_BUTTON_ADJUST;
    ev.data.mouse.modifiers = wuss_KEY_MOD_NONE;
    ev.data.mouse.point     = POINT(base + 1, base + 3 * cell + 1);
    if (!wuss_treeview_handle_event(tv, &ev)) goto TreeViewFail;
    if (tvwin->doc.h != 2 * base + 3 * cell) goto TreeViewFail;
    if (tvwin->scroll.y != cell) goto TreeViewFail;

    /* a long label wraps, and unwraps when the window widens */
    rc = ntree_new(NULL, &tvnodes[0]);
    if (rc != result_OK) goto TreeViewFail;
    rc = ntree_new(NULL, &tvnodes[1]);
    if (rc != result_OK) goto TreeViewFail;
    ntree_set_data(tvnodes[1], "the quick brown fox jumps over");
    rc = ntree_append(tvnodes[0], tvnodes[1]);
    if (rc != result_OK) goto TreeViewFail;
    rc = wuss_window_resize(tvwin, SIZE2D(80, 100));
    if (rc != result_OK) goto TreeViewFail;
    rc = wuss_treeview_set_tree(tv, tvnodes[0]);
    if (rc != result_OK) goto TreeViewFail;
    ntree_delete(tvnodes[0]);
    if (tvwin->doc.h <= 2 * base + cell) goto TreeViewFail;
    rc = wuss_window_resize(tvwin, SIZE2D(180, 100));
    if (rc != result_OK) goto TreeViewFail;
    ev.kind = wuss_EVENT_OPEN;
    (void) wuss_treeview_handle_event(tv, &ev);
    if (tvwin->doc.h != 2 * base + cell) goto TreeViewFail;

    rc = wuss_treeview_set_tree(tv, NULL);
    if (rc != result_OK) goto TreeViewFail;

    wuss_treeview_destroy(tv);

    reap_test_tasks();
    wuss_destroy(tvwuss);
    free(tvpixels);
    bmfont_destroy(tvfont);
    goto TreeViewOK;

TreeViewFail:
    printf("wuss_test: treeview check failed\n");
    return result_TEST_FAILED;
TreeViewOK: ;
  }

  printf("test: wuss_nodeview's legend stays put when scrolled or resized\n");
  if (nodeview_test_legend(resources) != result_OK)
  {
    printf("wuss_test: nodeview legend check failed\n");
    return result_TEST_FAILED;
  }

  printf("test: wuss_treeview redraws only the rows that change\n");
  if (treeview_test_refresh() != result_OK)
  {
    printf("wuss_test: treeview refresh check failed\n");
    return result_TEST_FAILED;
  }

  printf("test: wuss_resize relays out a gridview window\n");
  {
    const char      *rlfontfile;
    bmfont_t        *rlfont;
    screen_t         rlscr, rlsmall;
    bitmap_t         rlbm, rlsmallbm;
    void            *rlpixels, *rlsmallpixels;
    wuss_t          *rlwuss;
    wuss_font_desc_t rlfdesc;
    wuss_task_t     *rlowner;
    wuss_window_t   *rlwin;
    wuss_gridview_t *rlgv;
    box_t            rlcontent, rlbounds;
    int              big_doc_w;
    int              min_w;

    rlfontfile = pathf("%s/resources/bmfonts/Tiny/Regular.png", resources);
    rc = bmfont_create(NULL, rlfontfile, &rlfont);
    if (rc != result_OK) goto RelayoutFail;

    rlpixels      = malloc((size_t) rowbytes * 300);
    rlsmallpixels = malloc((size_t) rowbytes * 100);
    if (rlpixels == NULL || rlsmallpixels == NULL) { rc = result_OOM; goto RelayoutFail; }
    rc = bitmap_init(NULL, &rlbm, SIZE2D(300, 300), pixelfmt_bgrx8888, rowbytes,
                     NULL, rlpixels);
    if (rc != result_OK) goto RelayoutFail;
    rc = bitmap_init(NULL, &rlsmallbm, SIZE2D(100, 100), pixelfmt_bgrx8888,
                     rowbytes, NULL, rlsmallpixels);
    if (rc != result_OK) goto RelayoutFail;
    screen_for_bitmap(&rlscr, &rlbm);
    screen_for_bitmap(&rlsmall, &rlsmallbm);

    rlfdesc.font       = rlfont;
    rlfdesc.font_class = wuss_FONT_CLASS_NONE;
    rlfdesc.name       = NULL;
    rc = wuss_create(&rlscr, &rlfdesc, 1, NULL, 0, NULL, NULL, resources,
                     &rlwuss);
    if (rc != result_OK) goto RelayoutFail;

    rlowner = mk_task(rlwuss, gridview_forward, NULL);
    if (rlowner == NULL) { rc = result_OOM; goto RelayoutFail; }

    rlbounds = (box_t) BOX_POS_SIZE(10, 10, 280, 200);
    rc = wuss_window_create(rlowner, &rlbounds, "RL", wuss_WINDOW_DEFAULT,
                            wuss_NO_BACKDROP, SIZE2D(280, 200),
                            SIZE2D(0, 0), &rlwin);
    if (rc != result_OK) goto RelayoutFail;

    rc = wuss_gridview_create(rlwin, NELEMS(gridview_test_labels),
                              gridview_test_item, 8, NULL, NULL, &rlgv);
    if (rc != result_OK) goto RelayoutFail;
    g.gridview_forward_target = rlgv; /* events now reach the gridview */

    big_doc_w = rlwin->doc.w;
    min_w     = wuss_gridview_width_for_columns(rlgv, 1);

    /* a smaller screen shrinks the window to it, the gridview rewraps to
     * fit and the extent falls with the screen */
    rc = wuss_resize(rlwuss, &rlsmall);
    if (rc != result_OK) goto RelayoutFail;
    wuss_window_get_content_bounds(rlwin, &rlcontent);
    if (rlcontent.x1 > 100 || rlcontent.y1 > 100) goto RelayoutFail;
    if (rlwin->doc.w >= big_doc_w) goto RelayoutFail;
    if (wuss_gridview_get_columns(rlgv) < 1) goto RelayoutFail;
    if (rlwin->min_doc.w != min_w) goto RelayoutFail;

    /* a bigger screen raises the extent again so the window can be dragged
     * wider */
    rc = wuss_resize(rlwuss, &rlscr);
    if (rc != result_OK) goto RelayoutFail;
    if (rlwin->doc.w != big_doc_w) goto RelayoutFail;

    wuss_gridview_destroy(rlgv);
    g.gridview_forward_target = NULL;

    reap_test_tasks();
    wuss_destroy(rlwuss);
    free(rlpixels);
    free(rlsmallpixels);
    bmfont_destroy(rlfont);
    goto RelayoutOK;

RelayoutFail:
    printf("wuss_test: gridview relayout check failed\n");
    return result_TEST_FAILED;
RelayoutOK: ;
  }

  printf("test: wuss_nodeview_tidy lays nodes out in columns\n");
  {
    static const nodegraph_class_t ntsrc  = { "Src", 0, { 0 }, 0, NULL,
                                              NULL };
    static const nodegraph_class_t ntmid  = { "Mid", 1, { 0 }, 0, NULL,
                                              NULL };
    static const nodegraph_class_t ntsink = { "Sink", 2, { 0, 0 },
                                              nodegraph_NO_OUTPUT, NULL,
                                              NULL };

    wuss_task_t     *ntowner;
    box_t            ntbounds;
    wuss_window_t   *ntwin;
    nodegraph_t     *ntgraph;
    nodegraph_node_t a, b, c, d;
    wuss_nodeview_t *ntnv;
    int              xa, ya, xb, yb, xc, yc, xd, yd;
    wuss_event_t     ntev;
    result_t         ntrc;
    int              y;

    ntwin   = NULL;
    ntgraph = NULL;
    ntnv    = NULL;

    ntowner = mk_task(wuss, gridview_forward, NULL);
    if (ntowner == NULL) { rc = result_OOM; goto TidyFail; }

    ntbounds = (box_t) BOX_POS_SIZE(10, 10, 180, 180);
    rc = wuss_window_create(ntowner, &ntbounds, "NT", wuss_WINDOW_DEFAULT,
                            wuss_NO_BACKDROP, SIZE2D(180, 180),
                            SIZE2D(0, 0), &ntwin);
    if (rc != result_OK) goto TidyFail;

    /* a feeds b; b and d feed c's two inputs; all start piled at 300,300 */
    rc = nodegraph_create(NULL, &ntgraph);
    if (rc != result_OK) goto TidyFail;
    if (nodegraph_add(ntgraph, &ntsrc, NULL, 300, 300, &a) != result_OK ||
        nodegraph_add(ntgraph, &ntmid, NULL, 300, 300, &b) != result_OK ||
        nodegraph_add(ntgraph, &ntsink, NULL, 300, 300, &c) != result_OK ||
        nodegraph_add(ntgraph, &ntsrc, NULL, 300, 300, &d) != result_OK ||
        nodegraph_link(ntgraph, a, b, 0) != result_OK ||
        nodegraph_link(ntgraph, b, c, 0) != result_OK ||
        nodegraph_link(ntgraph, d, c, 1) != result_OK)
      goto TidyFail;

    rc = wuss_nodeview_create(ntwin, ntgraph, nodeview_test_activate,
                              nodeview_test_changed, NULL, &ntnv);
    if (rc != result_OK) goto TidyFail;
    rc = wuss_nodeview_tidy(ntnv);
    if (rc != result_OK) goto TidyFail;

    (void) nodegraph_get_pos(ntgraph, a, &xa, &ya);
    (void) nodegraph_get_pos(ntgraph, b, &xb, &yb);
    (void) nodegraph_get_pos(ntgraph, c, &xc, &yc);
    (void) nodegraph_get_pos(ntgraph, d, &xd, &yd);

    /* columns a | b d | c; a and b line up on c's first input; d, wanting
     * c's second, is pushed below b */
    if (!(xa < xb && xb == xd && xd < xc)) goto TidyFail;
    if (ya != yb || yb != yc) goto TidyFail;
    if (yd <= yb) goto TidyFail;
    if (wuss_nodeview_node_at(ntnv, POINT(xd + 1, yd + 1)) != d)
      goto TidyFail;
    if (wuss_nodeview_node_at(ntnv, POINT(xd + 1, yd - 1)) == b)
      goto TidyFail; /* no overlap */

    /* a double-click on a's body reaches activate, whose failure comes
     * back through out_result */
    memset(&ntev, 0, sizeof(ntev));
    ntev.kind              = wuss_EVENT_MOUSE;
    ntev.data.mouse.action = wuss_MOUSE_DOWN;
    ntev.data.mouse.point  = POINT(xa + 30, ya + 1);
    ntev.data.mouse.button = wuss_BUTTON_SELECT | wuss_BUTTON_DOUBLE;
    if (!wuss_nodeview_handle_event(ntnv, &ntev, &ntrc)) goto TidyFail;
    if (ntrc != result_BAD_ARG) goto TidyFail;

    /* a SELECT DOWN on b's input lifts the a-b link, and an UP there makes
     * it again; each reaches changed, whose failure comes back. The port's
     * height hangs on the font, so walk down b's left edge to find it. */
    ntev.data.mouse.button = wuss_BUTTON_SELECT;
    for (y = yb; y < yb + 80; y++)
    {
      ntev.data.mouse.action = wuss_MOUSE_DOWN;
      ntev.data.mouse.point  = POINT(xb, y);
      (void) wuss_nodeview_handle_event(ntnv, &ntev, &ntrc);
      if (ntrc != result_OK)
        break;
      ntev.data.mouse.action = wuss_MOUSE_UP;
      (void) wuss_nodeview_handle_event(ntnv, &ntev, &ntrc);
    }
    if (ntrc != result_NULL_ARG) goto TidyFail;
    if (nodegraph_source(ntgraph, b, 0) != nodegraph_NONE) goto TidyFail;
    /* the pointer grabs for as long as the drag lasts */
    if (ntwin->pointer_shape != wuss_POINTER_SHAPE_GRAB) goto TidyFail;
    ntev.data.mouse.action = wuss_MOUSE_UP;
    if (!wuss_nodeview_handle_event(ntnv, &ntev, &ntrc)) goto TidyFail;
    if (ntrc != result_NULL_ARG) goto TidyFail;
    if (nodegraph_source(ntgraph, b, 0) != a) goto TidyFail;

    /* it still does over the port just linked, but not over empty space, nor
     * does a hover there claim the event */
    if (ntwin->pointer_shape != wuss_POINTER_SHAPE_GRAB) goto TidyFail;
    ntev.data.mouse.action = wuss_MOUSE_MOVE;
    ntev.data.mouse.point  = POINT(0, 0);
    if (wuss_nodeview_handle_event(ntnv, &ntev, &ntrc)) goto TidyFail;
    if (ntwin->pointer_shape != wuss_POINTER_SHAPE_ARROW) goto TidyFail;

    /* place leaves a clear node alone, takes one off a node it covers, and
     * brings one back into the document. b's box holds its own top left, so
     * after the move the points round d's corner must not hit b. */
    (void) nodegraph_set_pos(ntgraph, d, 600, 500);
    if (wuss_nodeview_place(ntnv, d) != result_OK) goto TidyFail;
    (void) nodegraph_get_pos(ntgraph, d, &xd, &yd);
    if (xd != 600 || yd != 500) goto TidyFail;

    (void) nodegraph_set_pos(ntgraph, d, xb + 10, yb + 10);
    if (wuss_nodeview_place(ntnv, d) != result_OK) goto TidyFail;
    (void) nodegraph_get_pos(ntgraph, d, &xd, &yd);
    if (xd == xb + 10 && yd == yb + 10) goto TidyFail;
    if (xd < 0 || yd < 0) goto TidyFail;
    if (wuss_nodeview_node_at(ntnv, POINT(xd + 1, yd + 1)) != d ||
        wuss_nodeview_node_at(ntnv, POINT(xd + 30, yd - 1)) != nodegraph_NONE ||
        wuss_nodeview_node_at(ntnv, POINT(xb + 30, yb + 1)) != b)
      goto TidyFail;

    (void) nodegraph_set_pos(ntgraph, d, 5000, 5000);
    if (wuss_nodeview_place(ntnv, d) != result_OK) goto TidyFail;
    (void) nodegraph_get_pos(ntgraph, d, &xd, &yd);
    if (xd >= 1024 || yd >= 768) goto TidyFail;

    /* with snap on, a place, a tidy and a drag each end on the grid, still
     * clear of the other nodes */
    wuss_nodeview_set_snap(ntnv, 1);
    (void) nodegraph_set_pos(ntgraph, d, xb + 10, yb + 10);
    if (wuss_nodeview_place(ntnv, d) != result_OK) goto TidyFail;
    (void) nodegraph_get_pos(ntgraph, d, &xd, &yd);
    if (xd % 16 != 0 || yd % 16 != 0) goto TidyFail;
    if (wuss_nodeview_node_at(ntnv, POINT(xd + 1, yd + 1)) != d ||
        wuss_nodeview_node_at(ntnv, POINT(xd + 30, yd - 1)) != nodegraph_NONE ||
        wuss_nodeview_node_at(ntnv, POINT(xb + 30, yb + 1)) != b)
      goto TidyFail;

    if (wuss_nodeview_tidy(ntnv) != result_OK) goto TidyFail;
    (void) nodegraph_get_pos(ntgraph, b, &xb, &yb);
    (void) nodegraph_get_pos(ntgraph, d, &xd, &yd);
    if (xb % 16 != 0 || yb % 16 != 0 || xd != xb || yd % 16 != 0)
      goto TidyFail;
    if (yd <= yb || wuss_nodeview_node_at(ntnv, POINT(xd + 30, yd - 1)) !=
                    nodegraph_NONE)
      goto TidyFail;

    ntev.data.mouse.action = wuss_MOUSE_DOWN;
    ntev.data.mouse.point  = POINT(xd + 30, yd + 1);
    ntev.data.mouse.button = wuss_BUTTON_SELECT;
    if (!wuss_nodeview_handle_event(ntnv, &ntev, &ntrc)) goto TidyFail;
    ntev.data.mouse.action = wuss_MOUSE_MOVE;
    ntev.data.mouse.point  = POINT(xd + 30 + 9, yd + 1 + 39);
    if (!wuss_nodeview_handle_event(ntnv, &ntev, &ntrc)) goto TidyFail;
    ntev.data.mouse.action = wuss_MOUSE_UP;
    if (!wuss_nodeview_handle_event(ntnv, &ntev, &ntrc)) goto TidyFail;
    (void) nodegraph_get_pos(ntgraph, d, &xa, &ya);
    if (xa != xd + 16 || ya != yd + 32) goto TidyFail;

    if (wuss_nodeview_place(ntnv, nodegraph_NONE) != result_NOT_FOUND)
      goto TidyFail;

    wuss_nodeview_destroy(ntnv);
    nodegraph_destroy(ntgraph);
    wuss_window_destroy(ntwin);
    goto TidyOK;

TidyFail:
    printf("wuss_test: nodeview tidy check failed\n");
    wuss_nodeview_destroy(ntnv);
    nodegraph_destroy(ntgraph);
    goto Failure;
TidyOK: ;
  }

  printf("test: wuss_swatches hit-tests cells and misses gaps\n");
  {
    colour_t        swcolours[5];
    wuss_swatches_t sw;

    memset(swcolours, 0, sizeof(swcolours));

    /* 5 colours, roughly square: 3 columns of 10px cells, 2px gaps */
    sw.bbox     = (box_t) BOX_POS_SIZE(10, 20, 34, 22);
    sw.columns  = 0;
    sw.gap      = 2;
    sw.outline  = 0;
    sw.colours  = swcolours;
    sw.ncolours = 5;
    sw.selected = -1;

    if (wuss_swatches_hit_test(&sw, POINT(10, 20)) != 0 ||
        wuss_swatches_hit_test(&sw, POINT(19, 29)) != 0 ||
        wuss_swatches_hit_test(&sw, POINT(20, 20)) != -1 || /* gap */
        wuss_swatches_hit_test(&sw, POINT(22, 20)) != 1 ||
        wuss_swatches_hit_test(&sw, POINT(22, 32)) != 4 || /* row 1 */
        wuss_swatches_hit_test(&sw, POINT(34, 32)) != -1 || /* no 6th */
        wuss_swatches_hit_test(&sw, POINT(9, 20)) != -1 ||
        wuss_swatches_hit_test(&sw, POINT(10, 42)) != -1)
    {
      printf("wuss_test: swatches hit-test failed\n");
      return result_TEST_FAILED;
    }
  }

  wuss_fixture_close(&fixture);

  return result_TEST_PASSED;

Failure:
  printf("wuss_gadget_test: failed (rc=0x%X)\n", rc);
  wuss_fixture_close(&fixture);

  return result_TEST_FAILED;
}

#else

result_t wuss_gadget_test(const char *resources)
{
  NOT_USED(resources);
  return result_TEST_PASSED;
}

#endif
