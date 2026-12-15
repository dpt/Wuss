/* wuss/tasks/common/maskedit.h -- paint an 8bpp mask over a task's image */

#ifndef TASKS_MASKEDIT_H
#define TASKS_MASKEDIT_H

#ifdef WUSS_APP

#include "framebuf/bitmap.h"
#include "framebuf/screen.h"
#include "geom/point.h"
#include "wuss/component/saveas.h"
#include "wuss/icon-spec.h"
#include "wuss/window.h"

#include "taskapp.h"

/* the pane's tools: each paints the Level with SELECT and black (nothing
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

/* the pane's icons: the tools' radios, two slider rows, then buttons */
enum
{
  MASKEDIT_ICON_TOOL,
  MASKEDIT_ICON_SIZE_LABEL = MASKEDIT_ICON_TOOL + MASKEDIT_TOOL__COUNT,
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
  MASKEDIT_ICON__COUNT
};

/* The mask changed: the owner redraws its image, so that the tint follows.
 * done is non-zero once an edit is complete (not mid-drag), when the owner
 * also reapplies the mask; and when the pane closes. */
typedef void (maskedit_changed_fn_t)(void *opaque, int done);

/* An 8bpp (pixelfmt_y8) mask over an owner's image, and the "Mask" pane of
 * tools that paint it: 255 lets the owner's work through, 0 keeps the image
 * as it was. There is no mask until the first edit, which makes one of all
 * 255. While the pane is open the owner draws the mask as a red tint over
 * its image (maskedit_draw) and routes its image window's pointer here
 * (maskedit_mouse). Dropping a PNG or JPEG on the pane loads it as the mask:
 * its luma, resized to the image. Each stroke or command is one Undo step;
 * Undo again redoes. Embed one in the task and route events through
 * maskedit_event. */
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
  int                    brush; /* size in pixels; also Feather's radius */
  int                    level; /* percent painted with SELECT */

  int                    held;  /* the button pressing, or 0 */
  int                    paint; /* the grey the press paints, 0..255 */
  point_t                anchor;
  point_t                last;
  point_t               *lasso; /* owned */
  int                    nlasso;
  int                    alasso;

  wuss_window_t         *pane;  /* NULL while not editing */
  wuss_icon_t           *icons[MASKEDIT_ICON__COUNT];
  wuss_slider_row_t      size_row;
  wuss_slider_row_t      level_row;
  wuss_saveas_t         *saveas; /* "Save mask" */
}
maskedit_t;

/* Make the editor, with no mask and the pane shut. opaque is passed to
 * changed. */
result_t maskedit_init(maskedit_t            *me,
                       taskapp_instance_t    *base,
                       maskedit_changed_fn_t *changed,
                       void                  *opaque);

/* Free the mask, its pane and its Save As. */
void maskedit_destroy(maskedit_t *me);

/* The owner's image is now size: drop any mask and its undo. */
void maskedit_reset(maskedit_t *me, size2d_t size);

/* The mask, or NULL if there is none. */
const bitmap_t *maskedit_mask(const maskedit_t *me);

/* Non-zero while the pane is open. */
int maskedit_editing(const maskedit_t *me);

/* Open the pane beside window, or close it if open. */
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

/* Handle event for the pane. Return non-zero when it was the editor's, with
 * *rc set. */
int maskedit_event(maskedit_t         *me,
                   wuss_window_t      *window,
                   const wuss_event_t *event,
                   result_t           *rc);

#endif /* WUSS_APP */

#endif /* TASKS_MASKEDIT_H */
