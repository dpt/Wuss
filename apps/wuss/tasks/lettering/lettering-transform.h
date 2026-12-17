/* wuss/tasks/lettering/lettering-transform.h -- Lettering's Transform box */

#ifndef TASKS_LETTERING_TRANSFORM_H
#define TASKS_LETTERING_TRANSFORM_H

#ifdef WUSS_APP

#include "base/result.h"
#include "framebuf/bmfont.h"
#include "wuss/wuss.h"
#include "wuss/window.h"

/* the cell of the 3 x 3 matrix at (column, row), each 0..2, as a bit of
 * letteringtransform_params_t::matrix. The centre, (1, 1), is never set */
#define LETTERINGTRANSFORM_CELL(column, row) bmfont_SPREAD(column, row)

/* what the box asks for */
typedef struct letteringtransform_params
{
  unsigned matrix;  /* the ticked cells, as for bmfont_spread(): each copies
                     * the ink one pixel towards it */
  int      outline; /* non-zero to keep only the new ink */
  int      flip_h;  /* non-zero to mirror within the advance, before the
                     * matrix applies */
  int      flip_v;  /* non-zero to mirror top to bottom, likewise */
  int      italic;  /* non-zero to slant, after the flips and before the
                     * matrix. See letteringface_slant */
}
letteringtransform_params_t;

/* called when Transform is clicked, after the box has been dismissed (unless
 * with ADJUST). A failure is returned to the click's handler */
typedef result_t (letteringtransform_accept_fn_t)(
  const letteringtransform_params_t *params,
  void                              *opaque);

typedef struct letteringtransform letteringtransform_t;

/* create the box, hidden, on a task of its own. Give its window to a menu
 * row flagged wuss_MENU_ITEM_PRE_OPEN to show it as that row's leaf. It
 * starts on Bold and Thicken, then keeps what was last asked for */
result_t letteringtransform_create(wuss_t                         *wuss,
                                   letteringtransform_accept_fn_t *accept,
                                   void                           *opaque,
                                   letteringtransform_t          **out);

/* destroy the box and its task. Safe to pass NULL */
void letteringtransform_destroy(letteringtransform_t *doomed);

wuss_window_t *letteringtransform_window(const letteringtransform_t *lx);

#endif /* WUSS_APP */

#endif /* TASKS_LETTERING_TRANSFORM_H */
