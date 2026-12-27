/* wuss/gadget/nodeview.h -- a node graph editor on a caller's window */

/**
 * \file nodeview.h
 *
 * A wuss gadget: draws a DPTLib node graph (see datastruct/nodegraph.h) on a
 * caller's window and edits its layout and links. The task must forward
 * wuss_EVENT_REDRAW and wuss_EVENT_MOUSE to \ref wuss_nodeview_handle_event.
 *
 * Each node is a rounded box titled with its class name and numbered, at the
 * title's right, by its handle plus one, which the graph never reuses, its
 * input ports as discs on its left edge and its output port on its right; a
 * sink (output type nodegraph_NO_OUTPUT) has none. Its body can name its
 * inputs, input i being level with line i, and list its settings; see \ref
 * wuss_nodeview_set_describe. Links are straight lines from output to input.
 * Ports and links can be coloured by type; see \ref
 * wuss_nodeview_set_type_colours, and a legend can name the types; see \ref
 * wuss_nodeview_set_legend. Behind them all is a grid, which nodes can snap
 * to; see \ref wuss_nodeview_set_snap.
 *
 * SELECT on a node selects it and drags it about. SELECT on an output port
 * drags out a link, made when released over an input port of the same type;
 * SELECT on a linked input port lifts its link off, to drop elsewhere or
 * nowhere. A double-click on a node calls the activate callback. SELECT on
 * empty space clears the selection. The gadget sets the window's pointer
 * shape, a grab during a drag and over what can be dragged.
 *
 * The gadget never adds or removes nodes; the task does that, then calls
 * \ref wuss_nodeview_refresh. It does not evaluate the graph either: the
 * changed callback tells the task when links changed.
 *
 * Built only when WUSS_GADGETS is defined.
 */

#ifndef WUSS_GADGET_NODEVIEW_H
#define WUSS_GADGET_NODEVIEW_H

