/* wuss/tasks/common/zxscreen.c -- load ZX Spectrum screenshots */

#include <stdio.h>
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

result_t zxscreen_load(bitmap_t *bm, const char *path)
{
  result_t          rc;
  zxconfig_t        config;
  zxspectrum_t     *zx;
  FILE             *fp;
  zxscreen_t       *screen;
  const zx_frame_t *frame;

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

  zx->draw(zx, NULL);

  /* ABGR8888 names the bits from the top down: red is the lowest byte. Every
   * colour in ZXGame's palette has an alpha of 0xFF */
  rc = bitmap_create(NULL, bm, SIZE2D(SCREEN_WIDTH, SCREEN_HEIGHT),
                     pixelfmt_rgba8888, NULL);
  if (rc != result_OK)
    goto cleanup;

  frame = zxspectrum_claim_screen(zx);
  memcpy(bm->base, frame->pixels, (size_t) frame->stride * frame->height);
  zxspectrum_release_screen(zx);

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

result_t zxscreen_load(bitmap_t *bm, const char *path)
{
  NOT_USED(bm);
  NOT_USED(path);
  return result_NOT_SUPPORTED;
}

int zxscreen_named(const char *leaf)
{
  NOT_USED(leaf);
  return 0;
}

#endif /* WUSS_ZXGAME */
