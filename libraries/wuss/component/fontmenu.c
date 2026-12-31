/* wuss/component/fontmenu.c -- a menu of the available bitmap fonts */

#include <stddef.h>
#include <stdlib.h>
#include <string.h>

#ifdef FORTIFY
#include "fortify/fortify.h"
#endif

#include "base/result.h"
#include "framebuf/bmfont.h"
#include "framebuf/bmfontfamily.h"

#include "wuss/menu.h"
#include "wuss/task.h"
#include "wuss/wuss.h"

#include "wuss/component/fontmenu.h"

#include "../core/types.h"
#include "../core/alloc.h"

/* ----------------------------------------------------------------------- */

/* One per wuss_t, rebuilt lazily when the caller's dir or flags change and
 * freed by wuss_destroy. names[] holds every label, sorted family first, and
 * is what an index means to the public API. The menu rows borrow their text
 * from it: one row per name when flat, or with wuss_FONTMENU_NESTED one row
 * per family (text from families[]) whose submenu subs[f] is a slice of
 * subitems[] -- the style part of each of that family's names. With
 * wuss_FONTMENU_FAMILIES the slices hold a family's sizes instead, and an
 * unsized family is a plain row with an empty slice (families[f] NULL). */
struct wuss__fontmenu
{
  char                 *dir;       /* owned copy; whose fonts the menu was
                                    * built from -- callers pass a pathf()
                                    * scratch pointer, so this cannot just
                                    * borrow it */
  wuss_menu_t          *menu;
  char                **names;     /* owned; sorted labels */
  char                **families;  /* NESTED: owned family names, one per
                                    * top-level row */
  wuss_menu_t          *subs;      /* NESTED: one submenu per family row */
  wuss_menu_item_t     *subitems;  /* NESTED: nnames rows, sliced by subs */
  wuss_fontmenu_flags_t flags;     /* what the menu was built with */
  int                   nnames;
};

/* Free fm's owned blocks, leaving every pointer cleared so the next call
 * rebuilds from scratch. Tolerates a partly built fm for unwinding. */
