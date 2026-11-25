/* wuss/icon/set-text.c -- replace a work-area icon's label */

#ifdef FORTIFY
#include "fortify/fortify.h"
#endif

#include <string.h>

#include "../core/types.h"
#include "../core/alloc.h"
#include "../core/windows.h"
#include "../font/font.h"
#include "../icon.h"

/* Invalidate the icon's bbox and any text that overhangs it. A label draws
 * its whole string unclipped, so a value echo wider than the box its caller
 * sized (from the widest value it expected) overhangs it. Widen both sides
 * by the overhang, whatever the justification. */
static void set_text_invalidate(wuss_window_t     *window,
                                const wuss_icon_t *icon)
{
  box_t     box;
  bmfont_t *font;
  int       over;

  box  = icon->spec.bbox;
  font = wuss__icon_font(window->wuss, icon);
  if (font != NULL)
  {
    over = (int) wuss__text_width(font, icon->spec.text) - (box.x1 - box.x0);
    if (over > 0)
    {
      box.x0 -= over;
      box.x1 += over;
    }
  }
  wuss_window_invalidate(window, &box);
}

result_t wuss_icon_set_text(wuss_window_t *window,
                            wuss_icon_t   *icon,
                            const char    *text)
{
  wuss_t *w;
  size_t  len;
  char   *dup;

  w = window->wuss;

  if (text == NULL)
    text = "";

  if (icon->spec.type == wuss_ICON_TYPE_WRITABLE)
  {
    wuss__writable_copy((char *) icon->spec.text, icon->spec.u.writable.size,
                        text);
    icon->text_scroll = 0;
    if (w->caret.icon == icon)
      wuss__writable_place_caret(window, icon, -1);
    wuss__icon_invalidate(window, icon);
    return result_OK;
  }

  if (strcmp(icon->spec.text, text) == 0)
    return result_OK;

  /* Live labels change on every slider event, so reuse the block when the text
   * fits. text may lie within the old text. ponytail: capacity is the old
   * text's length, so growing after a shrink allocates; store it if that
   * shows up. */
  set_text_invalidate(window, icon); /* the old text's extent */
  len = strlen(text);
  if (len <= strlen(icon->spec.text))
  {
    memmove((char *) icon->spec.text, text, len + 1);
  }
  else
  {
    dup = alloc_strdup(&w->alloc, text);
    if (dup == NULL)
    {
      wuss_oom(w); /* callers drop the result */
      return result_OOM;
    }

    wuss__free(w, (char *) icon->spec.text);
    icon->spec.text = dup;
  }

  set_text_invalidate(window, icon); /* the new text's extent */

  return result_OK;
}
