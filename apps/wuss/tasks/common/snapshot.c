/* wuss/tasks/common/snapshot.c -- save a task window's content as a PNG */

#ifdef WUSS_APP

#include <stdlib.h>
#include <string.h>

#ifdef FORTIFY
#include "fortify/fortify.h"
#endif

#include "base/debug.h"
#include "framebuf/bitmap.h"
#include "framebuf/pixelfmt.h"
#include "framebuf/screen.h"
#include "geom/box.h"
#include "io/filetype.h"

#include "snapshot.h"

/* redraw window's whole content box into a fresh bgrx8888 bitmap; the
 * caller frees bm->base, set even on failure */
static result_t snapshot_render(wuss_window_t    *window,
                                wuss_window_fn_t *handle,
                                void             *task_data,
                                bitmap_t         *bm)
{
  result_t     rc;
  box_t        bounds;
  size2d_t     size;
  void        *pixels;
  screen_t     scr;
  wuss_event_t event;

  wuss_window_get_content_bounds(window, &bounds);
  size = box_size(&bounds);

  /* zeroed, as not every task paints every pixel */
  pixels   = calloc((size_t) size.w * (size_t) size.h, 4);
  bm->base = pixels;
  if (pixels == NULL)
    return result_OOM;

  rc = bitmap_init(NULL, bm, size, pixelfmt_bgrx8888, size.w * 4, NULL, pixels);
  if (rc != result_OK)
    return rc;

  screen_for_bitmap(&scr, bm);

  /* the redraw sees the whole bitmap as both the dirty and full content box */
  bounds.x0 = 0;
  bounds.y0 = 0;
  bounds.x1 = size.w;
  bounds.y1 = size.h;

  /* a screen's fresh clip is empty, which its primitives read as unclipped
   * but a handler using the clip to pick what to draw reads as nothing */
  scr.clip = bounds;

  memset(&event, 0, sizeof(event));
  event.kind                = wuss_EVENT_REDRAW;
  event.data.redraw.scr     = &scr;
  event.data.redraw.content = &bounds;
  event.data.redraw.bounds  = &bounds;
  wuss_window_get_scroll(window, &event.data.redraw.scroll);

  return handle(window, &event, task_data);
}

result_t snapshot_save_png(wuss_window_t    *window,
                           wuss_window_fn_t *handle,
                           void             *task_data,
                           const char       *filename)
{
  result_t rc;
  bitmap_t bm;

  if (window == NULL)
    return result_OK;

  rc = snapshot_render(window, handle, task_data, &bm);
  if (rc == result_OK)
  {
    rc = bitmap_save_png(NULL, &bm, filename);
    if (rc != result_OK)
      logf_warning("snapshot: saving \"%s\" failed (rc=0x%X)", filename, rc);
    else
      logf_info("snapshot: saved \"%s\"", filename);
  }

  free(bm.base);
  return rc;
}

result_t snapshot_bitmap(wuss_window_t    *window,
                         wuss_window_fn_t *handle,
                         void             *task_data,
                         bitmap_t        **out)
{
  result_t rc;
  bitmap_t bm;

  if (window == NULL)
    return result_BAD_ARG;

  rc = snapshot_render(window, handle, task_data, &bm);
  if (rc == result_OK)
    rc = bitmap_convert(NULL, &bm, pixelfmt_rgba8888, out);

  free(bm.base);
  return rc;
}

result_t snapshot_saveas_create(wuss_t                *wuss,
                                const char            *leafname,
                                wuss_saveas_save_fn_t *save_fn,
                                void                  *opaque,
                                wuss_saveas_t        **out)
{
  filetype_t png_type;

  png_type = filetype_from_ext(".png");

  return wuss_saveas_create(wuss, &png_type, leafname, save_fn, opaque, out);
}

#endif /* WUSS_APP */
