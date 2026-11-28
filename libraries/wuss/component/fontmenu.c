/* wuss/component/fontmenu.c -- a menu of the available bitmap fonts */

#include <stddef.h>
#include <stdlib.h>
#include <string.h>

#ifdef FORTIFY
#include "fortify/fortify.h"
#endif

#include "base/result.h"
#include "framebuf/bmfont.h"

#include "wuss/menu.h"
#include "wuss/task.h"
#include "wuss/wuss.h"

#include "wuss/component/fontmenu.h"

#include "../core/types.h"
#include "../core/alloc.h"

/* ----------------------------------------------------------------------- */

/* ponytail: flat list, one item per face (or, with wuss_FONTMENU_FAMILIES,
 * per family), no family/weight grouping into submenus.
 * wuss_fontmenu_selected then needs only a single pointer compare. Add a
 * grouping pass (and widen the identity check to the submenus) if a font
 * directory ever gets big enough to want it. One per wuss_t, rebuilt lazily
 * when the caller's dir or flags change and freed by wuss_destroy. */
struct wuss__fontmenu
{
  char                 *dir;   /* owned copy; whose fonts the menu was built
                                * from -- callers pass a pathf() scratch
                                * pointer, so this cannot just borrow it */
  wuss_fontmenu_flags_t flags; /* what the menu was built with */
  wuss_menu_t          *menu;
};

/* Free fm's owned blocks -- text, items, title, node, dir -- leaving
 * fm->menu/fm->dir cleared so the next call rebuilds from scratch.
 * Tolerates NULL text for partial unwinding. */
static void fontmenu_clear(const alloc_t *alloc, struct wuss__fontmenu *fm)
{
  int i;

  if (fm->menu != NULL)
  {
    for (i = 0; i < fm->menu->nitems; i++)
      alloc->free((void *) fm->menu->items[i].text); /* discard const */
    alloc->free((void *) fm->menu->items);           /* discard const */
    alloc->free((void *) fm->menu->title);           /* discard const */
    alloc->free(fm->menu);
  }
  alloc->free(fm->dir);
  fm->menu = NULL;
  fm->dir  = NULL;
}

void wuss__fontmenu_free(wuss_t *wuss)
{
  if (wuss->fontmenu == NULL)
    return;

  fontmenu_clear(&wuss->alloc, wuss->fontmenu);
  wuss->alloc.free(wuss->fontmenu);
  wuss->fontmenu = NULL;
}

/* ----------------------------------------------------------------------- */

/* Growable list of name copies, filled by the enumerate callback. Transient:
 * freed before create returns. Routed through the caller's hooks so even the
 * scratch never touches raw stdlib. */
typedef struct fontmenu_names
{
  const alloc_t      *alloc;    /* borrowed; the resolved hooks */
  const wuss_t       *wuss;     /* borrowed; consulted to skip SYSTEM fonts,
                                 * or NULL to skip nothing */
  int                 families; /* keep only the family part of each name */
  char              **names;
  int                 n;
  int                 cap;
  int                 oom; /* a strdup/grow failed; stop and unwind */
}
fontmenu_names_t;

/* True if any wuss_create font slot names \p name and is classed SYSTEM --
 * chrome-only, not meant to be offered as a text font. A slot named for a
 * whole family ("Symbols") covers every face of it ("Symbols Regular"). */
static int is_system_font_name(const wuss_t *wuss, const char *name)
{
  int i;

  if (wuss == NULL)
    return 0;

  for (i = 0; i < wuss_MAX_FONTS; i++)
  {
    const char *slot_name = wuss_get_font_name_n(wuss, i);
    size_t      len;

    if (slot_name == NULL ||
        wuss_get_font_class_n(wuss, i) != wuss_FONT_CLASS_SYSTEM)
      continue;

    len = strlen(slot_name);
    if (strncmp(slot_name, name, len) == 0 &&
        (name[len] == '\0' || name[len] == ' '))
      return 1;
  }

  return 0;
}

