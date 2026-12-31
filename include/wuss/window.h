/* wuss/window.h -- wuss window API */

/**
 * \file window.h
 *
 * A Wuss window: creation, destruction, positioning, sizing and task
 * delegation of content drawing and mouse handling.
 */

#ifndef WUSS_WINDOW_H
#define WUSS_WINDOW_H

#ifdef __cplusplus
extern "C"
{
#endif

#include "base/result.h"
#include "geom/box.h"
#include "geom/point.h"
#include "geom/size.h"
#include "framebuf/screen.h"

#include "wuss/task.h"
#include "wuss/wuss.h"

/* ----------------------------------------------------------------------- */

/**
 * Create a window.
 *
 * Furniture (titlebar/outline) is added outside \p content, not carved out
 * of it: before clamping, the window's content area is exactly \p content,
 * and its on-screen footprint (see wuss_window_get_visible_bounds) is \p
 * content expanded outward by whatever furniture flags request. If that
 * footprint would then fall off the top or left edge of the screen, the
 * window (content included) is nudged right/down just enough to bring it
 * flush with the edge, so the titlebar/close icon stay reachable; a window
 * wider or taller than the screen keeps its top-left corner on-screen
 * instead. The bottom/right edges are not clamped.
 *
 * \param[in]  task    Owning task; the window is created on task's window
 *                     manager and delivers all its events to task's handle.
 *                     Immutable once set.
 * \param[in]  content Requested content-area bounds, screen space. Copied
 *                     in.
 * \param[in]  title   Titlebar label, or NULL for none. Copied in, truncated
 *                     if too long. Ignored if flags includes
 *                     wuss_WINDOW_NO_TITLEBAR.
 * \param[in]  flags   Appearance flags, e.g. wuss_WINDOW_CLOSE /
 *                     wuss_WINDOW_VSCROLL, OR'd together, or
 *                     wuss_WINDOW_DEFAULT for the default furniture.
 * \param[in]  bg      Content background, filled by Wuss before each redraw:
 *                     a flat colour or an 8x8 fill pattern (see
 *                     wuss_backdrop_t). Set its colour to wuss_NO_BACKGROUND
 *                     for the task to draw its own background (avoids a
 *                     redundant fill behind an opaque task). Any pattern is
 *                     phased to the window's scroll origin so it stays
 *                     locked to the content. Changeable later via
 *                     wuss_window_set_background.
 * \param[in]  doc     Virtual document extent, for the scrollbars' sausage
 *                     proportions; pass content's own width and height for a
 *                     window with nothing to scroll. Also the ceiling a
 *                     resize-drag or toggle-size will grow the content area
 *                     to.
 * \param[in]  min_doc Minimum content size a resize-drag or toggle-size will
 *                     shrink to. Pass (0,0) for the built-in floor. Clamped
 *                     to doc, and to the built-in floor, so it can never
 *                     make a window unusably small or larger than its
 *                     document.
 * \param[out] out     Newly created window. Becomes the frontmost window of
 *                     its stack: middle unless flags includes
 *                     wuss_WINDOW_STACK_TOP or wuss_WINDOW_STACK_BACK.
 * \return \ref result_OK on success, \ref result_WUSS_TOO_SMALL if content's
 *         width or height is not positive, \ref result_WUSS_BAD_COLOUR if
 *         any of bg's colours are out of range for the palette, \ref
 *         result_BAD_ARG if flags names both wuss_WINDOW_STACK_TOP and
 *         wuss_WINDOW_STACK_BACK, or another appropriate result code.
 */
result_t wuss_window_create(wuss_task_t        *task,
                            const box_t        *content,
                            const char         *title,
                            wuss_window_flags_t flags,
                            wuss_backdrop_t     bg,
                            size2d_t            doc,
                            size2d_t            min_doc,
                            wuss_window_t     **out);

/**
 * Create a window, letting Wuss choose its position.
 *
 * As wuss_window_create, but instead of a content box you pass just the
 * content size; Wuss places the window (furniture included) in the first
 * free screen region, packed towards the top-left, avoiding every shown
 * window at its current position so successive auto-placed windows tile
 * rather than stack. When no region is large enough the window is centred on
 * the screen (or pinned at the top-left if larger than the screen). See
 * wuss_window_create_at for other placements.
 *
 * \param[in]  task    Owning task, as wuss_window_create.
 * \param[in]  size    Requested content-area size. Width and height must
 *                     both be positive. Reduced to fit the placement area.
 * \param[in]  title   Titlebar label, as wuss_window_create.
 * \param[in]  flags   Appearance flags, as wuss_window_create.
 * \param[in]  bg      Content background, as wuss_window_create.
 * \param[in]  doc     Virtual document extent, as wuss_window_create.
 * \param[in]  min_doc Minimum content size, as wuss_window_create.
 * \param[out] out     Newly created window. Becomes the topmost window.
 * \return \ref result_OK on success, \ref result_WUSS_TOO_SMALL if size's
 *         width or height is not positive, \ref result_OOM if the layout
 *         tracker could not be created, or another result code from
 *         wuss_window_create.
 */
result_t wuss_window_create_placed(wuss_task_t        *task,
                                   size2d_t            size,
                                   const char         *title,
                                   wuss_window_flags_t flags,
                                   wuss_backdrop_t     bg,
                                   size2d_t            doc,
                                   size2d_t            min_doc,
                                   wuss_window_t     **out);

/**
 * Where an anchored window goes on the screen: one horizontal value OR'd
 * with one vertical value, e.g. wuss_ALIGN_TOP | wuss_ALIGN_RIGHT. Both axes
 * default to the centre, so 0 is centred on the screen.
 */
typedef enum wuss_align
{
  wuss_ALIGN_CENTRE = 0,      /**< Centred on both axes. */
  wuss_ALIGN_LEFT   = 1 << 0, /**< Against the left edge. */
  wuss_ALIGN_RIGHT  = 1 << 1, /**< Against the right edge. */
  wuss_ALIGN_TOP    = 1 << 2, /**< Against the top edge. */
  wuss_ALIGN_BOTTOM = 1 << 3  /**< Against the bottom edge. */
}
wuss_align_t;

/** Placement options for wuss_place_t, OR'd together. */
typedef enum wuss_place_flags
{
  /**
   * Try the first free screen region first, as wuss_window_create_placed;
   * the anchor or relative position is then only the fallback for when no
   * region is large enough. The region chosen is the one closest to the
   * corner of the placement area that align names (wuss_ALIGN_RIGHT and/or
   * wuss_ALIGN_BOTTOM), else the top-left, so the window opens nearest that
   * corner.
   */
  wuss_PLACE_SPARE            = 1 << 0,

  /**
   * Place within the whole screen rather than the safe area. The safe area
   * is the screen inset by 8 pixels at the left, top and right. At the
   * bottom it reaches 20 pixels down into the icon bar, so windows there
   * overlap the bar slightly, level with where icon bar menus open.
   */
  wuss_PLACE_IGNORE_SAFE_AREA = 1 << 1,

  /**
   * Open near the pointer: the base position centres the window on the
   * pointer in place of align's anchor, and with wuss_PLACE_SPARE the free
   * region chosen is the one closest to that position rather than the first
   * from a corner. A non-NULL relative_to still sets the base position.
   */
  wuss_PLACE_POINTER          = 1 << 2
}
wuss_place_flags_t;

/**
 * Where to open a window. A window too large for the placement area (the
 * safe area, or the screen with wuss_PLACE_IGNORE_SAFE_AREA) is first shrunk
 * to fit it. The footprint (furniture included) is then positioned at its
 * base position plus offset and clamped to lie within the area.
 *
 * The base position is the top-left of relative_to's footprint when
 * relative_to is non-NULL; otherwise, with wuss_PLACE_POINTER, the footprint
 * centred on the pointer; otherwise it is the area aligned to by align. A
 * zero-initialised wuss_place_t centres the window in the safe area.
 */
typedef struct wuss_place
{
  wuss_place_flags_t   flags;       /**< Placement options. */
  wuss_align_t         align;       /**< Anchor if relative_to is NULL. */
  const wuss_window_t *relative_to; /**< Place relative to, or NULL. */
  point_t              offset;      /**< Added to the base position. */
  box_t                extra;       /**< Space reserved beyond the left
                                     * (x0), top (y0), right (x1) and bottom
                                     * (y1) edges of the footprint, as for
                                     * toolbars attached once it is open. */
}
wuss_place_t;

/**
 * Create a window at a position described by \p place.
 *
 * As wuss_window_create_placed, but with the position chosen by \p place: in
 * a free region, at one of nine screen anchors, or relative to another
 * window. wuss_window_create_placed is this with place's flags set to
 * wuss_PLACE_SPARE and everything else zero.
 *
 * \param[in]  task    Owning task, as wuss_window_create.
 * \param[in]  place   Where to put the window; copied.
 * \param[in]  size    Requested content-area size. Width and height must
 *                     both be positive. Reduced to fit the placement area.
 * \param[in]  title   Titlebar label, as wuss_window_create.
 * \param[in]  flags   Appearance flags, as wuss_window_create.
 * \param[in]  bg      Content background, as wuss_window_create.
 * \param[in]  doc     Virtual document extent, as wuss_window_create.
 * \param[in]  min_doc Minimum content size, as wuss_window_create.
 * \param[out] out     Newly created window, as wuss_window_create.
 * \return \ref result_OK on success, \ref result_WUSS_TOO_SMALL if size's
 *         width or height is not positive, \ref result_OOM if the layout
 *         tracker could not be created, or another result code from
 *         wuss_window_create.
 */
result_t wuss_window_create_at(wuss_task_t        *task,
                               const wuss_place_t *place,
                               size2d_t            size,
                               const char         *title,
                               wuss_window_flags_t flags,
                               wuss_backdrop_t     bg,
                               size2d_t            doc,
                               size2d_t            min_doc,
                               wuss_window_t     **out);

/**
 * Move an open window to where \p place would open one of its current size,
 * as wuss_window_create_at. For a window resized to fit its content after
 * creation, so it is placed for the size it ends up.
 *
 * \param[in] window Window to move. It does not count as in the way of
 *                   itself when wuss_PLACE_SPARE looks for a free region.
 * \param[in] place  Where to put the window.
 * \return \ref result_OK on success, or \ref result_OOM if the layout
 *         tracker could not be created.
 */
result_t wuss_window_place(wuss_window_t      *window,
                           const wuss_place_t *place);

/**
 * Destroy a window. The forced, unvetoable teardown: fires no
 * wuss_EVENT_PRE_CLOSE / wuss_EVENT_CLOSE. Used by wuss_task_destroy, tests
 * and error paths. For the user close-icon path, which the task can veto,
 * see wuss_window_try_close.
 *
 * \param[in] doomed Window to destroy. NULL is a no-op.
 */
void wuss_window_destroy(wuss_window_t *doomed);

/**
 * Attempt to close a window, giving its task a chance to veto.
 *
 * Fires wuss_EVENT_PRE_CLOSE to the task; a non-OK return vetoes the close,
 * the window stays open and that result is returned. Otherwise fires
 * wuss_EVENT_CLOSE (while the window is still alive) and then destroys the
 * window as per wuss_window_destroy.
 *
 * This is the path the titlebar close icon takes.
 *
 * \param[in] window Window to close. NULL is a no-op returning \ref
 *                   result_OK.
 * \return \ref result_OK if the window was closed (or was NULL), else the
 *         non-OK result the task returned from wuss_EVENT_PRE_CLOSE.
 */
result_t wuss_window_try_close(wuss_window_t *window);

/**
 * Toggle a window between its normal and its full size, as a click on its
 * toggle-size icon does.
 *
 * \param[in] window Window to toggle. NULL, or a window created without
 *                   wuss_WINDOW_TOGGLE_SIZE, is a no-op.
 */
void wuss_window_toggle_size(wuss_window_t *window);

/**
 * Fetch the task that owns a window.
 *
 * \param[in] window Window to query.
 * \return The owning task. Never NULL.
 */
wuss_task_t *wuss_window_get_task(const wuss_window_t *window);

/**
 * Move a window, preserving its size.
 *
 * \param[in] window Window to move.
 * \param[in] p      New screen coordinate of the window's content top-left.
 */
void wuss_window_move(wuss_window_t *window, point_t p);

/**
 * Show or hide a window without destroying it.
 *
 * A hidden window keeps its z-order slot and all its state, but is not drawn
 * and not hit-tested: it neither occludes lower windows nor catches the
 * pointer. wuss_window_move still works while hidden, so a caller can park a
 * window off to one side and re-show it in position later. Toggling
 * visibility invalidates the window's footprint so the next redraw picks up
 * the change.
 *
 * Showing a hidden window always fires wuss_EVENT_PRE_SHOW to the task
 * first, whether the window is plain or a menu leaf (flagged or not). For a
 * plain window, or a menu leaf not flagged wuss_MENU_ITEM_PRE_OPEN, this
 * defaults to proceeding; the handler only needs to call
 * wuss_window_reveal_now to react before it shows. For a menu leaf flagged
 * wuss_MENU_ITEM_PRE_OPEN, the handler must call wuss_menu_open_window_now
 * synchronously to opt in -- not calling it leaves the window hidden. A
 * non-OK return from the handler is a genuine failure, not a veto. On a
 * successful reveal wuss_EVENT_SHOW follows. Hiding a visible window, and
 * any call that is a no-op (already in the requested state), fires nothing
 * and returns \ref result_OK.
 *
 * \param[in] window Window to show or hide.
 * \param[in] hidden Non-zero to hide, zero to show.
 * \return \ref result_OK on success or a no-op, else the non-OK result the
 *         task returned from wuss_EVENT_PRE_SHOW.
 */
result_t wuss_window_set_hidden(wuss_window_t *window, int hidden);

/**
 * Proceed with a pending wuss_EVENT_PRE_SHOW for a plain (non-menu) window:
 * opts in to revealing \p window. Must be called synchronously from within
 * the handler that received the event. For a menu leaf, call
 * wuss_menu_open_window_now instead.
 *
 * \param[in] window Window named by the pending wuss_EVENT_PRE_SHOW.
 * \return \ref result_OK on success, else an appropriate result code.
 */
result_t wuss_window_reveal_now(wuss_window_t *window);

/**
 * Resize a window's content area, preserving its top-left position. As
 * wuss_window_create does, the size is capped so the window fits the screen
 * from its top-left, except that it never drops below the minimum grabbable
 * size.
 *
 * While wuss_EVENT_RELAYOUT is being delivered the window instead moves left
 * and up as far as it needs to fit, and is capped only at the screen size.
 *
 * \param[in] window Window to resize.
 * \param[in] size   Requested content size; capped to the screen.
 * \return \ref result_OK on success, \ref result_WUSS_TOO_SMALL if size's
 *         width or height is not positive.
 */
result_t wuss_window_resize(wuss_window_t *window, size2d_t size);

/**
 * Set a window's virtual document extent, as wuss_window_create's doc
 * parameter. Changes the scrollbar sausage size and re-clamps the current
 * scroll offset to the new extent; the whole content area is invalidated so
 * the next redraw repaints against the new extent.
 *
 * \param[in] window Window whose document extent changed.
 * \param[in] doc    New virtual document extent.
 * \return \ref result_OK on success, \ref result_WUSS_TOO_SMALL if doc's
 *         width or height is not positive.
 */
result_t wuss_window_set_doc(wuss_window_t *window, size2d_t doc);

/**
 * Fetch a window's virtual document extent.
 *
 * \param[in]  window Window to query.
 * \param[out] doc    Filled in with the document extent.
 */
void wuss_window_get_doc(const wuss_window_t *window, size2d_t *doc);

/** Pass as a component of wuss_window_set_min_size to leave that axis as it
 * is. */
#define wuss_KEEP (-1)

/**
 * Set the smallest content size a resize-drag or toggle-size will shrink a
 * window to, as wuss_window_create's min_doc parameter. Either axis may be
 * left unchanged by passing \ref wuss_KEEP for it. The furniture's own
 * minimum still applies.
 *
 * \param[in] window Window to configure.
 * \param[in] min    Minimum content size; each component at least 0, or \ref
 *                   wuss_KEEP.
 * \return \ref result_OK, or \ref result_BAD_ARG if a component is below
 *         \ref wuss_KEEP.
 */
result_t wuss_window_set_min_size(wuss_window_t *window, size2d_t min);

/**
 * Fetch the largest content size this window could have on the current
 * screen if it were moved to fit: the whole screen less the window's own
 * outline, titlebar and scrollbar furniture. Floored at the built-in minimum
 * content size. Depends on the screen size and the furniture, so ask again
 * after wuss_EVENT_RELAYOUT rather than caching it.
 *
 * \param[in]  window Window to query.
 * \param[out] max    Filled with the largest content size.
 */
void wuss_window_get_max_content(const wuss_window_t *window, size2d_t *max);

/**
 * Move a window to one end of its own stack (see wuss_stack_t). It never
 * crosses into another stack: a middle window brought to front stays behind
 * every top window.
 *
 * \param[in] window Window to restack.
 * \param[in] reason wuss_ZORDER_FRONT or wuss_ZORDER_BACK.
 */
void wuss_window_restack(wuss_window_t *window, wuss_zorder_t reason);

/**
 * Whether a window is the frontmost visible window of its own stack (see
 * wuss_stack_t). A toolbar group counts as one window, so a window with its
 * toolbars and panes in front of it is still frontmost.
 *
 * \param[in] window Window to test.
 * \return Non-zero if frontmost, else zero. Zero if \p window is hidden.
 */
int wuss_window_is_front(const wuss_window_t *window);

/**
 * Count every window in all stacks, toolbars, panes and menus included.
 *
 * \param[in]  wuss    Window manager.
 * \param[out] total   All windows.
 * \param[out] visible Those not hidden. They may be off-screen or covered.
 */
void wuss_window_count(const wuss_t *wuss, int *total, int *visible);

/**
 * Move a window to the front of another stack (see wuss_stack_t). A no-op if
 * it is already in \p stack. A visible window repaints whatever its new
 * position uncovers or covers; a hidden one is only relinked.
 *
 * \param[in] window Window to move.
 * \param[in] stack  Destination stack.
 */
void wuss_window_set_stack(wuss_window_t *window, wuss_stack_t stack);

/**
 * Set or clear a window's wuss_WINDOW_TEXT flag, e.g. as a task enters or
 * leaves an edit mode. The pointer shape follows from the next
 * wuss_get_pointer_shape.
 *
 * \param[in] window Window to change.
 * \param[in] text   Non-zero to set the flag, zero to clear it.
 */
void wuss_window_set_text(wuss_window_t *window, int text);

/**
 * Set the pointer shape for a window's content, away from its icons. A task
 * whose content varies calls this from each wuss_MOUSE_MOVE, e.g. with
 * wuss_POINTER_SHAPE_GRAB over what can be dragged. Until the release of a
 * press on the content, wuss_POINTER_SHAPE_GRAB applies outside it too. The
 * pointer shape follows from the next wuss_get_pointer_shape.
 *
 * During a core drag (see wuss_drag_start) the shape is a grab everywhere,
 * unless the window that started the drag has wuss_POINTER_SHAPE_COPY or
 * wuss_POINTER_SHAPE_NO_ENTRY set, to show what a drop would do. Its task
 * sets these from wuss_EVENT_IDLE and clears them on wuss_EVENT_DRAG_END.
 *
 * \param[in] window Window to change.
 * \param[in] shape  Shape to give, or wuss_POINTER_SHAPE_ARROW (the initial
 *                   state) to leave it to the window's flags.
 */
void wuss_window_set_pointer(wuss_window_t       *window,
                             wuss_pointer_shape_t shape);

/**
 * Fetch a window's current visible (on-screen) bounds: its full footprint,
 * including any titlebar/outline furniture, not just its content area.
 *
 * \param[in]  window  Window to query.
 * \param[out] visible Filled in with the window's visible bounds.
 */
void wuss_window_get_visible_bounds(const wuss_window_t *window,
                                    box_t               *visible);

/**
 * Fetch a window's current content-area bounds, screen space (as requested
 * at creation, or adjusted by a subsequent move/resize; excludes any
 * titlebar/outline furniture). Useful for computing invalidation regions
 * outside of a redraw callback.
 *
 * \param[in]  window  Window to query.
 * \param[out] content Filled in with the window's content bounds.
 */
void wuss_window_get_content_bounds(const wuss_window_t *window,
                                    box_t               *content);

/**
 * Mark a region of a window's content as dirty, for the next
 * wuss_redraw_dirty call. Content changes are opaque to Wuss, so tasks must
 * call this themselves (e.g. the union of an animated element's old and new
 * positions).
 *
 * \param[in] window    Window whose content changed, or NULL to do nothing.
 * \param[in] local_box Region, in window-local content coordinates (as
 *                      passed to the task's mouse callback), or NULL to mark
 *                      the whole content area dirty.
 */
void wuss_window_invalidate(wuss_window_t *window, const box_t *local_box);

/** Mark a window's whole visible content rectangle as dirty -- not the
 * parts of the document scrolled out of view; use
 * wuss_window_invalidate_extent for that. Shorthand for
 * wuss_window_invalidate(window, NULL). */
#define wuss_window_invalidate_visible(window) \
  wuss_window_invalidate((window), NULL)

/**
 * Mark a window's whole virtual document extent as dirty, not just the part
 * currently on screen. wuss_window_invalidate_visible only covers the
 * visible content rectangle, which is enough when the document is no bigger
 * than the window; use this when a change touches the whole document (a
 * colour or theme swap, say) so every scroll position repaints correctly.
 * The extent is clipped to what is actually visible before anything is
 * queued.
 *
 * \param[in] window Window whose whole document changed, or NULL to do
 *                   nothing.
 */
void wuss_window_invalidate_extent(wuss_window_t *window);

/**
 * Set a window's scroll offset: the point in virtual content space that
 * appears at the content area's top-left. Larger offsets bring later content
 * into view. Invalidates the content area so the next redraw picks up the
 * new offset; the task's redraw callback is responsible for using the offset
 * (via wuss_window_get_scroll) to draw the right portion of its content.
 *
 * \param[in] window Window to scroll.
 * \param[in] p      New scroll offset.
 */
void wuss_window_set_scroll(wuss_window_t *window, point_t p);

/**
 * Fetch a window's current scroll offset.
 *
 * \param[in]  window Window to query.
 * \param[out] p      Filled in with the scroll offset.
 */
void wuss_window_get_scroll(const wuss_window_t *window, point_t *p);

/**
 * Scroll a window by an offset, clamped to its document extent, as a
 * scrollbar arrow click does. An axis the window has no scrollbar for stays
 * put.
 *
 * \param[in] window Window to scroll.
 * \param[in] delta  Change in scroll offset; positive brings later content
 *                   into view.
 */
void wuss_window_scroll_by(wuss_window_t *window, point_t delta);

/**
 * Tell wuss that the task draws something, such as a legend, that stays at
 * the bottom left of the content area while the document scrolls beneath it.
 * Scrolling and resizing reuse the pixels already on screen, so wuss then
 * repaints the overlay's old and new places. The task draws the overlay
 * itself, last in its redraw. This invalidates nothing, so a redraw can call
 * it with the size it is about to draw.
 *
 * \param[in] window Window with the overlay.
 * \param[in] size   Overlay's size, measured from the content area's bottom
 *                   left, or 0 by 0 for none, as at creation.
 */
void wuss_window_set_overlay(wuss_window_t *window, size2d_t size);

/**
 * Change a window's background, invalidating its content area so the next
 * redraw picks up the new fill.
 *
 * \param[in] window Window to change.
 * \param[in] bg     New content background: a flat colour or an 8x8 fill
 *                   pattern (see wuss_backdrop_t). Set its colour to
 *                   wuss_NO_BACKGROUND to hand background painting back to
 *                   the task.
 * \return \ref result_OK on success, \ref result_WUSS_BAD_COLOUR if any of
 *         bg's colours are out of range for the palette.
 */
result_t wuss_window_set_background(wuss_window_t  *window,
                                    wuss_backdrop_t bg);

/**
 * Change a window's title, repainting its furniture if it differs. The title
 * is copied and truncated as for wuss_window_create. No-op when built
 * without furniture.
 *
 * \param[in] window Window to change.
 * \param[in] title  New title. NULL is treated as "".
 */
void wuss_window_set_title(wuss_window_t *window, const char *title);

/**
 * A window's current title, as last set by wuss_window_create or
 * wuss_window_set_title, truncated the same way. "" (never NULL) when built
 * without furniture, or when no title was set.
 *
 * \param[in] window Window to query.
 * \return The title, owned by \p window; valid until the next
 *         wuss_window_set_title call or the window is closed.
 */
const char *wuss_window_get_title(const wuss_window_t *window);

/**
 * The least content width at which a window's titlebar shows its whole
 * title, between its titlebar icons. Pass it as a minimum width, for example
 * to wuss_gridview_set_min_width.
 *
 * \param[in] window Window to query.
 * \return Content width in pixels. 0 when the window has no title or no
 *         titlebar, or when built without furniture.
 */
int wuss_window_get_title_width(const wuss_window_t *window);

/* ----------------------------------------------------------------------- */

/** The edge of a parent window that a toolbar or pane attaches to. The
 * descriptions are for a toolbar; a pane goes just inside the edge. */
typedef enum wuss_edge
{
  wuss_EDGE_LEFT,   /**< Against the parent's left edge. */
  wuss_EDGE_RIGHT,  /**< Against the parent's right edge. */
  wuss_EDGE_TOP,    /**< Above the parent's top edge (its titlebar). */
  wuss_EDGE_BOTTOM  /**< Below the parent's bottom edge. */
}
wuss_edge_t;

/**
 * Attach a window to an edge of another window as a toolbar.
 *
 * The toolbar sits against the outside of the parent's footprint, its
 * outline overlapping the parent's so they draw as one line, and moves with
 * it. It keeps its own size whatever the parent's size. Several toolbars on
 * one edge stack outwards in attach order; a hidden toolbar takes no room.
 * Where the parent is near the screen edge, the toolbars on that side stay
 * on the screen, overlapping the parent if necessary, until the parent's
 * edge itself leaves the screen.
 *
 * The toolbar is moved into the parent's stack, directly above the parent,
 * and from then on the group restacks together: restacking either window
 * restacks both. Hiding or showing the parent hides or shows its toolbars.
 * Closing the parent closes its toolbars too, as wuss_window_destroy does,
 * without any events of their own. wuss_window_move does nothing to a
 * toolbar; wuss_window_resize works and re-lays out the group.
 *
 * A SELECT or ADJUST press on a toolbar that is not wuss_WINDOW_FOCUSABLE
 * gives the input focus to its parent instead. The parent's titlebar is
 * drawn in the focus tint while the parent or any of its toolbars has the
 * focus.
 *
 * \param[in] toolbar Window to attach. Must have been created with
 *                    wuss_WINDOW_NO_TITLEBAR and with no furniture other
 *                    than an outline and scrollbars.
 * \param[in] parent  Window to attach it to. Must belong to the same task.
 * \param[in] edge    Parent edge to attach to.
 * \param[in] align   Position along the edge, against the parent's content
 *                    area: wuss_ALIGN_TOP, wuss_ALIGN_BOTTOM or centred for
 *                    a left or right edge, wuss_ALIGN_LEFT, wuss_ALIGN_RIGHT
 *                    or centred for a top or bottom edge. The other axis'
 *                    bits are ignored.
 * \param[in] offset  Pixels added along the edge after aligning (rightwards
 *                    or downwards).
 * \return \ref result_OK on success, or \ref result_BAD_ARG if the windows
 *         belong to different tasks, either is already a toolbar, toolbar
 *         has toolbars of its own, or toolbar has furniture other than an
 *         outline and scrollbars.
 */
result_t wuss_window_attach(wuss_window_t *toolbar,
                            wuss_window_t *parent,
                            wuss_edge_t    edge,
                            wuss_align_t   align,
                            int            offset);

/**
 * Attach a window to an edge of another window as a pane: a toolbar inside
 * the parent rather than outside it.
 *
 * The pane takes a strip off \p edge of the parent's content area, plus a
 * one-pixel divider the parent draws between the two, and the content area
 * shrinks to suit while the parent's footprint stays as it is. The pane runs
 * the full length of the content on that axis, and Wuss resizes it to match
 * whenever the parent resizes. Its thickness across the edge is its own
 * width (left or right edge) or height (top or bottom edge); a
 * wuss_window_resize on the pane changes only that and the content area
 * re-shrinks. The parent's scrollbars keep their full length beside the
 * panes. Each pane takes its strip from what the panes attached before it
 * left, so the first attached runs across the corners and later ones fit
 * between; several on one edge stack inwards. A hidden pane gives its room
 * back to the content.
 *
 * The parent's document extent, minimum size and scroll offset all refer to
 * its shrunken content area: a resize-drag or toggle-size grows the
 * footprint by the panes' room on top. A change in the panes' room keeps the
 * scroll offset, so the document slides with the content's edge, and
 * repaints the whole content area. Outside toolbars on the same parent keep
 * aligning against the content area as it would be without its panes.
 *
 * Otherwise a pane behaves as a toolbar (see wuss_window_attach): it moves,
 * stacks, hides and closes with its parent, passes the input focus to it
 * unless wuss_WINDOW_FOCUSABLE, and is detached with wuss_window_detach,
 * which gives its room back.
 *
 * \param[in] pane   Window to attach. Must have been created with
 *                   wuss_WINDOW_NO_TITLEBAR and wuss_WINDOW_NO_OUTLINE, and
 *                   with no scrollbars or resize icon.
 * \param[in] parent Window to attach it to. Must belong to the same task.
 * \param[in] edge   Parent edge to attach to.
 * \return \ref result_OK on success, \ref result_BAD_ARG if the windows
 *         belong to different tasks, either is already a toolbar or pane,
 *         pane has toolbars or panes of its own, or pane has any furniture,
 *         or \ref result_WUSS_TOO_SMALL if the parent's content is too small
 *         to keep its minimum size beside the pane.
 */
result_t wuss_window_attach_pane(wuss_window_t *pane,
                                 wuss_window_t *parent,
                                 wuss_edge_t    edge);

/**
 * Detach a toolbar or pane from its parent. It stays where it is as an
 * ordinary window; the parent's other toolbars close up, and a pane's room
 * goes back to the parent's content.
 *
 * \param[in] toolbar Toolbar or pane to detach. A window that is neither is
 *                    left alone.
 */
void wuss_window_detach(wuss_window_t *toolbar);

#ifdef __cplusplus
}
#endif

#endif /* WUSS_WINDOW_H */
