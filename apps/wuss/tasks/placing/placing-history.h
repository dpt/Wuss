/* wuss/tasks/placing/placing-history.h -- Placing's undo history */

#ifndef TASKS_PLACING_HISTORY_H
#define TASKS_PLACING_HISTORY_H

#include "base/result.h"
#include "framebuf/bitmap.h"
#include "framebuf/colour.h"
#include "geom/point.h"
#include "geom/size.h"

/* an image on the page */
typedef struct placing_item
{
  bitmap_t bitmap; /* base is owned by every document that holds it: see
                    * below */
  point_t  pos;    /* top left, relative to the page's */
  int      selected;
}
placing_item_t;

/* everything that undo restores */
typedef struct placing_doc
{
  size2d_t        page;
  colour_t        paper; /* the page's colour; can be transparent */
  placing_item_t *items; /* owned; back to front */
  int             nitems;
  int             allocated;
}
placing_doc_t;

#define PLACING_UNDO_MAX 32 /* steps */

/* Whole documents, before and after the live one. They share its images'
 * pixels, which are freed when the last document to hold them goes. So a
 * deleted image's memory is held until its step is forgotten. Zero to
 * initialise. */
typedef struct placing_history
{
  placing_doc_t before; /* copy from placing_history_begin */
  placing_doc_t steps[PLACING_UNDO_MAX];
  int           nsteps;
  int           nundo; /* the first nundo steps undo; the rest redo */
}
placing_history_t;

/* Note the live document before a change to it. On failure do not make the
 * change. While a change is in progress do not free an image's pixels. */
result_t placing_history_begin(placing_history_t   *h,
                               const placing_doc_t *live);

/* End the change, adding an undo step and forgetting any redo steps. Adds
 * nothing if only the selection differs. */
void placing_history_end(placing_history_t *h, const placing_doc_t *live);

/* Undo a step, or redo one. Returns zero if there is none. */
int placing_history_step(placing_history_t *h,
                         placing_doc_t     *live,
                         int                redo);

/* Free the history and the live document */
void placing_history_free(placing_history_t *h, placing_doc_t *live);

#endif /* TASKS_PLACING_HISTORY_H */