static result_t collect_name(const char *name,
                             const char *path,
                             void       *opaque)
{
  fontmenu_names_t *nl = opaque;
  char             *copy;
  char             *space;

  NOT_USED(path);

  if (is_system_font_name(nl->wuss, name))
    return result_OK;

  if (array_grow_alloc(nl->alloc, (void **) &nl->names, sizeof(*nl->names),
                       nl->n, &nl->cap, 1, 8))
  {
    nl->oom = 1;
    return result_OOM;
  }

  copy = alloc_strdup(nl->alloc, name);
  if (copy == NULL)
  {
    nl->oom = 1;
    return result_OOM;
  }

  /* "MS Sans Serif Bold" -> "MS Sans Serif": the style follows the last
   * space (see bmfontfamily_label_path) */
  space = strrchr(copy, ' ');
  if (nl->families && space != NULL)
    *space = '\0';

  nl->names[nl->n++] = copy;
  return result_OK;
}

static void fontmenu_names_free(fontmenu_names_t *nl)
{
  int i;

  for (i = 0; i < nl->n; i++)
    nl->alloc->free(nl->names[i]);
  nl->alloc->free(nl->names);
  nl->names = NULL;
  nl->n = nl->cap = 0;
}

static int name_cmp(const void *a, const void *b)
{
  return strcmp(*(const char *const *) a, *(const char *const *) b);
}

/* ----------------------------------------------------------------------- */

/* Build fm->menu, copying each names[i] in (the scratch list keeps its own
 * copies). On failure everything taken is freed and fm->menu is left NULL. */
static result_t build_menu(const alloc_t         *alloc,
                           struct wuss__fontmenu *fm,
                           char                 **names,
                           int                    nnames,
                           const char            *title)
{
  wuss_menu_item_t *items;
  int               i;

  items = NULL;

  fm->menu = alloc->malloc(sizeof(*fm->menu));
  if (fm->menu == NULL)
    return result_OOM;
  fm->menu->title  = NULL;
  fm->menu->items  = NULL;
  fm->menu->nitems = 0;

  if (nnames > 0)
  {
    items = alloc->malloc((size_t) nnames * sizeof(*items));
    if (items == NULL)
    {
      fontmenu_clear(alloc, fm);
      return result_OOM;
    }
    memset(items, 0, (size_t) nnames * sizeof(*items));
    fm->menu->items  = items;
    fm->menu->nitems = nnames; /* items zeroed: fontmenu_clear's NULL-text
                                * loop is safe */
  }

  fm->menu->title = alloc_strdup(alloc, title ? title : "Font");
  if (fm->menu->title == NULL)
  {
    fontmenu_clear(alloc, fm);
    return result_OOM;
  }

  for (i = 0; i < nnames; i++)
  {
    items[i].text = alloc_strdup(alloc, names[i]);
    if (items[i].text == NULL)
    {
      fontmenu_clear(alloc, fm);
      return result_OOM;
    }
    items[i].flags   = wuss_MENU_ITEM_NONE;
    items[i].submenu = NULL;
    items[i].window  = NULL;
  }

  return result_OK;
}

/* Drop adjacent duplicate names from a sorted list -- one per family once
 * collect_name has cut the styles off. */
static void fontmenu_names_uniq(fontmenu_names_t *nl)
{
  int i;
  int j;

  if (nl->n == 0)
    return;

  j = 0;
  for (i = 1; i < nl->n; i++)
    if (strcmp(nl->names[j], nl->names[i]) == 0)
      nl->alloc->free(nl->names[i]);
    else
      nl->names[++j] = nl->names[i];
  nl->n = j + 1;
}

