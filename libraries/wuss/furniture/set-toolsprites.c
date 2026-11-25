/* wuss/furniture/set-toolsprites.c -- draw the furniture from sprites */

#include <assert.h>

#include "../core/types.h"
#include "../core/invalidate.h"
#include "../core/palette.h"
#include "../core/windows.h"

result_t wuss_set_toolsprites(wuss_t *wuss, const char *filename)
{
  result_t            rc;
  wuss_toolsprites_t *sprites;
  wuss_toolsprites_t *old_sprites;
  int                 old_height;

  assert(wuss != NULL);

  sprites = NULL;
  if (filename != NULL)
  {
    rc = wuss_toolsprites_load(&wuss->alloc, filename, &sprites);
    if (rc != result_OK)
      return rc;
  }

  old_sprites = wuss->toolsprites;
  old_height  = wuss->titlebar_height;

  wuss->toolsprites = sprites;
  /* without sprites, back to the config's height if it set one */
  if (sprites == NULL && wuss->titlebar_height_config > 0)
    wuss->titlebar_height = wuss->titlebar_height_config;
  else
    wuss->titlebar_height = wuss__titlebar_height_auto(wuss);
  wuss__regrow_all(wuss, old_height, old_sprites);

  wuss_toolsprites_destroy(old_sprites);

  wuss__invalidate_screen(wuss);

  return wuss__relayout_all(wuss);
}
