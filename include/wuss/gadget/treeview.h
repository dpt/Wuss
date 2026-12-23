/* wuss/gadget/treeview.h -- a collapsible tree of text on a caller's window */

/**
 * \file treeview.h
 *
 * A wuss gadget: a tree of text labels drawn on a caller's window, one node
 * below another, with connecting lines. Ported from PrivateEye's AppEngine
 * treeview gadget.
 *
 * A node with children has an expander box. A SELECT or ADJUST click on it
 * collapses or expands the node. Labels wrap to the window's visible width
 * and may contain newlines.
 *
 * The gadget owns no icons and draws the tree itself, so the task must
 * forward wuss_EVENT_REDRAW, wuss_EVENT_MOUSE, wuss_EVENT_OPEN and
 * wuss_EVENT_RELAYOUT to \ref wuss_treeview_handle_event. The gadget sets
 * the window's document extent to match the visible nodes.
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

#include "wuss/window.h"
#include "wuss/wuss.h"

/* ----------------------------------------------------------------------- */

/** Opaque handle: the gadget's nodes and layout. */
typedef struct wuss_treeview wuss_treeview_t;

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
 * Set the colour drawn behind the labels of nodes with no children. Redraws.
 *
 * \param[in] treeview Handle.
 * \param[in] colour   Background colour, or \ref wuss_NO_BACKGROUND (the
 *                     default) for none.
 */
void wuss_treeview_set_highlight(wuss_treeview_t *treeview,
                                 wuss_colour_t    colour);

/**
 * Expand or collapse every node. Reflows and redraws.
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
 *         SELECT or ADJUST MOUSE DOWN is consumed when it hits an expander.
 */
int wuss_treeview_handle_event(wuss_treeview_t    *treeview,
                               const wuss_event_t *event);

#ifdef __cplusplus
}
#endif

#endif /* WUSS_GADGET_TREEVIEW_H */
