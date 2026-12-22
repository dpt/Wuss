/* wuss/tasks/common/zxscreen.c -- load ZX Spectrum screenshots */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef FORTIFY
#include "fortify/fortify.h"
#endif

#include "base/utils.h"
#include "framebuf/pixelfmt.h"
#include "io/path.h"

#ifdef WUSS_ZXGAME
#include "ZXSpectrum/Spectrum.h"
#endif

#include "zxscreen.h"

#ifdef WUSS_ZXGAME

/* zxconfig_t::draw: the virtual Spectrum always calls it, but there is
 * nothing to update */
static void zxscreen_drawn(const zxbox_t *dirty, void *opaque)
{
  NOT_USED(dirty);
  NOT_USED(opaque);
}

/* convert the virtual Spectrum's screen to a new bitmap */
static result_t zxscreen_convert_new(zxspectrum_t *zx, bitmap_t *bm)
{
  result_t          rc;
  const zx_frame_t *frame;

  /* ABGR8888 names the bits from the top down: red is the lowest byte. Every
   * colour in ZXGame's palette has an alpha of 0xFF */
  rc = bitmap_create(NULL, bm, SIZE2D(SCREEN_WIDTH, SCREEN_HEIGHT),
                     pixelfmt_rgba8888, NULL);
  if (rc != result_OK)
    return rc;

  zx->draw(zx, NULL);
  frame = zxspectrum_claim_screen(zx);
  memcpy(bm->base, frame->pixels, (size_t) frame->stride * frame->height);
  zxspectrum_release_screen(zx);

  return result_OK;
}

/* swap the ink and paper of each flashing cell, as ZXGame ignores the flash
 * bit. Returns non-zero if any cell flashes */
static int zxscreen_swap_flashing(zxscreen_t *screen)
{
  int flashes;
  int i;
  int attr;

  flashes = 0;
  for (i = 0; i < SCREEN_ATTRIBUTES_LENGTH; i++)
  {
    attr = screen->attributes[i];
    if ((attr & 0x80) == 0)
      continue;

    screen->attributes[i] = (attr & 0xC0) | ((attr & 7) << 3) |
                            ((attr >> 3) & 7);
    flashes = 1;
  }

  return flashes;
}

result_t zxscreen_load(bitmap_t *bm, bitmap_t *flash, const char *path)
{
  result_t      rc;
  zxconfig_t    config;
  zxspectrum_t *zx;
  FILE         *fp;
  zxscreen_t   *screen;

  if (flash != NULL)
    flash->base = NULL;

  memset(&config, 0, sizeof(config));
  config.width        = SCREEN_WIDTH;
  config.height       = SCREEN_HEIGHT;
  config.draw         = zxscreen_drawn;
  config.pixel_format = ZX_PIXEL_ABGR8888;

  zx = zxspectrum_create(&config);
  if (zx == NULL)
    return result_OOM;

  fp = fopen(path, "rb");
  if (fp == NULL)
  {
    rc = result_FILE_NOT_FOUND;
    goto cleanup;
  }

  screen = &zx->screen;
  if (fread(screen->pixels, SCREEN_BITMAP_LENGTH, 1, fp) != 1 ||
      fread(screen->attributes, SCREEN_ATTRIBUTES_LENGTH, 1, fp) != 1 ||
      getc(fp) != EOF)
  {
    rc = result_BAD_ARG;
    goto cleanup;
  }

  rc = zxscreen_convert_new(zx, bm);
  if (rc != result_OK)
    goto cleanup;

  if (flash != NULL && zxscreen_swap_flashing(screen))
  {
    rc = zxscreen_convert_new(zx, flash);
    if (rc != result_OK)
    {
      flash->base = NULL;
      free(bm->base);
      bm->base = NULL;
    }
  }

cleanup:
  if (fp != NULL)
    fclose(fp);
  zxspectrum_destroy(zx);
  return rc;
}

int zxscreen_named(const char *leaf)
{
  char name[DPTLIB_MAXPATH];

  return path_leaf_strip_ext(leaf, ".scr", name, sizeof(name)) ||
         path_leaf_strip_ext(leaf, ".SCR", name, sizeof(name));
}

#else

result_t zxscreen_load(bitmap_t *bm, bitmap_t *flash, const char *path)
{
  NOT_USED(bm);
  NOT_USED(flash);
  NOT_USED(path);
  return result_NOT_SUPPORTED;
}

int zxscreen_named(const char *leaf)
{
  NOT_USED(leaf);
  return 0;
}

#endif /* WUSS_ZXGAME */
