/* wuss/icon/create.c -- create a work-area icon */

#include <assert.h>

#ifdef FORTIFY
#include "fortify/fortify.h"
#endif

#include "../core/types.h"
#include "../core/alloc.h"
#include "../core/windows.h"

result_t wuss_icon_create(wuss_window_t          *window,
                          const wuss_icon_spec_t *spec,
                          wuss_icon_t           **out)
{
  result_t                 rc;
  wuss_t                  *w;
  const wuss_validation_t *rule;
  wuss_icon_t             *it;
  wuss_icon_t              scratch;
  char                    *buf;

  assert(window != NULL);
  assert(spec   != NULL);

  w = window->wuss;

  rc = wuss__icon_from_spec(w, window->task, spec, &scratch);
  if (rc != result_OK)
    return rc;

  rule = NULL;
  if (spec->type == wuss_ICON_TYPE_WRITABLE && spec->validation != 0)
  {
    rule = wuss__validation_rule(window, spec->validation);
    if (rule == NULL)
      return result_WUSS_BAD_INDEX;
  }

  if (array_grow_alloc(&w->alloc, (void **) &window->icons,
                       sizeof(*window->icons), window->nicons,
                       &window->cap_icons, 1, 4) != 0)
    return result_OOM;

  it = wuss__malloc(w, sizeof(*it));
  if (it == NULL)
    return result_OOM;

  *it = scratch; /* scratch.spec.text aliases spec->text; replaced with an owned copy below */

  if (spec->type == wuss_ICON_TYPE_WRITABLE)
  {
    buf = wuss__malloc(w, (size_t) spec->u.writable.size);
    if (buf != NULL)
      wuss__writable_copy(buf, spec->u.writable.size, scratch.spec.text);
    it->spec.text = buf;
  }
  else
  {
    it->spec.text = alloc_strdup(&w->alloc, scratch.spec.text);
  }
  if (it->spec.text == NULL)
  {
    wuss__free(w, it);
    return result_OOM;
  }

  /* each character shows as one display character of up to 4 bytes */
  if (rule != NULL && rule->display != 0)
  {
    it->display = rule->display;
    it->shown   = wuss__malloc(w, (size_t) spec->u.writable.size * 4);
    if (it->shown == NULL)
    {
      wuss__free(w, (char *) it->spec.text);
      wuss__free(w, it);
      return result_OOM;
    }
  }

  window->icons[window->nicons++] = it;

  wuss__icon_invalidate(window, it);

  if (out != NULL)
    *out = it;

  return result_OK;
}
