/* wuss/tasks/framing/framing-history.c -- Framing's undo history */

#include <stdlib.h>
#include <string.h>

#ifdef FORTIFY
#include "fortify/fortify.h"
#endif

#include "base/utils.h"
#include "utils/array.h"

#include "framing-history.h"

/* ----------------------------------------------------------------------- */

static int doc_holds(const framing_doc_t *doc, const void *base)
{
  int i;

  for (i = 0; i < doc->nitems; i++)
    if (doc->items[i].bitmap.base == base)
      return 1;

  return 0;
}

/* Free a document that is no longer in the history, and the pixels that
 * nothing else holds. live can be NULL. */
static void doc_free(const framing_history_t *h,
                     const framing_doc_t     *live,
                     framing_doc_t           *doc)
{
  int   i;
  void *base;
  int   held;
  int   j;

  for (i = 0; i < doc->nitems; i++)
  {
    base = doc->items[i].bitmap.base;
    held = (live != NULL && doc_holds(live, base)) ||
           doc_holds(&h->before, base);
    for (j = 0; j < h->nsteps && !held; j++)
      held = doc_holds(&h->steps[j], base);
    for (j = i + 1; j < doc->nitems && !held; j++)
      held = doc->items[j].bitmap.base == base; /* a duplicate */
    if (!held)
      free(base);
  }

  free(doc->items);
}

/* Whether two documents match, whatever is selected */
static int doc_same(const framing_doc_t *a, const framing_doc_t *b)
{
  int i;

  if (a->page.w != b->page.w || a->page.h != b->page.h ||
      memcmp(&a->paper, &b->paper, sizeof(a->paper)) != 0 ||
      a->nitems != b->nitems)
    return 0;

  for (i = 0; i < a->nitems; i++)
    if (a->items[i].bitmap.base != b->items[i].bitmap.base ||
        a->items[i].pos.x != b->items[i].pos.x ||
        a->items[i].pos.y != b->items[i].pos.y ||
        !framing_frame_same(&a->items[i].frame, &b->items[i].frame))
      return 0;

  return 1;
}

/* ----------------------------------------------------------------------- */

result_t framing_history_begin(framing_history_t   *h,
                               const framing_doc_t *live)
{
  framing_doc_t copy;

  copy           = *live;
  copy.items     = NULL;
  copy.allocated = copy.nitems;
  if (copy.nitems > 0)
  {
    copy.items = malloc(copy.nitems * sizeof(*copy.items));
    if (copy.items == NULL)
      return result_OOM;
    memcpy(copy.items, live->items, copy.nitems * sizeof(*copy.items));
  }

  h->before = copy;
  return result_OK;
}

void framing_history_end(framing_history_t *h, const framing_doc_t *live)
{
  framing_doc_t doc;

  if (doc_same(&h->before, live))
  {
    doc = h->before;
    memset(&h->before, 0, sizeof(h->before));
    doc_free(h, live, &doc);
    return;
  }

  /* h->before still holds its images while these go */
  while (h->nsteps > h->nundo)
  {
    doc = h->steps[--h->nsteps];
    doc_free(h, live, &doc);
  }
  if (h->nsteps == FRAMING_UNDO_MAX)
  {
    doc = h->steps[0];
    array_delete_element(h->steps, sizeof(*h->steps), h->nsteps, 0);
    h->nsteps--;
    doc_free(h, live, &doc);
  }

  h->steps[h->nsteps++] = h->before;
  h->nundo              = h->nsteps;
  memset(&h->before, 0, sizeof(h->before));
}

void framing_history_cancel(framing_history_t *h, framing_doc_t *live)
{
  framing_doc_t doc;

  doc   = *live;
  *live = h->before;
  memset(&h->before, 0, sizeof(h->before));
  doc_free(h, live, &doc);
}

int framing_history_step(framing_history_t *h, framing_doc_t *live, int redo)
{
  int i;

  if (redo ? h->nundo == h->nsteps : h->nundo == 0)
    return 0;

  /* the live document takes the place of the one that it becomes */
  i = redo ? h->nundo : h->nundo - 1;
  SWAP(h->steps[i], *live);
  h->nundo += redo ? 1 : -1;
  return 1;
}

void framing_history_free(framing_history_t *h, framing_doc_t *live)
{
  framing_doc_t doc;

  doc = h->before;
  memset(&h->before, 0, sizeof(h->before));
  doc_free(h, live, &doc);

  while (h->nsteps > 0)
  {
    doc = h->steps[--h->nsteps];
    doc_free(h, live, &doc);
  }
  h->nundo = 0;

  doc_free(h, NULL, live);
  memset(live, 0, sizeof(*live));
}
