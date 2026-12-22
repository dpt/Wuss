/* wuss/tasks/common/zxscreen.h -- load ZX Spectrum screenshots */

#ifndef TASKS_ZXSCREEN_H
#define TASKS_ZXSCREEN_H

#include "base/result.h"
#include "framebuf/bitmap.h"

/* load the ZX Spectrum screenshot at path into *bm as opaque rgba8888: a
 * 6912-byte dump of the screen memory, bitmap then attributes. The format has
 * no signature, so any file of exactly that length is taken for one: try the
 * other image formats first. result_BAD_ARG for any other length,
 * result_NOT_SUPPORTED if built without WUSS_ZXGAME.
 *
 * *bm shows flashing cells in their unflashed state. If flash is not NULL, it
 * gets a second bitmap of the same layout with the ink and paper of those
 * cells swapped, or a NULL base if no cell flashes. Show each in turn for
 * zxscreen_FLASH_MS. The caller frees both bases */
result_t zxscreen_load(bitmap_t *bm, bitmap_t *flash, const char *path);

/* time between flashes: 16 frames at 50Hz */
#define zxscreen_FLASH_MS 320

/* non-zero if leaf is named as a screenshot (".scr") that zxscreen_load may
 * read. always zero if built without WUSS_ZXGAME */
int zxscreen_named(const char *leaf);

#endif /* TASKS_ZXSCREEN_H */
