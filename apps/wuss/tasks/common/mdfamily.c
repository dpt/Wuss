/* wuss/tasks/common/mdfamily.c -- a font family for an mdtext */

#ifdef WUSS_APP

#include <string.h>

#ifdef FORTIFY
#include "fortify/fortify.h"
#endif

#include "base/utils.h"
#include "framebuf/bmfont.h"
#include "framebuf/bmfontcache.h"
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

static void mdfamily_release_faces(bmfontcache_t *cache,
                                   bmfont_t      *faces[mdspans__LIMIT])
{
  int i;

  for (i = 0; i < mdspans__LIMIT; i++)
    if (faces[i] != NULL)
      bmfontcache_release(cache, faces[i]);
}

void mdfamily_release(wuss_t *wuss, mdtext_t *md, mdfamily_t *fam)
{
  bmfontcache_t *cache;

  if (fam->name[0] == '\0')
    return; /* the system font is the wuss's, not ours */

  cache = wuss_get_font_cache(wuss);
  bmfontcache_release(cache, md->font);
  mdfamily_release_faces(cache, md->faces);
}

static int mdfamily_font_height(bmfont_t *font)
{
  int height;

  bmfont_get_info(font, NULL, &height, NULL, NULL);
  return height;
}

/* acquire the font a "Family Style" label names, or NULL if it won't load */
static bmfont_t *mdfamily_acquire_label(wuss_t *wuss, const char *label)
{
  char      path[DPTLIB_MAXPATH];
  bmfont_t *font;

  if (bmfontfamily_label_path(pathf("%s/resources/bmfonts",
                                    wuss_get_resources(wuss)),
                              label, path, sizeof(path)) != result_OK ||
      bmfontcache_acquire(wuss_get_font_cache(wuss), path, &font) !=
      result_OK)
    return NULL;

  return font;
}

/* Acquire the header and code faces to go with the regular face 'font'. Few
 * families come in several sizes or have a monospaced face, so these come
 * from fixed families. A face that is no use stays NULL: mdtext then tints
 * its spans. bold_path is the family's Bold face, or NULL. */
static void mdfamily_acquire_extras(wuss_t     *wuss,
                                    bmfont_t   *font,
                                    const char *bold_path,
                                    bmfont_t   *faces[mdspans__LIMIT])
{
  static const char *const headers[] =
  {
    "DPT-Digits/20 Bold", "DPT-Digits/20 Regular", "DPT-Digits/10 Bold"
  };

  bmfontcache_t *cache;
  int            body;
  int            i;
  bmfont_t      *face;

  cache = wuss_get_font_cache(wuss);
  body  = mdfamily_font_height(font);

  for (i = 0; i <= mdspans_HEADER6 - mdspans_HEADER1; i++)
  {
    face = NULL;
    if (i < NELEMS(headers))
      face = mdfamily_acquire_label(wuss, headers[i]);
    if (face != NULL && mdfamily_font_height(face) <= body)
    {
      bmfontcache_release(cache, face); /* not larger than the body text */
      face = NULL;
    }
    if (face == NULL && bold_path != NULL &&
        bmfontcache_acquire(cache, bold_path, &face) != result_OK)
      face = NULL;
    faces[mdspans_HEADER1 + i] = face;
  }

  /* the taller face suits body text of about its own height */
  face = mdfamily_acquire_label(wuss, body >= 14
                                      ? "RISC-OS-SystemTall Regular"
                                      : "RISC-OS-System Regular");
  if (face == font)
  {
    bmfontcache_release(cache, face); /* would not stand out */
    face = NULL;
  }
  faces[mdspans_CODE] = face;
}

result_t mdfamily_load(wuss_t     *wuss,
                       mdtext_t   *md,
                       mdfamily_t *fam,
                       const char *name)
{
  static const struct
  {
    mdspans_style_t       style;
    bmfontfamily_weight_t weight;
    bmfontfamily_slant_t  slant;
  }
  styles[] =
  {
    { mdspans_BOLD,        bmfontfamily_WEIGHT_BOLD,
      bmfontfamily_SLANT_UPRIGHT },
    { mdspans_ITALIC,      bmfontfamily_WEIGHT_REGULAR,
      bmfontfamily_SLANT_ITALIC  },
    { mdspans_BOLD_ITALIC, bmfontfamily_WEIGHT_BOLD,
      bmfontfamily_SLANT_ITALIC  }
  };

  result_t            rc;
  bmfontfamily_t     *family;
  const bmfontface_t *face;
  int                 size;
  bmfontcache_t      *cache;
  bmfont_t           *font;
  bmfont_t           *faces[mdspans__LIMIT] = { NULL };
  int                 i;
  bmfont_t           *styled;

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

  for (i = 0; i < NELEMS(styles); i++)
  {
    face = bmfontfamily_find_sized(family, size, styles[i].weight,
                                   styles[i].slant);
    if (face == NULL)
      continue;

    rc = bmfontcache_acquire(cache, face->path, &styled);
    if (rc != result_OK)
    {
      bmfontfamily_destroy(family);
      mdfamily_release_faces(cache, faces);
      bmfontcache_release(cache, font);
      return rc;
    }
    faces[styles[i].style] = styled;
  }

  face = bmfontfamily_find_sized(family, size, bmfontfamily_WEIGHT_BOLD,
                                 bmfontfamily_SLANT_UPRIGHT);
  mdfamily_acquire_extras(wuss, font, face != NULL ? face->path : NULL,
                          faces);
  bmfontfamily_destroy(family);

  mdfamily_release(wuss, md, fam);
  md->font = font;
  memcpy(md->faces, faces, sizeof(md->faces));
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
  int         i;

  fam->picked = false;

  sysname = wuss_get_font_name_n(wuss, wuss_FONT_SLOT_REGULAR);
  if (sysname != NULL &&
      bmfontfamily_split_label(sysname, family, sizeof(family), &style) ==
      result_OK &&
      mdfamily_load(wuss, md, fam, family) == result_OK)
    return;

  mdfamily_release(wuss, md, fam);
  md->font = wuss_get_font(wuss);
  for (i = mdspans_HEADER1; i <= mdspans_HEADER6; i++)
    md->faces[i] = wuss_get_font_n(wuss, wuss_FONT_SLOT_BOLD);
  md->faces[mdspans_BOLD]        = wuss_get_font_n(wuss,
                                                   wuss_FONT_SLOT_BOLD);
  md->faces[mdspans_ITALIC]      = wuss_get_font_n(wuss,
                                                   wuss_FONT_SLOT_ITALIC);
  md->faces[mdspans_CODE]        = NULL;
  md->faces[mdspans_BOLD_ITALIC] = wuss_get_font_n(wuss,
                                                   wuss_FONT_SLOT_BOLD_ITALIC);
  fam->name[0]                   = '\0';
}

#endif /* WUSS_APP */