#ifdef __cplusplus
extern "C"
{
#endif

#include <stddef.h>

#include "base/result.h"
#include "datastruct/nodegraph.h"
#include "framebuf/colour.h"

#include "wuss/task.h"
#include "wuss/window.h"

/* ----------------------------------------------------------------------- */

/** Opaque handle: the gadget's state and selection. */
typedef struct wuss_nodeview wuss_nodeview_t;

/**
 * Activate callback: the user double-clicked a node.
 *
 * \param[in] nodeview The gadget.
 * \param[in] node     The node.
 * \param[in] opaque   As passed to \ref wuss_nodeview_create.
 * \return \ref result_OK, or a failure, which \ref
 *         wuss_nodeview_handle_event passes back to the task.
 */
typedef result_t (wuss_nodeview_activate_fn_t)(wuss_nodeview_t *nodeview,
                                               nodegraph_node_t node,
                                               void            *opaque);

/**
 * Changed callback: the user made or broke a link, so the graph wants
 * evaluating.
 *
 * \param[in] nodeview The gadget.
 * \param[in] opaque   As passed to \ref wuss_nodeview_create.
 * \return \ref result_OK, or a failure, which \ref
 *         wuss_nodeview_handle_event passes back to the task.
 */
typedef result_t (wuss_nodeview_changed_fn_t)(wuss_nodeview_t *nodeview,
                                              void            *opaque);

/**
 * Describe callback: fill one line of a node's body, with the label at the
 * left and the value at the right. Input i is level with line i, so give a
 * line naming each input first, then the settings. Called with line 0, 1,
 * ... until it returns 0, and again whenever the node is laid out or drawn,
 * so it must be cheap.
 *
 * \param[in]  nodeview The gadget.
 * \param[in]  node     The node.
 * \param[in]  line     Line number, from 0.
 * \param[out] label    Filled with the line's label, or "" for none.
 * \param[out] value    Filled with the line's value, or "" for none.
 * \param[in]  size     Bytes in each of \p label and \p value.
 * \param[in]  opaque   As passed to \ref wuss_nodeview_create.
 * \return 1 if the line was filled, 0 if the node has no such line.
 */
typedef int (wuss_nodeview_describe_fn_t)(wuss_nodeview_t *nodeview,
                                          nodegraph_node_t node,
                                          int              line,
                                          char            *label,
                                          char            *value,
                                          size_t           size,
                                          void            *opaque);

/* ----------------------------------------------------------------------- */

/**
 * Create a node view of \p graph on \p window, with nothing selected. Sets
 * the window's document extent.
 *
 * \param[in]  window   Window to draw on.
 * \param[in]  graph    Graph to show and edit. Must outlive the gadget.
 * \param[in]  activate Called on a double-click on a node, or NULL.
 * \param[in]  changed  Called when the user changes a link, or NULL.
 * \param[in]  opaque   Passed back to the callbacks.
 * \param[out] out      Filled with the new handle on success.
 * \return \ref result_OK, \ref result_NULL_ARG or \ref result_OOM.
 */
result_t wuss_nodeview_create(wuss_window_t               *window,
                              nodegraph_t                 *graph,
                              wuss_nodeview_activate_fn_t *activate,
                              wuss_nodeview_changed_fn_t  *changed,
                              void                        *opaque,
                              wuss_nodeview_t            **out);

/**
 * Free a node view. Safe to pass NULL. The graph is left alone.
 *
 * \param[in] doomed Handle to free, or NULL.
 */
void wuss_nodeview_destroy(wuss_nodeview_t *doomed);

/**
 * Offer an event from the task's own handler.
 *
 * \param[in]  nodeview   Handle.
 * \param[in]  event      The event, of any kind.
 * \param[out] out_result Receives \ref result_OK, or the activate or changed
 *                        callback's failure.
 * \return 1 if the event was consumed, else 0. MENU clicks are never
 *         consumed, so the task can open its menu.
 */
int wuss_nodeview_handle_event(wuss_nodeview_t    *nodeview,
                               const wuss_event_t *event,
                               result_t           *out_result);

/**
 * Redraw after the task changed the graph, e.g. added or removed a node.
 * Drops the selection if its node has gone.
 *
 * \param[in] nodeview Handle.
 */
void wuss_nodeview_refresh(wuss_nodeview_t *nodeview);

/**
 * Lay the graph out again in columns, data flowing left to right. A node
 * that feeds nothing goes in the rightmost column; every other node goes one
 * column left of the leftmost node it feeds, at the height that lines its
 * output up with the inputs it feeds. Nodes in a column never overlap.
 *
 * \param[in] nodeview Handle.
 * \return \ref result_OK or \ref result_OOM.
 */
result_t wuss_nodeview_tidy(wuss_nodeview_t *nodeview);

/**
 * Move a node, e.g. one just added, to the place nearest its own where it is
 * inside the document and clear of every other node. It stays put if it is
 * clear already, or if the document has no room.
 *
 * \param[in] nodeview Handle.
 * \param[in] node     Node to move.
 * \return \ref result_OK, \ref result_NOT_FOUND or \ref result_OOM.
 */
result_t wuss_nodeview_place(wuss_nodeview_t *nodeview,
                             nodegraph_node_t node);

/**
 * \param[in] nodeview Handle.
 * \return The selected node, or nodegraph_NONE.
 */
nodegraph_node_t wuss_nodeview_get_selected(const wuss_nodeview_t *nodeview);

/**
 * Find the node under a point, as SELECT would, e.g. to open a menu for the
 * node under a MENU click.
 *
 * \param[in] nodeview Handle.
 * \param[in] p        Point in window-local content (document) coordinates,
 *                     as a wuss_EVENT_MOUSE's point.
 * \return The topmost node whose box or ports contain p, or nodegraph_NONE.
 */
nodegraph_node_t wuss_nodeview_node_at(const wuss_nodeview_t *nodeview,
                                       point_t                p);

/**
 * Select a node, or nodegraph_NONE for none.
 *
 * \param[in] nodeview Handle.
 * \param[in] node     Node to select.
 */
void wuss_nodeview_select(wuss_nodeview_t *nodeview, nodegraph_node_t node);

/**
 * Choose whether a node that a drag, \ref wuss_nodeview_tidy or \ref
 * wuss_nodeview_place moves lands with its top left on the background's
 * grid. Off at first. Changing it moves nothing.
 *
 * \param[in] nodeview Handle.
 * \param[in] snap     Non-zero to snap to the grid.
 */
void wuss_nodeview_set_snap(wuss_nodeview_t *nodeview, int snap);

/**
 * Colour ports and links by port type: a port or link of type t is drawn in
 * colours[t]. Types outside 0..ncolours-1 use the default colour.
 *
 * \param[in] nodeview Handle.
 * \param[in] colours  Colours indexed by port type, or NULL for none. Must
 *                     outlive the gadget, or be replaced first.
 * \param[in] ncolours Number of colours.
 */
void wuss_nodeview_set_type_colours(wuss_nodeview_t *nodeview,
                                    const colour_t  *colours,
                                    int              ncolours);

/**
 * Show a legend at the window's bottom left, which stays there as the graph
 * scrolls: names[t] beside a sample of a link of type t, for each type t
 * from 0. The gadget draws it as the window's overlay, see \ref
 * wuss_window_set_overlay. Clicks go through it to the graph.
 *
 * \param[in] nodeview Handle.
 * \param[in] names    Names indexed by port type, or NULL for no legend.
 *                     Must outlive the gadget, or be replaced first.
 * \param[in] nnames   Number of names.
 */
void wuss_nodeview_set_legend(wuss_nodeview_t   *nodeview,
                              const char *const *names,
                              int                nnames);

/**
 * Show each node's settings in its body, as lines from \p describe; the body
 * grows to fit them. Call \ref wuss_nodeview_refresh after the settings
 * change.
 *
 * \param[in] nodeview Handle.
 * \param[in] describe Fills a node's lines, or NULL for none.
 */
void wuss_nodeview_set_describe(wuss_nodeview_t             *nodeview,
                                wuss_nodeview_describe_fn_t *describe);

#ifdef __cplusplus
}
#endif

#endif /* WUSS_GADGET_NODEVIEW_H */
