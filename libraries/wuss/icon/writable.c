/* wuss/icon/writable.c -- editable text field icons */

#include <assert.h>
#include <string.h>

#include "base/utils.h"
#include "framebuf/bmfont.h"
#include "text/utf8.h"

#include "../core/types.h"
#include "../core/dispatch.h"

/* ----------------------------------------------------------------------- */

bmfont_t *wuss__icon_font(const wuss_t *wuss, const wuss_icon_t *icon)
{
  bmfont_t *font;

  font = wuss->fonts.fonts[wuss_ICON_FONT_OF(icon->spec.flags)];
  if (font == NULL)
    font = wuss->fonts.fonts[wuss_FONT_SLOT_REGULAR];

  return font;
}

/* ----------------------------------------------------------------------- */

/* Byte length of writable "icon"'s display character; 1 without one, so
 * shown indices equal text indices. */
static int writable_display_len(const wuss_icon_t *icon)
{
  char utf8[4];

  if (icon->display == 0)
    return 1;

  return utf8_encode(icon->display, utf8);
}

/* Number of characters in the first "index" bytes of "text". */
static int writable_runes(const char *text, int index)
{
  unsigned long codepoint;
  int           runes;
  int           i;
  int           n;

  runes = 0;
  for (i = 0; i < index; i += MAX(n, 1)) /* a bad byte counts as one */
  {
    n = utf8_decode(text + i, index - i, &codepoint);
    runes++;
  }

  return runes;
}

const char *wuss__writable_shown(const wuss_icon_t *icon)
{
  int  n;
  int  runes;
  int  i;
  char utf8[4];

  if (icon->display == 0 || icon->shown == NULL)
    return icon->spec.text;

  n     = utf8_encode(icon->display, utf8);
  runes = writable_runes(icon->spec.text, (int) strlen(icon->spec.text));
  for (i = 0; i < runes; i++)
    memcpy(icon->shown + i * n, utf8, (size_t) n);
  icon->shown[runes * n] = '\0';

  return icon->shown;
}

int wuss__writable_shown_index(const wuss_icon_t *icon, int index)
{
  if (icon->display == 0 || icon->shown == NULL)
    return index;

  return writable_runes(icon->spec.text, index) * writable_display_len(icon);
}

/* Map byte "shown" into wuss__writable_shown's string back to the matching
 * byte index into writable "icon"'s text. */
static int writable_text_index(const wuss_icon_t *icon, int shown)
{
  unsigned long codepoint;
  const char   *text;
  int           len;
  int           runes;
  int           i;

  if (icon->display == 0 || icon->shown == NULL)
    return shown;

  text  = icon->spec.text;
  len   = (int) strlen(text);
  runes = shown / writable_display_len(icon);
  for (i = 0; i < len && runes > 0; runes--)
    i += MAX(utf8_decode(text + i, len - i, &codepoint), 1);

  return i;
}

/* Caret x relative to the start of the text; 0 without a font. */
static int writable_caret_x(const wuss_t      *wuss,
                            const wuss_icon_t *icon,
                            int                index)
{
  bmfont_t *font;

  font = wuss__icon_font(wuss, icon);
  if (font == NULL)
    return 0;

  return (int) bmfont_caret_x(font, wuss__writable_shown(icon),
                              wuss__writable_shown_index(icon, index), NULL);
}

/* Width of the text area inside the outline and gap; at least 1. */
static int writable_visible(const wuss_icon_t *icon)
{
  return MAX((icon->spec.bbox.x1 - icon->spec.bbox.x0) -
             2 * WUSS_WRITABLE_INSET, 1);
}

/* Can "icon" take the caret? */
static int writable_is_live(const wuss_icon_t *icon)
{
  return icon->spec.type == wuss_ICON_TYPE_WRITABLE &&
         !(icon->spec.flags & (wuss_ICON_FLAGS_HIDDEN |
                               wuss_ICON_FLAGS_DISABLED));
}

/* The next live writable after "from" on "window" (the previous one when
 * "step" is -1), wrapping round; "from" itself when it is the only one. */
static wuss_icon_t *writable_neighbour(const wuss_window_t *window,
                                       wuss_icon_t         *from,
                                       int                  step)
{
  wuss_icon_t *it;
  int          n;
  int          i;
  int          j;

  /* ponytail: icon array order, which a wuss_icon_destroy swap-remove can
   * reshuffle; add an explicit tab order if that ever matters */
  n = window->nicons;
  for (i = 0; i < n; i++)
    if (window->icons[i] == from)
      break;

  for (j = 1; j <= n; j++)
  {
    it = window->icons[((i + step * j) % n + n) % n];
    if (writable_is_live(it))
      return it;
  }

  return from;
}

