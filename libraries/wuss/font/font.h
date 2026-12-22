/* wuss/font/font.h -- wuss font registry and centralised text rendering */

#ifndef WUSS_FONT_H
#define WUSS_FONT_H

#include "geom/point.h"
#include "framebuf/bmfont.h"
#include "framebuf/screen.h"

#include "base/result.h"

#include "wuss/wuss.h"

/* The set of fonts a wuss_t was created with: wuss_FONT_SLOT_REGULAR is the
 * system font used for window titlebars and offered to tasks via
 * wuss_get_font; wuss_FONT_SLOT_BOLD, wuss_FONT_SLOT_SYMBOL,
 * wuss_FONT_SLOT_ITALIC and wuss_FONT_SLOT_BOLD_ITALIC hold optional bold,
 * symbol, italic and bold italic faces. Populated by wuss__fontset_init
 * from wuss_create's argument; a slot may later be replaced by
 * wuss_set_font_n. Fonts are borrowed, not owned. */
struct wuss_fontset
{
  /* unset slots NULL */
  bmfont_t         *fonts[wuss_MAX_FONTS];
  /* parallel to fonts[]; wuss_FONT_CLASS_NONE for an unset slot */
  wuss_font_class_t font_classes[wuss_MAX_FONTS];
  /* parallel to fonts[]; borrowed; NULL if unset or given no name */
  const char       *font_names[wuss_MAX_FONTS];
  /* parallel to fonts[]; advance of a space, measured once at init; 0 for an
   * unset slot */
  bmfont_width_t    space_widths[wuss_MAX_FONTS];
  /* slots filled from the wuss_create argument */
  int               nfonts;
};

/* Copy the first "nfonts" descriptors into "set" and NULL the rest. "nfonts"
 * has already been range-checked by the caller (0..wuss_MAX_FONTS). */
void wuss__fontset_init(struct wuss_fontset    *set,
                        const wuss_font_desc_t *fonts,
                        int                     nfonts);

/* Fill "slot" (0..wuss_MAX_FONTS-1) from "desc", measuring its space
 * advance, and widen nfonts to cover it. */
void wuss__fontset_set(struct wuss_fontset    *set,
                       int                     slot,
                       const wuss_font_desc_t *desc);

/* Make "fallback" supply the glyphs missing from every font in "set" and
 * "cache", or clear that if NULL. The fonts borrow "fallback": clear it before
 * any of them can be freed by its owner. */
void wuss__fontset_set_fallback(struct wuss_fontset *set,
                                bmfontcache_t       *cache,
                                bmfont_t            *fallback);

/* Pixel height of the font in "slot", or 0 if that slot is empty or out of
 * range. Used by wuss_create to size the titlebar to the tallest of the
 * regular and bold faces. */
int wuss__fontset_height(const struct wuss_fontset *set, int slot);

/* Pixel height of the system font (wuss_FONT_SLOT_REGULAR), or
 * WUSS_FALLBACK_FONT_HEIGHT if none is loaded. Standard sizes are derived
 * from it. */
int wuss__system_font_height(const wuss_t *wuss);

/* Cached advance of a space in "font", which must be one of "set"'s slots;
 * 0 if it isn't. Saves re-measuring it on every text layout. */
bmfont_width_t wuss__fontset_space_width(const struct wuss_fontset *set,
                                         const bmfont_t            *font);

/* The bold weight (wuss_FONT_SLOT_BOLD) when one was supplied, else the
 * system font (wuss_FONT_SLOT_REGULAR). Used for window titles and menu
 * shortcuts. */
bmfont_t *wuss__bold_font(const wuss_t *wuss);

/* Horizontal pixels between a menu shortcut's keycap box edge and its label. */
#define WUSS_SHORTCUT_BOX_PAD 4

/* A menu shortcut label is drawn in the bold weight, except each
 * WUSS_MENU_SHIFT which comes from the symbol font (the text faces lack it)
 * when there is one, inside a rounded keycap box the caller draws.
 * wuss__shortcut_measure returns the width of that box, label plus
 * WUSS_SHORTCUT_BOX_PAD either side; wuss__shortcut_draw draws just the
 * label with its baseline starting at "pos". */
bmfont_width_t wuss__shortcut_measure(const wuss_t *wuss, const char *label);
void wuss__shortcut_draw(const wuss_t  *wuss,
                         screen_t      *scr,
                         const char    *label,
                         colour_t       fg,
                         colour_t       bg,
                         const point_t *pos);

/* Centralised text rendering. wuss__text_draw passes through to bmfont_draw
 * (pos/end_pos are baseline positions, per bmfont_draw's contract), but
 * draws with a transparent background where "bg" would be filled with a
 * pattern or dither (see wuss__text_ground). Kept alongside
 * wuss__text_measure for a single point of policy. */
result_t wuss__text_measure(bmfont_t       *font,
                            const char     *text,
                            int             len,
                            bmfont_width_t  target_width,
                            int            *split_point,
                            bmfont_width_t *actual_width);
result_t wuss__text_draw(const wuss_t  *wuss,
                         bmfont_t      *font,
                         screen_t      *scr,
                         const char    *text,
                         int            len,
                         colour_t       fg,
                         colour_t       bg,
                         const point_t *pos,
                         point_t       *end_pos);

/* Pixel width of the whole NUL-terminated "text" in "font"; 0 if either is
 * NULL or the measure fails. The one way to size a string that is not being
 * split or truncated. */
bmfont_width_t wuss__text_width(bmfont_t *font, const char *text);

/* wuss__text_draw for the whole NUL-terminated "text". */
result_t wuss__text_draw_str(const wuss_t  *wuss,
                             bmfont_t      *font,
                             screen_t      *scr,
                             const char    *text,
                             colour_t       fg,
                             colour_t       bg,
                             const point_t *pos,
                             point_t       *end_pos);

#endif /* WUSS_FONT_H */
