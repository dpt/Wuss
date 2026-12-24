/* wuss/font/registry.c -- wuss font slot registry and lookups */

#include <assert.h>
#include <limits.h>

#include "base/utils.h"
#include "framebuf/bmfont.h"

#include "wuss/wuss.h"

#include "../core/impl.h"
#include "font.h"

void wuss__fontset_init(struct wuss_fontset    *set,
                        const wuss_font_desc_t *fonts,
                        int                     nfonts)
{
  int i;

  assert(set != NULL);
  assert(nfonts >= 0 && nfonts <= wuss_MAX_FONTS);

  for (i = 0; i < wuss_MAX_FONTS; i++)
  {
    set->fonts[i]        = NULL;
    set->font_classes[i] = wuss_FONT_CLASS_NONE;
    set->font_names[i]   = NULL;
    set->space_widths[i] = 0;
  }
  set->nfonts = 0;

  for (i = 0; i < nfonts; i++)
    wuss__fontset_set(set, i, &fonts[i]);
}

void wuss__fontset_set(struct wuss_fontset    *set,
                       int                     slot,
                       const wuss_font_desc_t *desc)
{
  assert(set != NULL);
  assert(slot >= 0 && slot < wuss_MAX_FONTS);
  assert(desc != NULL);

  set->fonts[slot]        = desc->font;
  set->font_classes[slot] = desc->font_class;
  set->font_names[slot]   = desc->name;
  set->space_widths[slot] = 0;
  if (desc->font != NULL)
    wuss__text_measure(desc->font, " ", 1, INT_MAX, NULL,
                       &set->space_widths[slot]);

  set->nfonts = MAX(set->nfonts, slot + 1);
}

void wuss__fontset_set_fallback(struct wuss_fontset *set,
                                bmfontcache_t       *cache,
                                bmfont_t            *fallback)
{
  int       i;
  bmfont_t *font;

  assert(set != NULL);
  assert(cache != NULL);

  for (i = 0; i < set->nfonts; i++)
  {
    font = set->fonts[i];
    if (font != NULL)
      bmfont_set_fallback(font, (font == fallback) ? NULL : fallback);
  }

  bmfontcache_set_fallback(cache, fallback);
}

int wuss__fontset_height(const struct wuss_fontset *set, int slot)
{
  int height;

  assert(set != NULL);

  if (slot < 0 || slot >= wuss_MAX_FONTS || set->fonts[slot] == NULL)
    return 0;

  bmfont_get_info(set->fonts[slot], NULL, &height, NULL, NULL);
  return height;
}

int wuss__system_font_height(const wuss_t *wuss)
{
  int height;

  height = wuss__fontset_height(&wuss->fonts, wuss_FONT_SLOT_REGULAR);
  return (height > 0) ? height : WUSS_FALLBACK_FONT_HEIGHT;
}

bmfont_width_t wuss__fontset_space_width(const struct wuss_fontset *set,
                                         const bmfont_t            *font)
{
  int i;

  assert(set != NULL);

  for (i = 0; i < wuss_MAX_FONTS; i++)
    if (set->fonts[i] == font)
      return set->space_widths[i];

  return 0;
}

/* ----------------------------------------------------------------------- */

bmfont_t *wuss_get_font(const wuss_t *wuss)
{
  assert(wuss != NULL);

  return wuss->fonts.fonts[wuss_FONT_SLOT_REGULAR];
}

bmfont_t *wuss__bold_font(const wuss_t *wuss)
{
  assert(wuss != NULL);

  return (wuss->fonts.nfonts > wuss_FONT_SLOT_BOLD &&
          wuss->fonts.fonts[wuss_FONT_SLOT_BOLD] != NULL)
       ? wuss->fonts.fonts[wuss_FONT_SLOT_BOLD]
       : wuss->fonts.fonts[wuss_FONT_SLOT_REGULAR];
}

bmfont_t *wuss_get_font_n(const wuss_t *wuss, int index)
{
  assert(wuss != NULL);

  if (index < 0 || index >= wuss_MAX_FONTS)
    return NULL;

  return wuss->fonts.fonts[index];
}

wuss_font_class_t wuss_get_font_class_n(const wuss_t *wuss, int index)
{
  assert(wuss != NULL);

  if (index < 0 || index >= wuss_MAX_FONTS)
    return wuss_FONT_CLASS_NONE;

  return wuss->fonts.font_classes[index];
}

const char *wuss_get_font_name_n(const wuss_t *wuss, int index)
{
  assert(wuss != NULL);

  if (index < 0 || index >= wuss_MAX_FONTS)
    return NULL;

  return wuss->fonts.font_names[index];
}

bmfontcache_t *wuss_get_font_cache(const wuss_t *wuss)
{
  assert(wuss != NULL);

  return wuss->font_cache;
}