/* Whether the caret icon has a selection; its byte range is *lo..*hi. */
static int writable_selection(const wuss_t *wuss, int *lo, int *hi)
{
  *lo = MIN(wuss->caret.anchor, wuss->caret.index);
  *hi = MAX(wuss->caret.anchor, wuss->caret.index);

  return *lo != *hi;
}

/* Remove bytes lo..hi from "text" (length "len"), returning the new length.
 * The caret is left for the caller to place. */
static int writable_remove(char *text, int len, int lo, int hi)
{
  memmove(text + lo, text + hi, (size_t) (len - hi + 1));

  return len - (hi - lo);
}

/* Tell the caret icon's task its text changed. */
static result_t writable_changed(wuss_t *wuss)
{
  return wuss__icon_deliver(wuss->caret.window, wuss->caret.icon,
                            wuss_MOUSE_UP, wuss_BUTTON_NONE);
}

/* ----------------------------------------------------------------------- */

/* Replace the selection (if any) with the clipboard text, dropping control
 * characters, characters the icon's rule refuses and anything that would
 * overflow the field. */
static result_t writable_paste(wuss_t *wuss)
{
  wuss_window_t           *window;
  wuss_icon_t             *icon;
  const wuss_validation_t *rule;
  char                    *text;
  const char              *src;
  int                      len;
  int                      index;
  int                      lo;
  int                      hi;
  int                      srclen;
  int                      i;
  int                      n;
  int                      m;
  unsigned long            codepoint;
  char                     utf8[4];

  window = wuss->caret.window;
  icon   = wuss->caret.icon;
  rule   = wuss__validation_rule(window, icon->spec.validation);
  text   = (char *) icon->spec.text;
  len    = (int) strlen(text);
  index  = wuss->caret.index;
  src    = wuss_clipboard_get(wuss);
  srclen = (int) strlen(src);

  if (srclen == 0)
    return result_OK;

  if (writable_selection(wuss, &lo, &hi))
  {
    len   = writable_remove(text, len, lo, hi);
    index = lo;
  }

  for (i = 0; i < srclen; i += n)
  {
    n = utf8_decode(src + i, srclen - i, &codepoint);
    if (n <= 0)
      break;

    if (codepoint < 0x20 || (codepoint >= 0x7F && codepoint <= 0x9F) ||
        !wuss__validation_allows(rule, codepoint))
      continue;

    m = utf8_encode(codepoint, utf8);
    if (m == 0 || len + m >= icon->spec.u.writable.size)
      break;

    memmove(text + index + m, text + index, (size_t) (len - index + 1));
    memcpy(text + index, utf8, (size_t) m);
    index += m;
    len   += m;
  }

  wuss__writable_place_caret(window, icon, index);
  return writable_changed(wuss);
}

/* ----------------------------------------------------------------------- */

void wuss__caret_clear(wuss_t *wuss)
{
  if (wuss->caret.icon == NULL)
    return;

  wuss__icon_invalidate(wuss->caret.window, wuss->caret.icon);
  wuss->caret.icon   = NULL;
  wuss->caret.window = NULL;
  wuss->caret.index  = 0;
}

void wuss__writable_place_caret(wuss_window_t *window,
                                wuss_icon_t   *icon,
                                int            index)
{
  wuss_t *wuss;
  int     len;
  int     visible;
  int     x;

  wuss = window->wuss;

  if (wuss->caret.icon != icon)
    wuss__caret_clear(wuss);

  len   = (int) strlen(icon->spec.text);
  if (index < 0)
    index = len;
  else
    index = utf8_rune_start(icon->spec.text, len, index);

  /* keep the caret in view, jumping a third of the field at a time so typing
   * at an edge doesn't scroll on every key; text that fits never scrolls, so
   * its justification holds */
  visible = writable_visible(icon);
  x       = writable_caret_x(wuss, icon, index);
  if (index == 0 || writable_caret_x(wuss, icon, len) <= visible)
    icon->text_scroll = 0;
  else if (x < icon->text_scroll)
    icon->text_scroll = MAX(x - visible / 3, 0);
  else if (x > icon->text_scroll + visible)
    icon->text_scroll = x - visible + visible / 3;

  wuss->caret.icon   = icon;
  wuss->caret.window = window;
  wuss->caret.index  = index;
  wuss->caret.anchor = index; /* placing the caret drops any selection */

  wuss__icon_invalidate(window, icon);
}

