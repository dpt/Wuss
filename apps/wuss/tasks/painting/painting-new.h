/* wuss/tasks/painting/painting-new.h -- Painting's New dialogue */

#ifndef TASKS_PAINTING_NEW_H
#define TASKS_PAINTING_NEW_H

#ifdef WUSS_APP

#include "base/result.h"
#include "framebuf/colour.h"
#include "geom/size.h"
#include "wuss/wuss.h"

#define PAINTINGNEW_SIZE_MIN 1
#define PAINTINGNEW_SIZE_MAX 2048 /* a side, in pixels */

/* what the dialogue asks for */
typedef struct paintingnew_params
{
  size2d_t size; /* canvas size, each side PAINTINGNEW_SIZE_MIN..MAX */
  colour_t bg;   /* canvas colour */
  colour_t fg;   /* the pen's starting colour, one that shows on bg */
  int      depth; /* bits per pixel the canvas is limited to: 1, 2, 4, 8 or
                   * 32 for no limit */
}
paintingnew_params_t;

/* called when Create is clicked, after the dialogue has been dismissed. A
 * failure is returned to the click's handler */
typedef result_t (paintingnew_accept_fn_t)(
  const paintingnew_params_t *params,
  void                       *opaque);

typedef struct paintingnew paintingnew_t;

/* create the dialogue, hidden, on a task of its own, titled title, with
 * action the accepting button's text; that task is freed, and *slot cleared,
 * when it is destroyed, which happens with its parent task if the caller set
 * one (see wuss_set_task_parent). Width and height start at the usual 640 x
 * 480 on the desktop palette's lightest colour and then keep what was last
 * asked for. with_depth offers the colour depth, else the row is collapsed.
 * The strings must outlive the dialogue */
result_t paintingnew_create(paintingnew_t          **slot,
                            wuss_t                  *wuss,
                            const char              *title,
                            const char              *action,
                            int                      with_depth,
                            paintingnew_accept_fn_t *accept,
                            void                    *opaque);

/* close the dialogue and free it, clearing *slot. pn may be NULL */
void paintingnew_destroy(paintingnew_t *pn);

/* show the dialogue centred on the pointer, as a menu of its own, with the
 * caret in the width field */
result_t paintingnew_open(paintingnew_t *pn);

/* put size in the width and height fields */
void paintingnew_set_size(paintingnew_t *pn, size2d_t size);

/* offer the desktop palette and transparent as backgrounds, rather than black,
 * white and transparent, with bg selected. Call it again before each show, as
 * the palette can change */
result_t paintingnew_offer_palette(paintingnew_t *pn, colour_t bg);

/* the dialogue's window, to hang as a menu leaf */
wuss_window_t *paintingnew_window(const paintingnew_t *pn);

#endif /* WUSS_APP */

#endif /* TASKS_PAINTING_NEW_H */
