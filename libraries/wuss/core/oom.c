/* wuss/oom.c -- wuss - out-of-memory reporting */

#include <assert.h>
#include <stddef.h>

#include "base/debug.h"

#include "impl.h"

void wuss_set_oom_handler(wuss_t *wuss, wuss_oom_fn_t *fn, void *opaque)
{
  assert(wuss != NULL);

  wuss->oom.fn     = fn;
  wuss->oom.opaque = opaque;
}

void wuss_oom(wuss_t *wuss)
{
  if (wuss == NULL || wuss->oom.busy)
    return;

  logf_error("%s", "wuss: out of memory");

  if (wuss->oom.fn == NULL)
    return;

  /* the handler shows a window, whose events may fail again: ignore those */
  wuss->oom.busy = 1;
  wuss->oom.fn(wuss->oom.opaque);
  wuss->oom.busy = 0;
}