int wuss__writable_text_x(const wuss_t *wuss, const wuss_icon_t *icon)
{
  int slack;

  slack = writable_visible(icon) -
          writable_caret_x(wuss, icon, (int) strlen(icon->spec.text));
  if (slack < 0)
    return WUSS_WRITABLE_INSET - icon->text_scroll;

  if (icon->spec.flags & wuss_ICON_FLAGS_JUSTIFY_CENTRE)
    return WUSS_WRITABLE_INSET + slack / 2;
  else if (icon->spec.flags & wuss_ICON_FLAGS_JUSTIFY_RIGHT)
    return WUSS_WRITABLE_INSET + slack;
  else
    return WUSS_WRITABLE_INSET;
}

int wuss__writable_index_for_x(const wuss_t      *wuss,
                               const wuss_icon_t *icon,
                               int                doc_x)
{
  bmfont_t   *font;
  int         len;
  const char *shown;
  int         index;

  font = wuss__icon_font(wuss, icon);
  len  = (int) strlen(icon->spec.text);
  if (font == NULL)
    return len;

  shown = wuss__writable_shown(icon);
  bmfont_find_caret(font, shown, (int) strlen(shown), NULL,
                    doc_x - (icon->spec.bbox.x0 +
                             wuss__writable_text_x(wuss, icon)),
                    &index, NULL);
  return writable_text_index(icon, index);
}