/* (Re)build fm from dir's fonts, less any wuss's SYSTEM-class ones. */
static result_t fontmenu_build(struct wuss__fontmenu *fm,
                               const char            *dir,
                               const char            *title,
                               const wuss_t          *wuss,
                               wuss_fontmenu_flags_t  flags)
{
  result_t         rc;
  const alloc_t   *alloc;
  char            *dir_copy;
  fontmenu_names_t nl;

  alloc = &wuss->alloc;

  fontmenu_clear(alloc, fm);

  /* copy dir before enumerating: callers pass a pathf() scratch pointer,
   * which bmfont_enumerate's own per-entry pathf calls clobber -- copied
   * afterwards, fm->dir would hold the last font's path, never match again
   * and so rebuild the menu (discarding its ticks) on every call */
  dir_copy = alloc_strdup(alloc, dir);
  if (dir_copy == NULL)
    return result_OOM;

  memset(&nl, 0, sizeof(nl));
  nl.alloc    = alloc;
  nl.wuss     = wuss;
  nl.families = (flags & wuss_FONTMENU_FAMILIES) != 0;

  rc = bmfont_enumerate(dir, collect_name, &nl);
  if (rc != result_OK)
  {
    fontmenu_names_free(&nl);
    alloc->free(dir_copy);
    return nl.oom ? result_OOM : rc;
  }

  if (nl.n > 1)
    qsort(nl.names, (size_t) nl.n, sizeof(nl.names[0]), name_cmp);
  if (nl.families)
    fontmenu_names_uniq(&nl);

  rc = build_menu(alloc, fm, nl.names, nl.n, title);
  fontmenu_names_free(&nl); /* build_menu copied what it needed */
  if (rc != result_OK)
  {
    alloc->free(dir_copy);
    return rc;
  }

  fm->dir   = dir_copy;
  fm->flags = flags;

  return result_OK;
}

/* The menu is a cache the owner keeps for its callers, so it is reached
 * through a const wuss_t. */
static struct wuss__fontmenu *fontmenu_state(const wuss_t *wuss)
{
  wuss_t                *owner;
  struct wuss__fontmenu *fm;

  owner = (wuss_t *) wuss; /* discard const: see above */
  if (owner->fontmenu != NULL)
    return owner->fontmenu;

  fm = owner->alloc.malloc(sizeof(*fm));
  if (fm == NULL)
    return NULL;

  fm->dir   = NULL;
  fm->flags = wuss_FONTMENU_NONE;
  fm->menu  = NULL;

  owner->fontmenu = fm;
  return fm;
}

/* The built menu, or NULL if wuss has not built one yet. */
static const wuss_menu_t *fontmenu_built(const wuss_t *wuss)
{
  if (wuss == NULL || wuss->fontmenu == NULL)
    return NULL;

  return wuss->fontmenu->menu;
}

/* ----------------------------------------------------------------------- */

const wuss_menu_t *wuss_fontmenu_menu(const wuss_t         *wuss,
                                      const char           *dir,
                                      const char           *title,
                                      wuss_fontmenu_flags_t flags)
{
  struct wuss__fontmenu *fm;

  if (wuss == NULL || dir == NULL)
    return NULL;

  fm = fontmenu_state(wuss);
  if (fm == NULL)
    return NULL;

  if (fm->menu == NULL || fm->dir == NULL || strcmp(dir, fm->dir) != 0 ||
      flags != fm->flags)
    if (fontmenu_build(fm, dir, title, wuss, flags) != result_OK)
      return NULL;

  return fm->menu;
}

const char *wuss_fontmenu_selected(const wuss_t       *wuss,
                                   const wuss_event_t *ev)
{
  const wuss_menu_t *menu;
  int                index;

  menu = fontmenu_built(wuss);
  if (menu == NULL)
    return NULL;

  index = wuss_menu_select_index(ev, menu);
  if (index < 0)
    return NULL;

  return menu->items[index].text;
}

void wuss_fontmenu_set_ticked(const wuss_t *wuss, int index)
{
  const wuss_menu_t *menu;
  wuss_menu_item_t  *items;
  int                i;

  menu = fontmenu_built(wuss);
  if (menu == NULL)
    return;

  /* the menu is ours to mutate; only wuss_fontmenu_menu hands it out const */
  items = (wuss_menu_item_t *) menu->items;

  for (i = 0; i < menu->nitems; i++)
    if (i == index)
      items[i].flags |= wuss_MENU_ITEM_TICKED;
    else
      items[i].flags &= ~(wuss_menu_item_flags_t) wuss_MENU_ITEM_TICKED;
}
