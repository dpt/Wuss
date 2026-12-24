/* wuss/tasks/framing/framing-history.h -- Framing's undo history */

#ifndef TASKS_FRAMING_HISTORY_H
#define TASKS_FRAMING_HISTORY_H

#include "base/result.h"
#include "framebuf/bitmap.h"
#include "framebuf/colour.h"
#include "geom/point.h"
#include "geom/size.h"

#include "framing-frame.h"

/* an image on the page */
typedef struct framing_item
{
  bitmap_t        bitmap; /* base is owned by every document that holds it,
                           * and shared by duplicates: see below */
  point_t         pos;    /* top left, less any frame, relative to the
                           * page's */
  framing_frame_t frame;
  int             selected;
}
framing_item_t;

/* everything that undo restores */
typedef struct framing_doc
{
  size2d_t        page;
  colour_t        paper; /* the page's colour; can be transparent */
  framing_item_t *items; /* owned; back to front */
  int             nitems;
  int             allocated;
}
framing_doc_t;

#define FRAMING_UNDO_MAX 32 /* steps */

/* Whole documents, before and after the live one. They share its images'
 * pixels, which are freed when the last document to hold them goes. So a
 * deleted image's memory is held until its step is forgotten. Zero to
 * initialise. */
typedef struct framing_history
{
  framing_doc_t before; /* copy from framing_history_begin */
  framing_doc_t steps[FRAMING_UNDO_MAX];
  int           nsteps;
  int           nundo; /* the first nundo steps undo; the rest redo */
}
framing_history_t;

/* Note the live document before a change to it. On failure do not make the
 * change. While a change is in progress do not free an image's pixels. */
result_t framing_history_begin(framing_history_t   *h,
                               const framing_doc_t *live);

/* End the change, adding an undo step and forgetting any redo steps. Adds
 * nothing if only the selection differs. */
void framing_history_end(framing_history_t *h, const framing_doc_t *live);

/* Abandon the change, in place of ending it: the live document goes back to
 * what framing_history_begin noted, selection too */
void framing_history_cancel(framing_history_t *h, framing_doc_t *live);

/* Undo a step, or redo one. Returns zero if there is none. */
int framing_history_step(framing_history_t *h,
                         framing_doc_t     *live,
                         int                redo);

/* Free the history and the live document */
void framing_history_free(framing_history_t *h, framing_doc_t *live);

#endif /* TASKS_FRAMING_HISTORY_H */
