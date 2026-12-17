/* wuss/tasks/common/mdfamily.c -- a font family for an mdtext */

#ifdef WUSS_APP

#include <string.h>

#ifdef FORTIFY
#include "fortify/fortify.h"
#endif

#include "framebuf/bmfontfamily.h"
#include "io/path.h"
#include "wuss/component/fontmenu.h"

#include "mdfamily.h"

/* ----------------------------------------------------------------------- */

const wuss_menu_t *mdfamily_menu(wuss_t *wuss)
{
  const char *dir;

  dir = pathf("%s/resources/bmfonts", wuss_get_resources(wuss));
  return wuss_fontmenu_menu(wuss, dir, "Font", wuss_FONTMENU_FAMILIES);
}

int mdfamily_row(const wuss_t *wuss, const mdfamily_t *fam)
{
  int i;

  for (i = 0; i < wuss_fontmenu_count(wuss); i++)
    if (strcmp(wuss_fontmenu_name(wuss, i), fam->name) == 0)
      return i;

  return -1;
}

void mdfamily_release(wuss_t *wuss, mdtext_t *md, mdfamily_t *fam)
{
  bmfontcache_t *cache;

  if (fam->name[0] == '\0')
    return; /* the system font is the wuss's, not ours */

  cache = wuss_get_font_cache(wuss);
  bmfontcache_release(cache, md->font);
  if (md->bold != NULL)
    bmfontcache_release(cache, md->bold);
  if (md->italic != NULL)
    bmfontcache_release(cache, md->italic);
  if (md->bold_italic != NULL)
    bmfontcache_release(cache, md->bold_italic);
}

result_t mdfamily_load(wuss_t     *wuss,
                       mdtext_t   *md,
                       mdfamily_t *fam,
                       const char *name)
{
  result_t            rc;
  bmfontfamily_t     *family;
  const bmfontface_t *face;
  bmfontcache_t      *cache;
  bmfont_t           *font;
  bmfont_t           *bold;
  bmfont_t           *italic;
  bmfont_t           *bold_italic;
  int                 size;

  if (strcmp(name, fam->name) == 0)
    return result_OK;

  if (strlen(name) >= sizeof(fam->name))
    return result_BUFFER_OVERFLOW;

  rc = bmfontfamily_scan(NULL,
                         pathf("%s/resources/bmfonts/%s",
                               wuss_get_resources(wuss), name),
                         &family);
  if (rc != result_OK)
    return rc;

  face = bmfontfamily_find(family, bmfontfamily_WEIGHT_REGULAR,
                           bmfontfamily_SLANT_UPRIGHT);
  if (face == NULL)
    face = bmfontfamily_face(family, 0); /* a scanned family has a face */
  size = face->size; /* the other faces must match it */

  cache = wuss_get_font_cache(wuss);
  rc = bmfontcache_acquire(cache, face->path, &font);
  if (rc != result_OK)
  {
    bmfontfamily_destroy(family);
    return rc;
  }

  bold = NULL;
  face = bmfontfamily_find_sized(family, size, bmfontfamily_WEIGHT_BOLD,
                                 bmfontfamily_SLANT_UPRIGHT);
  if (face != NULL)
    rc = bmfontcache_acquire(cache, face->path, &bold);
  if (rc != result_OK)
  {
    bmfontfamily_destroy(family);
    bmfontcache_release(cache, font);
    return rc;
  }

  italic = NULL;
  face   = bmfontfamily_find_sized(family, size, bmfontfamily_WEIGHT_REGULAR,
                                   bmfontfamily_SLANT_ITALIC);
  if (face != NULL)
    rc = bmfontcache_acquire(cache, face->path, &italic);
  if (rc != result_OK)
  {
    bmfontfamily_destroy(family);
    if (bold != NULL)
      bmfontcache_release(cache, bold);
    bmfontcache_release(cache, font);
    return rc;
  }

  bold_italic = NULL;
  face        = bmfontfamily_find_sized(family, size,
                                        bmfontfamily_WEIGHT_BOLD,
                                        bmfontfamily_SLANT_ITALIC);
  if (face != NULL)
    rc = bmfontcache_acquire(cache, face->path, &bold_italic);
  bmfontfamily_destroy(family);
  if (rc != result_OK)
  {
    if (italic != NULL)
      bmfontcache_release(cache, italic);
    if (bold != NULL)
      bmfontcache_release(cache, bold);
    bmfontcache_release(cache, font);
    return rc;
  }

  mdfamily_release(wuss, md, fam);
  md->font        = font;
  md->bold        = bold;
  md->italic      = italic;
  md->bold_italic = bold_italic;
  strcpy(fam->name, name);
  return result_OK;
}

result_t mdfamily_pick(wuss_t     *wuss,
                       mdtext_t   *md,
                       mdfamily_t *fam,
                       const char *name)
{
  result_t rc;

  rc = mdfamily_load(wuss, md, fam, name);
  if (rc == result_OK)
    fam->picked = true;

  return rc;
}

/* This leaves the shared font menu alone: a relayout can come from a pick
 * in that menu, still open. */
void mdfamily_default(wuss_t *wuss, mdtext_t *md, mdfamily_t *fam)
{
  const char *sysname;
  char        family[sizeof(fam->name)];
  const char *style;

  fam->picked = false;

  sysname = wuss_get_font_name_n(wuss, wuss_FONT_SLOT_REGULAR);
  if (sysname != NULL &&
      bmfontfamily_split_label(sysname, family, sizeof(family), &style) ==
      result_OK &&
      mdfamily_load(wuss, md, fam, family) == result_OK)
    return;

  mdfamily_release(wuss, md, fam);
  md->font        = wuss_get_font(wuss);
  md->bold        = wuss_get_font_n(wuss, wuss_FONT_SLOT_BOLD);
  md->italic      = wuss_get_font_n(wuss, wuss_FONT_SLOT_ITALIC);
  md->bold_italic = wuss_get_font_n(wuss, wuss_FONT_SLOT_BOLD_ITALIC);
  fam->name[0]    = '\0';
}

#endif /* WUSS_APP */
