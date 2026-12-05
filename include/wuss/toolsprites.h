/* toolsprites.h -- window furniture sprites cut from a sheet */

/**
 * \file toolsprites.h
 *
 * A toolsprites sheet holds the window furniture as one image. Rows of
 * wholly transparent pixels part the sheet into four strips. Columns of
 * wholly transparent pixels part each strip into its sprites.
 *
 * Strip 1 holds the icons, normal then pressed: back, close, up, down, left,
 * right, resize, toggle-big and toggle-small. Then blank.
 *
 * Strip 2 holds the title bar: left end, middle and right end. Then the
 * blank vertical scroll bar: well with no sausage, stored turned clockwise
 * like strip 4, so bottom end, middle and top end. A window with a resize
 * icon and no scroll bars draws it above the icon.
 *
 * Strip 3 holds the horizontal scroll bar: well left end, well middle,
 * sausage left end, middle and right end, the active sausage's three, well
 * right end.
 *
 * Strip 4 holds the vertical scroll bar, as the horizontal one but turned
 * clockwise. So the left of the strip is the bottom of the bar. The loader
 * turns each of its sprites upright.
 *
 * Transparent pixels inside a sprite stay transparent.
 *
 * The icons are square and every strip is as deep as the icons are high.
 * Each sprite carries its own one-pixel outline. Neighbouring sprites
 * overlap by that outline, and it overlies the window's outline and
 * dividers.
 */

#ifndef WUSS_TOOLSPRITES_H
#define WUSS_TOOLSPRITES_H

#ifdef __cplusplus
extern "C"
{
#endif

#include "base/result.h"
#include "framebuf/bitmap.h"

#include "wuss/wuss.h"

/** The sprites of a toolsprites sheet. */
typedef enum wuss_toolsprite
{
  /* strip 1: icons */
  wuss_TOOLSPRITE_BACK,
  wuss_TOOLSPRITE_BACK_PRESSED,
  wuss_TOOLSPRITE_CLOSE,
  wuss_TOOLSPRITE_CLOSE_PRESSED,
  wuss_TOOLSPRITE_UP,
  wuss_TOOLSPRITE_UP_PRESSED,
  wuss_TOOLSPRITE_DOWN,
  wuss_TOOLSPRITE_DOWN_PRESSED,
  wuss_TOOLSPRITE_LEFT,
  wuss_TOOLSPRITE_LEFT_PRESSED,
  wuss_TOOLSPRITE_RIGHT,
  wuss_TOOLSPRITE_RIGHT_PRESSED,
  wuss_TOOLSPRITE_RESIZE,
  wuss_TOOLSPRITE_RESIZE_PRESSED,
  wuss_TOOLSPRITE_TOGGLE_BIG,
  wuss_TOOLSPRITE_TOGGLE_BIG_PRESSED,
  wuss_TOOLSPRITE_TOGGLE_SMALL,
  wuss_TOOLSPRITE_TOGGLE_SMALL_PRESSED,
  wuss_TOOLSPRITE_BLANK,

  /* strip 2: title bar, then the blank vertical scroll bar, upright */
  wuss_TOOLSPRITE_TITLE_LEFT,
  wuss_TOOLSPRITE_TITLE_MIDDLE,
  wuss_TOOLSPRITE_TITLE_RIGHT,
  wuss_TOOLSPRITE_VBLANK_TOP,
  wuss_TOOLSPRITE_VBLANK_MIDDLE,
  wuss_TOOLSPRITE_VBLANK_BOTTOM,

  /* strip 3: horizontal scroll bar */
  wuss_TOOLSPRITE_HWELL_LEFT,
  wuss_TOOLSPRITE_HWELL_MIDDLE,
  wuss_TOOLSPRITE_HSAUSAGE_LEFT,
  wuss_TOOLSPRITE_HSAUSAGE_MIDDLE,
  wuss_TOOLSPRITE_HSAUSAGE_RIGHT,
  wuss_TOOLSPRITE_HACTIVE_LEFT,
  wuss_TOOLSPRITE_HACTIVE_MIDDLE,
  wuss_TOOLSPRITE_HACTIVE_RIGHT,
  wuss_TOOLSPRITE_HWELL_RIGHT,

  /* strip 4: vertical scroll bar, upright */
  wuss_TOOLSPRITE_VWELL_TOP,
  wuss_TOOLSPRITE_VWELL_MIDDLE,
  wuss_TOOLSPRITE_VSAUSAGE_TOP,
  wuss_TOOLSPRITE_VSAUSAGE_MIDDLE,
  wuss_TOOLSPRITE_VSAUSAGE_BOTTOM,
  wuss_TOOLSPRITE_VACTIVE_TOP,
  wuss_TOOLSPRITE_VACTIVE_MIDDLE,
  wuss_TOOLSPRITE_VACTIVE_BOTTOM,
  wuss_TOOLSPRITE_VWELL_BOTTOM,

  wuss_TOOLSPRITE__COUNT
}
wuss_toolsprite_t;

/** A loaded toolsprites sheet. */
typedef struct wuss_toolsprites wuss_toolsprites_t;

/**
 * Load a toolsprites sheet from a PNG file.
 *
 * \param[in]  alloc    Allocator hooks for the sprites, or NULL for
 *                      alloc_default. The sprites keep the pointer, so it
 *                      must outlive them.
 * \param[in]  filename Filename of the PNG to load.
 * \param[out] out      Receives the new sprites.
 * \return \ref result_OK on success, \ref result_INCOMPATIBLE if the image
 *         has no alpha channel or its strips do not hold the expected number
 *         of sprites, \ref result_OOM if out of memory, or the result of
 *         loading the PNG.
 */
result_t wuss_toolsprites_load(const alloc_t       *alloc,
                               const char          *filename,
                               wuss_toolsprites_t **out);

/**
 * Free a toolsprites sheet.
 *
 * \param[in] doomed Sprites to free, or NULL for a no-op.
 */
void wuss_toolsprites_destroy(wuss_toolsprites_t *doomed);

/**
 * Get one sprite of a toolsprites sheet.
 *
 * \param[in] sprites Sprites from \ref wuss_toolsprites_load.
 * \param[in] sprite  Which sprite.
 * \return The sprite, an `rgba8888` bitmap that `sprites` owns.
 */
const bitmap_t *wuss_toolsprites_get(const wuss_toolsprites_t *sprites,
                                     wuss_toolsprite_t         sprite);

/**
 * Draw the window furniture from a toolsprites sheet, or with flat colours.
 *
 * The sprites fix the titlebar height at their own height less the outline.
 * This overrides the config's titlebar height. Each window keeps its content
 * size. The whole screen is invalidated.
 *
 * \param[in] wuss     Window manager.
 * \param[in] filename PNG to load, or NULL to go back to flat colours and
 *                     the titlebar height from the fonts.
 * \return \ref result_OK on success, else the result of \ref
 *         wuss_toolsprites_load, with the furniture left as it was.
 */
result_t wuss_set_toolsprites(wuss_t *wuss, const char *filename);

#ifdef __cplusplus
}
#endif

#endif /* WUSS_TOOLSPRITES_H */
