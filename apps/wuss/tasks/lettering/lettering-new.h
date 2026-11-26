/* wuss/tasks/lettering/lettering-new.h -- Lettering's New face dialogue */

#ifndef TASKS_LETTERING_NEW_H
#define TASKS_LETTERING_NEW_H

#ifdef WUSS_APP

#include "base/result.h"
#include "wuss/wuss.h"

#define LETTERINGNEW_WIDTH_MIN  3
#define LETTERINGNEW_WIDTH_MAX  32
#define LETTERINGNEW_HEIGHT_MIN 3
#define LETTERINGNEW_ROWS_MAX   64

/* what the dialogue asks for, already in the ranges bmfont_create_blank
 * accepts */
typedef struct letteringnew_params
{
  int width;  /* cell width, LETTERINGNEW_WIDTH_MIN..MAX */
  int height; /* cell height, LETTERINGNEW_HEIGHT_MIN..3 x width - 1 */
  int ascent; /* baseline from the cell top, 1..height - 2 */
  int rows;   /* rows of 32 glyphs, 1..LETTERINGNEW_ROWS_MAX */
}
letteringnew_params_t;

/* called when Create is clicked, after the dialogue has been dismissed. A
 * failure is returned to the click's handler */
typedef result_t (letteringnew_accept_fn_t)(
  const letteringnew_params_t *params,
  void                        *opaque);

typedef struct letteringnew letteringnew_t;

/* create the dialogue, hidden, on a task of its own; that task is freed, and
 * *slot cleared, when it is destroyed, which happens with its parent task if
 * the caller set one (see wuss_set_task_parent). The fields start at an 8 x
 * 10 cell with its baseline at 8 and three rows, then keep what was last
 * asked for */
result_t letteringnew_create(letteringnew_t          **slot,
                             wuss_t                   *wuss,
                             letteringnew_accept_fn_t *accept,
                             void                     *opaque);

/* show the dialogue as a menu of its own, with the caret in the width
 * field */
result_t letteringnew_open(letteringnew_t *ln);

#endif /* WUSS_APP */

#endif /* TASKS_LETTERING_NEW_H */