result_t wuss__writable_key(wuss_t              *wuss,
                            int                  code,
                            wuss_key_modifiers_t modifiers,
                            int                 *claimed)
{
  result_t                 rc;
  wuss_window_t           *window;
  wuss_icon_t             *icon;
  char                    *text;
  int                      len;
  int                      index;
  int                      lo;
  int                      hi;
  int                      step;
  unsigned long            codepoint;
  int                      n;
  char                     utf8[4];
  char                     saved;
  const wuss_validation_t *rule;
  int                      replaced;

  *claimed = 0;

  window = wuss->caret.window;
  icon   = wuss->caret.icon;
  if (icon == NULL || (modifiers & wuss_KEY_MOD_ALT))
    return result_OK;

  text  = (char *) icon->spec.text; /* owned buffer of spec.u.writable.size */
  len   = (int) strlen(text);
  index = wuss->caret.index;

  if (modifiers & wuss_KEY_MOD_CTRL)
  {
    switch (code)
    {
    case 'u':
    case 'U':
      *claimed = 1;
      if (len == 0)
        return result_OK;

      text[0] = '\0';
      wuss__writable_place_caret(window, icon, 0);
      return writable_changed(wuss);

    case 'a':
    case 'A':
      *claimed = 1;
      wuss__writable_place_caret(window, icon, len);
      wuss->caret.anchor = 0;
      return result_OK;

    case 'z':
    case 'Z':
      *claimed = 1;
      wuss__writable_place_caret(window, icon, index);
      return result_OK;

    case 'c':
    case 'C':
    case 'x':
    case 'X':
      if (icon->display != 0)
        return result_OK; /* hidden text never reaches the clipboard */

      *claimed = 1;
      if (!writable_selection(wuss, &lo, &hi))
        return result_OK;

      saved    = text[hi];
      text[hi] = '\0';
      rc       = wuss_clipboard_set(wuss, text + lo);
      text[hi] = saved;
      if (rc != result_OK || (code != 'x' && code != 'X'))
        return rc;

      writable_remove(text, len, lo, hi);
      wuss__writable_place_caret(window, icon, lo);
      return writable_changed(wuss);

    case 'v':
    case 'V':
      *claimed = 1;
      return writable_paste(wuss);

    /* item-level keys (Duplicate, Get info, Delete, Insert time, Bold): a
     * field holding the caret owns them, so they never reach the task */
    case 'd': case 'D':
    case 'i': case 'I':
    case 'k': case 'K':
    case 't': case 'T':
    case 'b': case 'B':
      *claimed = 1;
      return result_OK;

    case wuss_KEY_LEFT:
      *claimed = 1;
      wuss__writable_place_caret(window, icon, 0);
      return result_OK;

    case wuss_KEY_RIGHT:
      *claimed = 1;
      wuss__writable_place_caret(window, icon, len);
      return result_OK;

    default:
      return result_OK;
    }
  }

  switch (code)
  {
  case 9: /* Tab */
    *claimed = 1;
    step     = (modifiers & wuss_KEY_MOD_SHIFT) ? -1 : 1;
    wuss__writable_place_caret(window,
                               writable_neighbour(window, icon, step),
                               -1);
    return result_OK;

  case wuss_KEY_LEFT:
    *claimed = 1;
    if (modifiers & wuss_KEY_MOD_SHIFT)
      index = utf8_word_left(text, index);
    else if (index > 0)
      index = utf8_prev(text, index);
    wuss__writable_place_caret(window, icon, index);
    return result_OK;

  case wuss_KEY_RIGHT:
    *claimed = 1;
    if (modifiers & wuss_KEY_MOD_SHIFT)
      index = utf8_word_right(text, len, index);
    else if (index < len)
      index += utf8_decode(text + index, len - index, &codepoint);
    wuss__writable_place_caret(window, icon, index);
    return result_OK;

  case wuss_KEY_HOME:
    *claimed = 1;
    wuss__writable_place_caret(window, icon, 0);
    return result_OK;

  case wuss_KEY_END:
    *claimed = 1;
    wuss__writable_place_caret(window, icon, len);
    return result_OK;

  case wuss_KEY_INSERT:
    *claimed = 1;
    return writable_paste(wuss);

  case 8: /* Backspace */
    *claimed = 1;
    if (writable_selection(wuss, &lo, &hi))
    {
      writable_remove(text, len, lo, hi);
      wuss__writable_place_caret(window, icon, lo);
      return writable_changed(wuss);
    }

    if (index == 0)
      return result_OK;

    n = index - utf8_prev(text, index);
    memmove(text + index - n, text + index, (size_t) (len - index + 1));
    wuss__writable_place_caret(window, icon, index - n);
    return writable_changed(wuss);

  case wuss_KEY_DELETE:
    *claimed = 1;
    if (writable_selection(wuss, &lo, &hi))
    {
      writable_remove(text, len, lo, hi);
      wuss__writable_place_caret(window, icon, lo);
      return writable_changed(wuss);
    }

    if (index == len)
      return result_OK;

    n = utf8_decode(text + index, len - index, &codepoint);
    memmove(text + index, text + index + n, (size_t) (len - index - n + 1));
    wuss__writable_place_caret(window, icon, index);
    return writable_changed(wuss);

  default:
    /* printable codepoints only: not C0/C1 controls or DEL, and not the key
     * constants above U+10FFFF, which utf8_encode refuses */
    if (code < 0x20 || (code >= 0x7F && code <= 0x9F))
      return result_OK;

    /* a key the rule refuses goes on to the task */
    rule = wuss__validation_rule(window, icon->spec.validation);
    if (!wuss__validation_allows(rule, (unsigned long) code))
      return result_OK;

    n = utf8_encode((unsigned long) code, utf8);
    if (n == 0)
      return result_OK;

    *claimed = 1;

    /* typing replaces the selection */
    replaced = writable_selection(wuss, &lo, &hi);
    if (replaced)
    {
      len   = writable_remove(text, len, lo, hi);
      index = lo;
    }

    if (len + n >= icon->spec.u.writable.size)
    {
      if (!replaced)
        return result_OK;

      /* full, but the selection went */
      wuss__writable_place_caret(window, icon, index);
      return writable_changed(wuss);
    }

    memmove(text + index + n, text + index, (size_t) (len - index + 1));
    memcpy(text + index, utf8, (size_t) n);
    wuss__writable_place_caret(window, icon, index + n);
    return writable_changed(wuss);
  }
}

/* ----------------------------------------------------------------------- */

result_t wuss_icon_set_caret(wuss_window_t *window,
                             wuss_icon_t   *icon,
                             int            index)
{
  result_t rc;

  assert(window != NULL);

  if (icon == NULL)
  {
    if (window->wuss->caret.window == window)
      wuss__caret_clear(window->wuss);
    return result_OK;
  }

  if (!writable_is_live(icon))
    return result_BAD_ARG;

  rc = wuss_set_focus(window->wuss, window);
  if (rc != result_OK)
    return rc;

  wuss__writable_place_caret(window, icon, index);

  return result_OK;
}
