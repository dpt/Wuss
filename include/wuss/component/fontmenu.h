/* wuss/component/fontmenu.h -- a menu of the available bitmap fonts */

/**
 * \file fontmenu.h
 *
 * A shared wuss component: one pop-up menu per wuss_t listing the bitmap
 * fonts in a directory, the RISC OS Toolbox FontMenu in miniature.
 *
 * Each wuss_t owns one instance, not a handle per caller, and frees it in
 * wuss_destroy. wuss_fontmenu_menu() builds it (or rebuilds it, if \p dir or
 * \p flags differ from the call that built it) and hands back a plain
 * wuss_menu_t (see wuss/menu.h): one leaf item per font, alphabetically
 * sorted, its label the font's leafname sans ".png" -- or one item per
 * family with a submenu of its faces (\ref wuss_FONTMENU_NESTED). A task
 * opens it with wuss_menu_open and, in its wuss_EVENT_MENU_SELECT case,
 * calls wuss_fontmenu_selected to turn the event back into a font name -- no
 * indexing into menu->items by hand.
 *
 * Built only when WUSS_COMPONENTS is defined (which implies WUSS_MENUS).
 */

#ifndef WUSS_COMPONENT_FONTMENU_H
#define WUSS_COMPONENT_FONTMENU_H

#ifdef __cplusplus
extern "C"
{
#endif

#include "base/result.h"

#include "wuss/menu.h"
#include "wuss/task.h"
#include "wuss/wuss.h"

/* ----------------------------------------------------------------------- */

/** Options for wuss_fontmenu_menu. */
typedef enum wuss_fontmenu_flags
{
  wuss_FONTMENU_NONE     = 0,

  /**
   * List families, not faces: one item per family, labelled with the family
   * name alone, e.g. "GrongyUI". A family with size folders has a submenu of
   * its sizes, e.g. "10" and "20". wuss_fontmenu_selected then returns the
   * family name, or "Family/Size" for a size, e.g. "DPT-Digits/20"; pick a
   * face from it with bmfontfamily_scan and friends.
   */
  wuss_FONTMENU_FAMILIES = 1 << 0,

  /**
   * List families with a submenu of faces: one item per family, labelled
   * with the family name, whose submenu lists that family's styles, e.g.
   * "Bold". wuss_fontmenu_selected still returns the whole "Family Style"
   * label. Overrides \ref wuss_FONTMENU_FAMILIES.
   */
  wuss_FONTMENU_NESTED   = 1 << 1,

  /**
   * List the \ref wuss_FONT_CLASS_SYSTEM fonts too, for a caller that edits
   * fonts rather than picks one for text.
   */
  wuss_FONTMENU_SYSTEM   = 1 << 2,

  /**
   * List only the monospaced fonts (see bmfont_is_monospace), for a caller
   * that lines text up in columns. Combines with the other flags. With \ref
   * wuss_FONTMENU_FAMILIES, a family is listed if any face of it is
   * monospaced. Building the menu loads every font, so it is slower.
   */
  wuss_FONTMENU_MONOSPACE = 1 << 3
}
wuss_fontmenu_flags_t;

/**
 * \p wuss's font menu to hand to wuss_menu_open, built (or rebuilt, if \p
 * dir or \p flags differ from the call that built it) from the fonts under
 * \p dir (see bmfont_enumerate): one leaf item per face, alphabetically
 * sorted, its label "Family Style", e.g. "GrongyUI Bold" -- or one per
 * family with \ref wuss_FONTMENU_FAMILIES.
 *
 * Because the menu is shared, two callers wanting different directories open
 * at once cannot each have it wired into their tree at the same time --
 * rebuild it from a wuss_EVENT_PRE_SUBMENU_OPEN handler instead, the way the
 * colour menu's fg/bg split does (see apps/wuss/tasks/reading/reading.c).
 *
 * \param[in] wuss  Owner of the menu, also consulted for fonts to leave out.
 *                  Any wuss_create font slot (see \ref wuss_font_desc_t)
 *                  whose class is \ref wuss_FONT_CLASS_SYSTEM and whose name
 *                  matches a scanned label or its family name is skipped --
 *                  e.g. the symbol font wuss itself draws menu ticks and
 *                  submenu arrows from, which is not meant to be picked as a
 *                  text font. \ref wuss_FONTMENU_SYSTEM keeps them.
 * \param[in] dir   Directory to scan for fonts.
 * \param[in] title Menu caption, borrowed and copied; NULL for "Font".
 * \param[in] flags A set of wuss_FONTMENU_* values.
 * \return The menu, borrowed and valid until the next call that rebuilds it,
 *         or NULL if \p wuss or \p dir is NULL or the build failed (OOM or
 *         \p dir could not be opened).
 */
const wuss_menu_t *wuss_fontmenu_menu(const wuss_t         *wuss,
                                      const char           *dir,
                                      const char           *title,
                                      wuss_fontmenu_flags_t flags);

/**
 * Resolve a wuss_EVENT_MENU_SELECT event to the picked font's name.
 *
 * Call from the task's wuss_EVENT_MENU_SELECT case. Returns NULL -- not a
 * match -- unless \p ev is a MENU_SELECT whose menu is \p wuss's font menu.
 *
 * \param[in] wuss Owner, as for wuss_fontmenu_menu.
 * \param[in] ev   The event passed to the task's handle callback.
 * \return The selected font's name -- its family name if the menu was built
 *         with \ref wuss_FONTMENU_FAMILIES -- (borrowed, valid until the
 *         next call that rebuilds the menu), or NULL if \p ev is not the
 *         font menu's.
 */
const char *wuss_fontmenu_selected(const wuss_t       *wuss,
                                   const wuss_event_t *ev);

/**
 * The number of fonts the menu lists: faces, or families with \ref
 * wuss_FONTMENU_FAMILIES. With \ref wuss_FONTMENU_NESTED this counts faces,
 * not the top-level rows.
 *
 * \param[in] wuss Owner, as for wuss_fontmenu_menu.
 * \return The count, or 0 if the menu has not been built yet.
 */
int wuss_fontmenu_count(const wuss_t *wuss);

/**
 * The name of font \p index, in the menu's sorted order: what
 * wuss_fontmenu_selected returns for that font.
 *
 * \param[in] wuss  Owner, as for wuss_fontmenu_menu.
 * \param[in] index Font index, 0 to wuss_fontmenu_count - 1.
 * \return The name (borrowed, valid until the next call that rebuilds the
 *         menu), or NULL if \p index is out of range or the menu has not
 *         been built yet.
 */
const char *wuss_fontmenu_name(const wuss_t *wuss, int index);

/**
 * Tick font \p index and untick every other font, so the menu shows which
 * font is currently in use. With \ref wuss_FONTMENU_NESTED, or a sized
 * family with \ref wuss_FONTMENU_FAMILIES, the font's family row is ticked
 * too. The menu is caller-displayed, not redrawn here -- call before
 * wuss_menu_open (or reopen the menu) for the tick to be seen, or use
 * wuss_fontmenu_set_ticked_live. Affects every caller sharing \p wuss's
 * menu.
 *
 * \param[in] wuss  Owner, as for wuss_fontmenu_menu.
 * \param[in] index Font index (see wuss_fontmenu_name) to tick, or -1 to
 *                  untick every row (e.g. when a font outside the menu, such
 *                  as the wuss system font, is in use). Out-of-range values
 *                  other than -1 still untick every row. A no-op if the menu
 *                  has not been built yet (call wuss_fontmenu_menu first).
 */
void wuss_fontmenu_set_ticked(const wuss_t *wuss, int index);

/**
 * As wuss_fontmenu_set_ticked, then redraw the changed rows of any of the
 * menu's levels open in \p handle's chain (see
 * wuss_menu_tick_exclusive_live).
 *
 * \param[in] wuss   Owner, as for wuss_fontmenu_menu.
 * \param[in] handle Chain handle from wuss_menu_open, or NULL.
 * \param[in] index  As for wuss_fontmenu_set_ticked.
 */
void wuss_fontmenu_set_ticked_live(const wuss_t      *wuss,
                                   wuss_menu_handle_t handle,
                                   int                index);

#ifdef __cplusplus
}
#endif

#endif /* WUSS_COMPONENT_FONTMENU_H */
