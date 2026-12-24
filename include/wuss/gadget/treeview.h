/* wuss/gadget/treeview.h -- a collapsible tree of text on a caller's window */

/**
 * \file treeview.h
 *
 * A wuss gadget: a tree of text labels drawn on a caller's window, one node
 * below another, with connecting lines. Ported from PrivateEye's AppEngine
 * treeview gadget.
 *
 * A node with children has an expander box. A click on the box or the label
 * expands or collapses the node. SELECT acts on that node only, and its
 * descendants keep their own state. Shift-SELECT includes all its
 * descendants. ADJUST also collapses the node's siblings. Shift-ADJUST acts
 * on every node at the same depth in the tree. The clicked row stays where
 * it is on screen if the extent allows.
 *
 * Labels wrap to the window's visible width and may contain newlines.
 *
 * The gadget owns no icons and draws the tree itself, so the task must
 * forward wuss_EVENT_REDRAW, wuss_EVENT_MOUSE, wuss_EVENT_OPEN and
 * wuss_EVENT_RELAYOUT to \ref wuss_treeview_handle_event. The gadget sets
 * the window's document extent to match the visible nodes. Its width can
 * cover the whole tree instead (see \ref wuss_treeview_set_full_width).
 *
 * Built only when WUSS_GADGETS is defined.
 */

#ifndef WUSS_GADGET_TREEVIEW_H
#define WUSS_GADGET_TREEVIEW_H

#ifdef __cplusplus
extern "C"
{
#endif

#include "base/result.h"
#include "datastruct/ntree.h"
#include "framebuf/colour.h"
#include "framebuf/screen.h"
#include "geom/box.h"

#include "wuss/window.h"
#include "wuss/wuss.h"

/* ----------------------------------------------------------------------- */

/** Opaque handle: the gadget's nodes and layout. */
typedef struct wuss_treeview wuss_treeview_t;

/**
 * Draw a node with no children in place of its label. What it draws must not
 * depend on where \p box is, as expanding or collapsing a node moves the
 * pixels of the rows below it without drawing them again.
 *
 * \param[in] treeview Handle.
 * \param[in] scr      Screen to draw to.
 * \param[in] index    The node's position in a depth-first walk of the tree
 *                     given to \ref wuss_treeview_set_tree, counting from 0
 *                     at the first node after the root.
 * \param[in] box      Where to draw, in screen coordinates: one row tall and
 *                     as wide as was asked for.
 * \param[in] fg       Text colour.
 * \param[in] bg       Background colour, which is already filled in.
 * \param[in] opaque   As passed to \ref wuss_treeview_set_leaf_draw.
 */
typedef void (wuss_treeview_leaf_fn_t)(wuss_treeview_t *treeview,
                                       screen_t        *scr,
                                       int              index,
                                       const box_t     *box,
                                       colour_t         fg,
                                       colour_t         bg,
                                       void            *opaque);

/* ----------------------------------------------------------------------- */

/**
 * Create an empty treeview on \p window.
 *
 * \param[in]  window Window to draw the tree on.
 * \param[out] out    Filled with the new handle on success.
 * \return \ref result_OK, \ref result_NULL_ARG if \p out or \p window is
 *         NULL, or \ref result_OOM.
 */
result_t wuss_treeview_create(wuss_window_t *window, wuss_treeview_t **out);

/**
 * Free a treeview. Safe to pass NULL.
 *
 * \param[in] doomed Handle to free, or NULL.
 */
void wuss_treeview_destroy(wuss_treeview_t *doomed);

/**
 * Replace the tree, copying it. Every node starts expanded. Reflows and
 * redraws.
 *
 * Each node's data is its label, a NUL-terminated string; NULL gives a blank
 * label. The root is a container only: it is not drawn, and its children are
 * the top level.
 *
 * \param[in] treeview Handle.
 * \param[in] tree     Root of the tree to show, or NULL to show nothing. The
 *                     caller keeps ownership.
 * \return \ref result_OK, or \ref result_OOM, which leaves the previous tree
 *         in place.
 */
result_t wuss_treeview_set_tree(wuss_treeview_t *treeview, ntree_t *tree);

/**
 * Set the colour the tree is drawn on. Redraws.
 *
 * \param[in] treeview Handle.
 * \param[in] colour   Background colour. The default is \ref
 *                     wuss_COLOUR_WINDOW.
 */
void wuss_treeview_set_background(wuss_treeview_t *treeview,
                                  wuss_colour_t    colour);

/**
 * Choose what the width of the window's document extent covers. The height
 * always fits the visible nodes. Reflows and redraws.
 *
 * \param[in] treeview Handle.
 * \param[in] full     Non-zero to fix the width at that of the whole tree
 *                     when expanded, whichever nodes are collapsed. Labels
 *                     then do not wrap to the window. Zero (the default) to
 *                     wrap labels to the window.
 */
void wuss_treeview_set_full_width(wuss_treeview_t *treeview, int full);

/**
 * Set the colour drawn behind the labels of nodes with no children. Redraws.
 *
 * \param[in] treeview Handle.
 * \param[in] colour   Background colour, or \ref wuss_NO_BACKGROUND (the
 *                     default) for none.
 */
void wuss_treeview_set_highlight(wuss_treeview_t *treeview,
                                 wuss_colour_t    colour);

/**
 * Have the task draw the nodes with no children, each one row tall. Reflows
 * and redraws. If \p width depends on the font, call this again on
 * wuss_EVENT_RELAYOUT.
 *
 * \param[in] treeview Handle.
 * \param[in] fn       Draws one node, or NULL (the default) to draw labels.
 * \param[in] width    Width of every such node in pixels.
 * \param[in] opaque   Passed to \p fn.
 */
void wuss_treeview_set_leaf_draw(wuss_treeview_t         *treeview,
                                 wuss_treeview_leaf_fn_t *fn,
                                 int                      width,
                                 void                    *opaque);

/**
 * Expand or collapse one node. Reflows and redraws the rows that change.
 *
 * \param[in] treeview Handle.
 * \param[in] index    The node's position, as for \ref
 *                     wuss_treeview_leaf_fn_t. Ignored if out of range.
 * \param[in] expanded Non-zero to expand, zero to collapse.
 */
void wuss_treeview_expand(wuss_treeview_t *treeview,
                          int              index,
                          int              expanded);

/**
 * Expand or collapse every node. Reflows and redraws the rows that change.
 *
 * \param[in] treeview Handle.
 * \param[in] expanded Non-zero to expand, zero to collapse.
 */
void wuss_treeview_expand_all(wuss_treeview_t *treeview, int expanded);

/**
 * Offer an event from the task's own handler.
 *
 * \param[in] treeview Handle.
 * \param[in] event    The event, of any kind.
 * \return 1 if the event was consumed, else 0. A REDRAW is consumed; a
 *         SELECT or ADJUST MOUSE DOWN is consumed when it hits the expander
 *         or label of a node with children.
 */
int wuss_treeview_handle_event(wuss_treeview_t    *treeview,
                               const wuss_event_t *event);

#ifdef __cplusplus
}
#endif

#endif /* WUSS_GADGET_TREEVIEW_H */