static void fontmenu_clear(const alloc_t *alloc, struct wuss__fontmenu *fm)
{
  int i;

  if (fm->families != NULL)
    for (i = 0; i < fm->menu->nitems; i++)
      alloc->free(fm->families[i]);
  alloc->free(fm->families);
  alloc->free(fm->subitems);
  alloc->free(fm->subs);
  if (fm->menu != NULL)
  {
    alloc->free((void *) fm->menu->items); /* discard const */
    alloc->free((void *) fm->menu->title); /* discard const */
    alloc->free(fm->menu);
  }
  for (i = 0; i < fm->nnames; i++)
    alloc->free(fm->names[i]);
  alloc->free(fm->names);
  alloc->free(fm->dir);
  fm->dir      = NULL;
  fm->menu     = NULL;
  fm->names    = NULL;
  fm->nnames   = 0;
  fm->families = NULL;
  fm->subs     = NULL;
  fm->subitems = NULL;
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

/* Growable list of name copies, filled by the enumerate callback. Routed
 * through the caller's hooks so even the scratch never touches raw
 * stdlib. */
typedef struct fontmenu_names
{
  const alloc_t      *alloc;    /* borrowed; the resolved hooks */
  const wuss_t       *wuss;     /* borrowed; consulted to skip SYSTEM fonts,
                                 * or NULL to skip nothing */
  char              **names;
  int                 families; /* keep only the family part of each name */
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

/* Length of the family part of "Family Style": up to the last space, or the
 * whole name if it has none. */
static size_t family_len(const char *name)
{
  const char *space;

  space = strrchr(name, ' ');
  return space != NULL ? (size_t) (space - name) : strlen(name);
}

/* True if names a and b share a family. */
static int same_family(const char *a, const char *b)
{
  size_t len;

  len = family_len(a);
  return len == family_len(b) && strncmp(a, b, len) == 0;
}

/* Family first, then style, so a family's faces stay together even when
 * another family's name extends it ("Foo Italic", "Foo Sans Bold"). Styles
 * go by weight then slant: Light, Light-Italic, Regular, Italic, Bold... */
static int name_cmp(const void *a, const void *b)
{
  const char *na;
  const char *nb;
  size_t      la;
  size_t      lb;
  int         c;

  na = *(const char *const *) a;
  nb = *(const char *const *) b;
  la = family_len(na);
  lb = family_len(nb);

  c = strncmp(na, nb, MIN(la, lb));
  if (c != 0)
    return c;
  if (la != lb)
    return la < lb ? -1 : 1;
  /* a name with no space is all family: no style to weigh */
  if (na[la] == '\0' || nb[lb] == '\0')
    return strcmp(na + la, nb + lb);
  return bmfontfamily_style_cmp(na + la + 1, nb + lb + 1);
}

/* Length of the family part of "Family/Size": up to the '/', or the whole
 * name if it has none. */
static size_t unsized_len(const char *name)
{
  const char *slash;

  slash = strchr(name, '/');
  return slash != NULL ? (size_t) (slash - name) : strlen(name);
}

/* Family names, with a family's sizes together and smallest first. */
static int family_cmp(const void *a, const void *b)
{
  const char *na;
  const char *nb;
  size_t      la;
  size_t      lb;
  int         c;

  na = *(const char *const *) a;
  nb = *(const char *const *) b;
  la = unsized_len(na);
  lb = unsized_len(nb);

  c = strncmp(na, nb, MIN(la, lb));
  if (c != 0)
    return c;
  if (la != lb)
    return la < lb ? -1 : 1;
  if (na[la] == '\0' || nb[lb] == '\0')
    return strcmp(na + la, nb + lb);
  return atoi(na + la + 1) - atoi(nb + lb + 1);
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

/* ----------------------------------------------------------------------- */

/* True if sorted name b continues a's group: for faces, the same family;
 * for sizes, the same family and both sized. */
static int same_group(const char *a, const char *b, int sizes)
{
  size_t len;

  if (!sizes)
    return same_family(a, b);

  len = unsized_len(a);
  return len == unsized_len(b) && strncmp(a, b, len) == 0 &&
         a[len] == '/' && b[len] == '/';
}

/* Build the grouped rows and their submenus into fm, whose top-level
 * items[] has room for one row per name. For NESTED, a family's faces;
 * with sizes (FAMILIES), a family's sizes, an unsized family being a plain
 * row. Returns the row count, or -1 on OOM (fm is left for fontmenu_clear
 * to unwind). */
static int build_nested(const alloc_t         *alloc,
                        struct wuss__fontmenu *fm,
                        wuss_menu_item_t      *items,
                        int                    sizes)
{
  const char *name;
  size_t      len;
  int         nfam;
  int         i;

  fm->families = alloc->malloc((size_t) fm->nnames * sizeof(*fm->families));
  fm->subs     = alloc->malloc((size_t) fm->nnames * sizeof(*fm->subs));
  fm->subitems = alloc->malloc((size_t) fm->nnames * sizeof(*fm->subitems));
  if (fm->families == NULL || fm->subs == NULL || fm->subitems == NULL)
    return -1;
  memset(fm->subitems, 0, (size_t) fm->nnames * sizeof(*fm->subitems));

  nfam = 0;
  for (i = 0; i < fm->nnames; i++)
  {
    name = fm->names[i];
    len  = sizes ? unsized_len(name) : family_len(name);

    if (sizes && name[len] == '\0')
    {
      /* an unsized family: a plain row, with an empty slice for
       * wuss_fontmenu_selected and the ticks to find its name by */
      fm->families[nfam]     = NULL;
      fm->subs[nfam].title   = NULL;
      fm->subs[nfam].items   = &fm->subitems[i];
      fm->subs[nfam].nitems  = 0;
      items[nfam].text       = name;
      nfam++;
      fm->menu->nitems = nfam;
      continue;
    }

    if (i == 0 || !same_group(fm->names[i - 1], name, sizes))
    {
      fm->families[nfam] = alloc->malloc(len + 1);
      if (fm->families[nfam] == NULL)
        return -1;
      memcpy(fm->families[nfam], name, len);
      fm->families[nfam][len] = '\0';

      fm->subs[nfam].title  = fm->families[nfam];
      fm->subs[nfam].items  = &fm->subitems[i];
      fm->subs[nfam].nitems = 0;

      items[nfam].text    = fm->families[nfam];
      items[nfam].submenu = &fm->subs[nfam];
      nfam++;
      fm->menu->nitems = nfam; /* so fontmenu_clear frees families[] */
    }

    fm->subitems[i].text = name[len] != '\0' ? name + len + 1 : name;
    fm->subs[nfam - 1].nitems++;
  }

  return nfam;
}

/* Build fm->menu over fm->names: faces grouped by family if nested, family
 * sizes grouped by family if families, else one row per name. On failure
 * everything taken is freed. */
static result_t build_menu(const alloc_t         *alloc,
                           struct wuss__fontmenu *fm,
                           const char            *title,
                           int                    nested,
                           int                    families)
{
  wuss_menu_item_t *items;
  int               i;

  items = NULL;

  fm->menu = alloc->malloc(sizeof(*fm->menu));
  if (fm->menu == NULL)
    goto oom;
  fm->menu->title  = NULL;
  fm->menu->items  = NULL;
  fm->menu->nitems = 0;

  fm->menu->title = alloc_strdup(alloc, title ? title : "Font");
  if (fm->menu->title == NULL)
    goto oom;

  if (fm->nnames == 0)
    return result_OK;

  items = alloc->malloc((size_t) fm->nnames * sizeof(*items));
  if (items == NULL)
    goto oom;
  memset(items, 0, (size_t) fm->nnames * sizeof(*items));
  fm->menu->items = items;

  if (nested || families)
  {
    if (build_nested(alloc, fm, items, families) < 0)
      goto oom;
  }
  else
  {
    for (i = 0; i < fm->nnames; i++)
      items[i].text = fm->names[i];
    fm->menu->nitems = fm->nnames;
  }

  return result_OK;

oom:
  fontmenu_clear(alloc, fm);
  return result_OOM;
}

/* (Re)build fm from dir's fonts, less any wuss's SYSTEM-class ones unless
 * flags has wuss_FONTMENU_SYSTEM, and less the proportional ones if it has
 * wuss_FONTMENU_MONOSPACE. */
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
  int              nested;

  alloc = &wuss->alloc;

  fontmenu_clear(alloc, fm);

  /* copy dir before enumerating: callers pass a pathf() scratch pointer,
   * which bmfont_enumerate's own per-entry pathf calls clobber -- copied
   * afterwards, fm->dir would hold the last font's path, never match again
   * and so rebuild the menu (discarding its ticks) on every call */
  dir_copy = alloc_strdup(alloc, dir);
  if (dir_copy == NULL)
    return result_OOM;

  nested = (flags & wuss_FONTMENU_NESTED) != 0;

  memset(&nl, 0, sizeof(nl));
  nl.alloc    = alloc;
  nl.wuss     = (flags & wuss_FONTMENU_SYSTEM) != 0 ? NULL : wuss;
  nl.families = !nested && (flags & wuss_FONTMENU_FAMILIES) != 0;

  if ((flags & wuss_FONTMENU_MONOSPACE) != 0)
    rc = bmfont_enumerate_monospace(dir, collect_name, &nl);
  else
    rc = bmfont_enumerate(dir, collect_name, &nl);
  if (rc != result_OK)
  {
    fontmenu_names_free(&nl);
    alloc->free(dir_copy);
    return nl.oom ? result_OOM : rc;
  }

  /* bare family names have no style to weigh: plain order suits them */
  if (nl.n > 1)
    qsort(nl.names, (size_t) nl.n, sizeof(nl.names[0]),
          nl.families ? family_cmp : name_cmp);
  if (nl.families)
    fontmenu_names_uniq(&nl);

  /* fm takes the names over */
  fm->names  = nl.names;
  fm->nnames = nl.n;

  rc = build_menu(alloc, fm, title, nested, nl.families);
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

  memset(fm, 0, sizeof(*fm));
  fm->flags = wuss_FONTMENU_NONE;

  owner->fontmenu = fm;
  return fm;
}

/* wuss's font menu state if a menu has been built, else NULL. */
static struct wuss__fontmenu *fontmenu_built(const wuss_t *wuss)
{
  if (wuss == NULL || wuss->fontmenu == NULL || wuss->fontmenu->menu == NULL)
    return NULL;

  return wuss->fontmenu;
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

int wuss_fontmenu_count(const wuss_t *wuss)
{
  struct wuss__fontmenu *fm;

  fm = fontmenu_built(wuss);
  return fm != NULL ? fm->nnames : 0;
}

const char *wuss_fontmenu_name(const wuss_t *wuss, int index)
{
  struct wuss__fontmenu *fm;

  fm = fontmenu_built(wuss);
  if (fm == NULL || index < 0 || index >= fm->nnames)
    return NULL;

  return fm->names[index];
}

const char *wuss_fontmenu_selected(const wuss_t       *wuss,
                                   const wuss_event_t *ev)
{
  struct wuss__fontmenu *fm;
  int index;
  int f;

  fm = fontmenu_built(wuss);
  if (fm == NULL)
    return NULL;

  if (fm->subs == NULL)
  {
    index = wuss_menu_select_index(ev, fm->menu);
    return index >= 0 ? fm->names[index] : NULL;
  }

  /* a plain row: an unsized family */
  f = wuss_menu_select_index(ev, fm->menu);
  if (f >= 0 && fm->subs[f].nitems == 0)
    return fm->names[fm->subs[f].items - fm->subitems];

  for (f = 0; f < fm->menu->nitems; f++)
  {
    index = wuss_menu_select_index(ev, &fm->subs[f]);
    if (index >= 0)
      return fm->names[fm->subs[f].items - fm->subitems + index];
  }

  return NULL;
}

void wuss_fontmenu_set_ticked_live(const wuss_t      *wuss,
                                   wuss_menu_handle_t handle,
                                   int                index)
{
  struct wuss__fontmenu *fm;
  int family;
  int f;
  int row;

  fm = fontmenu_built(wuss);
  if (fm == NULL)
    return;

  if (fm->subs == NULL)
  {
    wuss_menu_tick_exclusive_live(handle, fm->menu, index);
    return;
  }

  /* tick the face in its family's submenu and the family's own row */
  family = -1;
  for (f = 0; f < fm->menu->nitems; f++)
  {
    row = index - (int) (fm->subs[f].items - fm->subitems);
    if (fm->subs[f].nitems == 0)
    {
      /* a plain row has no submenu to tick */
      if (row == 0)
        family = f;
      continue;
    }
    if (row < 0 || row >= fm->subs[f].nitems)
      row = -1;
    else
      family = f;
    wuss_menu_tick_exclusive_live(handle, &fm->subs[f], row);
  }
  wuss_menu_tick_exclusive_live(handle, fm->menu, family);
}

void wuss_fontmenu_set_ticked(const wuss_t *wuss, int index)
{
  wuss_fontmenu_set_ticked_live(wuss, NULL, index);
}
