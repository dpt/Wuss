/* wuss/tasks/common/mdfamily.h -- a font family for an mdtext */

#ifndef TASKS_MDFAMILY_H
#define TASKS_MDFAMILY_H

#ifdef WUSS_APP

#include <stdbool.h>

#include "base/result.h"
#include "text/mdtext.h"
#include "wuss/menu.h"
#include "wuss/wuss.h"

/* which font family an mdtext draws in. Until the user picks one it follows
 * the system font. The faces are acquired from the wuss's font cache, or
 * borrowed from the wuss when name is "". */
typedef struct mdfamily
{
  char name[128]; /* current family, "Family" or "Family/Size", or "" for
                   * the system font */
  bool picked;    /* the user picked name; else it follows the system font */
}
mdfamily_t;

/* the wuss's shared font menu, listing families under its bmfonts
 * directory. Cheap to call again: it is rebuilt only when it must be. NULL
 * if out of memory. */
const wuss_menu_t *mdfamily_menu(wuss_t *wuss);

/* the index of fam's family (or family size) in the wuss's font menu, for
 * wuss_fontmenu_set_ticked, or -1 if the menu does not list it */
int mdfamily_row(const wuss_t *wuss, const mdfamily_t *fam);

/* make the family name md's: its Regular face (or its first face if it has
 * none), and its Bold, Italic and Bold Italic faces, if any. The larger
 * headers and code take faces from other families: the first three header
 * levels a larger face, where it is taller than the Regular face, and code a
 * monospaced one. Other headers use the Bold face. On failure the current
 * fonts stay. */
result_t mdfamily_load(wuss_t     *wuss,
                       mdtext_t   *md,
                       mdfamily_t *fam,
                       const char *name);

/* as mdfamily_load, but for a family the user picked: it then stays when
 * the system font changes */
result_t mdfamily_pick(wuss_t     *wuss,
                       mdtext_t   *md,
                       mdfamily_t *fam,
                       const char *name);

/* switch md to the system font's family, if it loads, else to the system
 * font itself. Call it at first and on wuss_EVENT_RELAYOUT while
 * !fam->picked: the old system font may have been released. */
void mdfamily_default(wuss_t *wuss, mdtext_t *md, mdfamily_t *fam);

/* release the faces fam acquired; call it before md is freed */
void mdfamily_release(wuss_t *wuss, mdtext_t *md, mdfamily_t *fam);

#endif /* WUSS_APP */

#endif /* TASKS_MDFAMILY_H */
