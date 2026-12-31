/* wuss/tasks/common/maskedit.h -- paint an 8bpp mask over a task's image */

#ifndef TASKS_MASKEDIT_H
#define TASKS_MASKEDIT_H

#ifdef WUSS_APP

#include "framebuf/bitmap.h"
#include "framebuf/screen.h"
#include "geom/box.h"
#include "geom/point.h"
#include "wuss/component/saveas.h"
#include "wuss/icon-spec.h"
#include "wuss/window.h"

#include "taskapp.h"

/* the toolbox's tools: each paints the Level with SELECT and black (nothing
 * masked in) with ADJUST, the eraser the other way round */
typedef enum maskedit_tool
{
  MASKEDIT_TOOL_BRUSH,
  MASKEDIT_TOOL_ERASER,
  MASKEDIT_TOOL_RECT,    /* filled */
  MASKEDIT_TOOL_ELLIPSE, /* filled */
  MASKEDIT_TOOL_LASSO,   /* a filled freehand shape */
  MASKEDIT_TOOL_LINEAR,  /* gradient: the Level at the press, black at the
                          * release */
  MASKEDIT_TOOL_RADIAL,  /* gradient, as LINEAR, in circles about the
                          * press */
  MASKEDIT_TOOL_FILL,    /* flood fill of equal levels */
  MASKEDIT_TOOL__COUNT
}
maskedit_tool_t;

/* the panes' icons: the settings' two slider rows, then the buttons and
 * Feather's radius, which is beside its button */
enum
{
  MASKEDIT_ICON_SIZE_LABEL,
  MASKEDIT_ICON_SIZE_SLIDER,
  MASKEDIT_ICON_SIZE_VALUE,
  MASKEDIT_ICON_LEVEL_LABEL,
  MASKEDIT_ICON_LEVEL_SLIDER,
  MASKEDIT_ICON_LEVEL_VALUE,
  MASKEDIT_ICON_NONE,
  MASKEDIT_ICON_ALL,
  MASKEDIT_ICON_INVERT,
  MASKEDIT_ICON_FEATHER,
  MASKEDIT_ICON_UNDO,
  MASKEDIT_ICON_DONE,
  MASKEDIT_ICON_FEATHER_SLIDER,
  MASKEDIT_ICON_FEATHER_VALUE,
  MASKEDIT_ICON__COUNT
};

/* An edit is complete, or editing started or ended: the owner reapplies the
 * mask and redraws its image. Not called mid-drag, when the editor itself
 * redraws the part of the image's window that changed. */
typedef void (maskedit_changed_fn_t)(void *opaque);

/* An 8bpp (pixelfmt_y8) mask over an owner's image, and the toolbars that
 * paint it, attached to the image's window while editing: the tools outside
 * its left edge (or its right, if only that has room), the settings and
 * buttons in panes at its top and bottom. 255 lets the owner's work through,
 * 0 keeps the image as it was. There is no mask until the first edit, which
 * makes one of all 255. While editing the owner draws
 * the mask as a red tint over its image (maskedit_draw) and routes its image
 * window's pointer here (maskedit_mouse). Dropping a PNG or JPEG on a toolbar
 * loads it as the mask: its luma, resized to the image. Each stroke or
 * command is one Undo step; Undo again redoes. Embed one in the task and
 * route events through maskedit_event.
 *
 * Wuss closes the toolbars with the image's window, without an event: call
 * maskedit_destroy on that window's wuss_EVENT_CLOSE. */
typedef struct maskedit
{
  taskapp_instance_t    *base;
  maskedit_changed_fn_t *changed;
  void                  *opaque;

  size2d_t               size;  /* of the owner's image */
  bitmap_t               mask;  /* owned base; NULL for none */
  bitmap_t               undo;  /* owned base: the mask before the last edit;
                                 * NULL for none */
  bitmap_t               tint;  /* owned base: the mask in red, for drawing;
                                 * NULL until drawn */
  screen_t               scr;   /* on mask */

  maskedit_tool_t        tool;
  int                    brush; /* size in pixels */
  int                    level; /* percent painted with SELECT */
  int                    feather; /* Feather's blur radius in pixels */

  int                    held;  /* the button pressing, or 0 */
  int                    paint; /* the grey the press paints, 0..255 */
  point_t                anchor;
  point_t                last;
  box_t                  drawn; /* of the mask that the dragged shape covers;
                                 * empty for none */
  point_t               *lasso; /* owned */
  int                    nlasso;
  int                    alasso;

  wuss_window_t         *window;   /* the image's, while editing */
  size2d_t               view;     /* of the image as shown: see
                                    * maskedit_fit */
  size2d_t               lost;     /* content size that the panes cost the
                                    * window, for want of screen */
  int                    panes_w;  /* the width that the panes need */
  wuss_window_t         *toolbox;  /* the tools; NULL while not editing */
  wuss_window_t         *settings; /* top pane; NULL while not editing */
  wuss_window_t         *buttons;  /* bottom pane; NULL while not editing */
  wuss_icon_t           *tool_icons[MASKEDIT_TOOL__COUNT];
  wuss_icon_t           *icons[MASKEDIT_ICON__COUNT]; /* on the panes */
  wuss_slider_row_t      size_row;
  wuss_slider_row_t      level_row;
  wuss_slider_row_t      feather_row;
  wuss_saveas_t         *saveas; /* "Save mask" */
}
maskedit_t;

/* Make the editor, with no mask and not editing. opaque is passed to
 * changed. */
result_t maskedit_init(maskedit_t            *me,
                       taskapp_instance_t    *base,
                       maskedit_changed_fn_t *changed,
                       void                  *opaque);

/* Free the mask, its toolbars and its Save As. */
void maskedit_destroy(maskedit_t *me);

/* The owner's image is now size: drop any mask and its undo. */
void maskedit_reset(maskedit_t *me, size2d_t size);

/* The mask, or NULL if there is none. */
const bitmap_t *maskedit_mask(const maskedit_t *me);

/* Non-zero while the toolbars are up. */
int maskedit_editing(const maskedit_t *me);

/* The size to fit the image's window to when it shows the image at size:
 * while editing, at least as wide as the panes. Call it for every fit, editing
 * or not, as the size is kept for when editing starts or ends. */
size2d_t maskedit_fit(maskedit_t *me, size2d_t size);

/* Start editing, attaching the toolbars to window, or stop if editing. The
 * window grows by the panes' room and shrinks again after. It must have
 * wuss_NO_BACKDROP: it gets a background only while editing, for any content
 * beside a narrow image. */
result_t maskedit_toggle(maskedit_t *me, wuss_window_t *window);

/* The Save As handle, for a menu leaf (see wuss_saveas_attach). */
wuss_saveas_t *maskedit_saveas(const maskedit_t *me);

/* Draw the mask as a red tint, clear where 255, at (x,y) scaled by percent
 * as displaymenu_draw. Draws nothing if there is no mask. */
result_t maskedit_draw(maskedit_t *me,
                       screen_t   *scr,
                       int         x,
                       int         y,
                       int         percent);

/* Handle a wuss_EVENT_MOUSE on the owner's image window, shown at percent,
 * while editing. */
result_t maskedit_mouse(maskedit_t         *me,
                        const wuss_event_t *event,
                        int                 percent);

/* Handle event for the toolbars. Return non-zero when it was the editor's,
 * with *rc set. */
int maskedit_event(maskedit_t         *me,
                   wuss_window_t      *window,
                   const wuss_event_t *event,
                   result_t           *rc);

#endif /* WUSS_APP */

#endif /* TASKS_MASKEDIT_H */
