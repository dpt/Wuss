/* wuss/tasks/viewing/viewing.c -- static bitmap viewing task */

#ifdef WUSS_APP

#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef FORTIFY
#include "fortify/fortify.h"
#endif

#include "base/debug.h"
#include "base/utils.h"
#include "framebuf/bitmap.h"
#include "framebuf/bitmap-anim.h"
#include "framebuf/palettes.h"
#include "framebuf/screen.h"
#include "geom/box.h"
#include "geom/stage.h"
#include "io/dirlist.h"
#include "io/path.h"
#include "text/numfmt.h"
#include "wuss/component/colourmenu.h"
#include "wuss/component/info.h"
#include "wuss/component/scaleview.h"
#include "wuss/menu.h"
#include "wuss/menu-desc.h"
#include "wuss/message.h"
#include "wuss/window.h"

#include "../apps.h"
#include "../common/displaymenu.h"
#include "../common/stagecolours.h"
#include "../common/taskapp.h"
#include "../common/common.h"
#include "../common/zxscreen.h"

/* window's task: a loaded PNG, JPEG, GIF (animated GIFs play, looping) or ZX
 * Spectrum screenshot, alpha-tested against the window
 * background (this test screen is paletted, so fully-transparent source
 * pixels are skipped and everything else is drawn at full strength). The
 * window starts empty; a wuss_MESSAGE_DATA_LOAD sent to it, whose payload is
 * the path of an image, shows that image; a file that will not load is not
 * acknowledged. Dragging the image grabs it, scrolling the window. Menu's
 * "Tile" repeats the image edge to edge over a screen-sized window instead;
 * SELECT drag then moves the tile origin. */
typedef struct viewing_task
{
  taskapp_instance_t base;
  char           path[DPTLIB_MAXPATH]; /* file shown; "" until one is
                                       * loaded */
  bitmap_t       bitmap;    /* owned: base freed by the caller when done;
                             * for an animation, a copy of anim.canvas */
  bitmap_anim_t  anim;      /* owned: an animated GIF's frames; nframes is
                             * 0 for a still image */
  void          *flash;     /* owned: the other phase of a flashing ZX
                             * Spectrum screenshot, swapped with bitmap.base
                             * at each flash; NULL if nothing flashes */
  unsigned int   flash_due; /* time of the next flash */
  int            paused;    /* nonzero: hold the frame or flash phase shown;
                             * each image starts unpaused */
  int            alpha;     /* nonzero: bitmap has transparent pixels, so
                             * draw checks behind it */
  wuss_menu_t   *menu;      /* owned: MENU-button demo tree, built from a
                              * descriptor string; rebuilt on each open,
                              * freed at QUIT */
  displaymenu_t   display;    /* "Display" submenu, borrowed by menu */
  screen_dither_t dithering; /* method for paletted screens */
  colour_t       colour_paper; /* page; the band behind the image when the
                                * stage is off */
  stagecolours_t colours;   /* the stage's, and the "Colours" submenu */
  int            stage;     /* nonzero: draw a stage (page, border, shadow)
                             * behind the image instead of a plain band */
  stageconfig_t  stagecfg;
  int            tile;      /* nonzero: tile the image over the window, in
                             * place of the stage or band */
  point_t        origin;    /* window-local position of one tile's top-left */
  point_t        grab;      /* pointer position at the last drag event */
  int            dragging;  /* SELECT held: pointer moves drag the origin */
  int            scale;     /* percent; tiling ignores it */
  wuss_scaleview_t *scaleview; /* borrowed: viewing_scaleview, a leaf of the
                                * "Display" submenu; non-NULL while this
                                * instance holds a reference to it */
  wuss_info_t   *info;      /* owned: "Info" box, refilled as each image
                             * loads; freed at QUIT */
}
viewing_task_t;

#define VIEWING_BORDERSZ 8 /* solid band drawn around the image */
#define VIEWING_MARGINSZ VIEWING_BORDERSZ
#define VIEWING_EMPTYSZ  64 /* image area before the first DataLoad */
#define VIEWING_SCROLL_STEP 20 /* pixels per arrow key, as a scroll arrow */

/* rows of the main menu (its caption is not a row) */
enum
{
  VIEWING_MENU_INFO,
  VIEWING_MENU_DISPLAY,
  VIEWING_MENU_COLOURS,
  VIEWING_MENU_STAGE,
  VIEWING_MENU_TILE,
  VIEWING_MENU_RESET_ORIGIN,
  VIEWING_MENU_PAUSE
};

/* The image's size on screen at the current scale, rounded up as
 * screen_copy_bitmap_scaled rounds its extent */
static size2d_t viewing_scaled_size(const viewing_task_t *ic)
{
  size2d_t sz;

  sz.w = DIVIDE_ROUNDING_UP(ic->bitmap.size.w * ic->scale, 100);
  sz.h = DIVIDE_ROUNDING_UP(ic->bitmap.size.h * ic->scale, 100);

  return sz;
}

/* The window size that shows the image: tiled, the screen; with the stage,
 * the smallest one that fits it; without, the image in its band. */
static size2d_t viewing_size(const viewing_task_t *ic)
{
  stagebox_t boxes[stage_MAX_BOXES];
  size_t     nboxes;
  size2d_t   sz;
  size2d_t   img;

  if (ic->tile)
  {
    wuss_window_get_max_content(ic->base.window, &sz);
    return sz;
  }

  img = viewing_scaled_size(ic);

  if (ic->stage)
  {
    stage_generate(&ic->stagecfg, 0, 0, img.w, img.h,
                   &sz.w, &sz.h, boxes, &nboxes);
    return sz;
  }

  sz.w = img.w + VIEWING_MARGINSZ * 2;
  sz.h = img.h + VIEWING_MARGINSZ * 2;

  return sz;
}

/* Fit the window and its document to the image, opening the window, placed
 * for that size, on the first image */
static result_t viewing_fit(viewing_task_t *ic)
{
  return task_window_fit(ic->base.delegate, &ic->base.window, "Viewing",
                         wuss_WINDOW_DEFAULT | wuss_WINDOW_FOCUSABLE |
                         wuss_WINDOW_GRAB_SCROLL,
                         wuss_NO_BACKDROP,
                         viewing_size(ic), SIZE2D(32, 32));
}

static result_t viewing_zoom(viewing_task_t *ic, int percent);

/* one "Scale view" dialogue for every instance */
static displaymenu_scale_t viewing_scaleview;

static result_t viewing_init(viewing_task_t *task)
{
  result_t        rc;
  wuss_info_row_t row;

  /* The window opens with the first image, sized and placed for it. Closing
   * it closes the hidden dialogues too, so autoclose frees the instance. */
  task->bitmap.size = SIZE2D(VIEWING_EMPTYSZ, VIEWING_EMPTYSZ); /* no pixels */
  task->dithering   = screen_DITHER_BLUE_NOISE;
  task->stage       = 1;
  task->scale       = 100;
  stageconfig_init(&task->stagecfg);

  stagecolours_init(&task->colours, task->base.wuss, &task->colour_paper);

  rc = displaymenu_scale_get(&viewing_scaleview, task->base.wuss,
                             (displaymenu_scale_fn_t) viewing_zoom,
                             &task->scaleview);
  if (rc != result_OK)
    return rc;

  displaymenu_init(&task->display, task->dithering);
  displaymenu_add_scale(&task->display,
                        wuss_scaleview_window(task->scaleview));

  /* filled by viewing_info_update as each image loads */
  row.label = "Name";
  row.value = "";
  return wuss_info_create(task->base.delegate, "Image information", &row, 1,
                          &task->info);
}

/* Draw the image, zoomed, at (x, y), over checks if it has transparent
 * pixels */
static void viewing_draw_image(viewing_task_t *ic,
                               screen_t       *scr,
                               int             x,
                               int             y)
{
  size2d_t       sz;
  box_t          box;
  screen_scale_t scale;

  if (ic->bitmap.base == NULL)
    return;

  sz  = viewing_scaled_size(ic);
  box = (box_t) BOX_POS_SIZE(x, y, sz.w, sz.h);

  if (ic->alpha)
    task_draw_checks(scr, &box, POINT(x, y));

  scale.xmul = scale.ymul = ic->scale;
  scale.xdiv = scale.ydiv = 100;
  screen_copy_bitmap_scaled_dithered(scr, &box, &ic->bitmap, &scale,
                                     ic->dithering);
}

/* Draw the stage behind the image, centred in the window. The stage lays out
 * with y up, so flip it. */
static void viewing_redraw_stage(viewing_task_t *ic,
                                 screen_t       *scr,
                                 const box_t    *bounds,
                                 int             ox,
                                 int             oy)
{
  size2d_t   img;
  stagebox_t boxes[stage_MAX_BOXES];
  size_t     nboxes;
  size_t     i;
  int        w, h;
  box_t      b;

  img = viewing_scaled_size(ic);
  stage_generate(&ic->stagecfg,
                 bounds->x1 - bounds->x0, bounds->y1 - bounds->y0,
                 img.w, img.h, &w, &h, boxes, &nboxes);

  for (i = 0; i < nboxes; i++)
  {
    b = (box_t) { ox + boxes[i].box.x0, oy + h - boxes[i].box.y1,
                  ox + boxes[i].box.x1, oy + h - boxes[i].box.y0 };

    if (boxes[i].kind == stageboxkind_CONTENT)
      viewing_draw_image(ic, scr, b.x0, b.y0);
    else
      screen_fill_rects(scr, &b, 1,
                        stagecolours_get(&ic->colours, boxes[i].kind));
  }
}

static result_t viewing_redraw(const wuss_event_t *event, void *task_data)
{
  viewing_task_t *ic;
  screen_t       *scr;
  const box_t    *bounds;
  int             sx, sy;
  int             bx, by;
  int             bx0, bx1, by1;
  box_t           band[4];
  point_t         origin;
  size2d_t        img;

  ic = task_data;

  scr    = event->data.redraw.scr;
  bounds = event->data.redraw.bounds;
  sx     = event->data.redraw.scroll.x;
  sy     = event->data.redraw.scroll.y;

  if (ic->tile)
  {
    origin = POINT(bounds->x0 - sx + ic->origin.x,
                   bounds->y0 - sy + ic->origin.y);
    if (ic->alpha)
      task_draw_checks(scr, bounds, origin);
    return screen_copy_bitmap_tiled_dithered(scr, bounds, &ic->bitmap, origin,
                                             ic->dithering);
  }

  if (ic->stage)
  {
    viewing_redraw_stage(ic, scr, bounds, bounds->x0 - sx, bounds->y0 - sy);
    return result_OK;
  }

  img    = viewing_scaled_size(ic);
  bx     = bounds->x0 - sx + VIEWING_MARGINSZ;
  by     = bounds->y0 - sy + VIEWING_MARGINSZ;
  bx0    = bx - VIEWING_BORDERSZ;
  bx1    = bx + img.w + VIEWING_BORDERSZ;
  by1    = by + img.h;

  /* solid 8px band around the image */
  band[0] = (box_t) { bx0, by - VIEWING_BORDERSZ, bx1, by };    /* top */
  band[1] = (box_t) { bx0, by1, bx1, by1 + VIEWING_BORDERSZ };  /* bottom */
  band[2] = (box_t) { bx0, by, bx, by1 };                     /* left */
  band[3] = (box_t) { bx + img.w, by, bx1, by1 };             /* right */
  screen_fill_rects(scr, band, 4, ic->colour_paper);

  viewing_draw_image(ic, scr, bx, by);

  return result_OK;
}

/* title the window with its leaf and scale; tiling draws 1:1 */
static void viewing_title(viewing_task_t *ic)
{
  task_set_doc_title(ic->base.window, path_leaf(ic->path), "Viewing", 0,
                     ic->tile ? 100 : ic->scale);
}

/* rows of the Info box */
enum
{
  VIEWING_INFO_NAME,
  VIEWING_INFO_FORMAT,
  VIEWING_INFO_DIMENSIONS,
  VIEWING_INFO_TRANSPARENCY,
  VIEWING_INFO_FILE_SIZE,
  VIEWING_INFO_MEMORY,
  VIEWING_INFO_FRAME_RATE, /* last: left out for a still image */
  VIEWING_INFO__LIMIT
};

#define VIEWING_INFO_VALUE 32 /* bytes of each value but the name */

/* Bytes held by the image shown: its pixels, plus a screenshot's other flash
 * phase or an animation's frames and store */
static unsigned long long viewing_memory(const viewing_task_t *ic)
{
  unsigned long long canvas;
  unsigned long long total;
  int                i;
  const bitmap_t    *delta;

  canvas = (unsigned long long) ic->bitmap.rowbytes * ic->bitmap.size.h;
  total  = canvas;
  if (ic->flash != NULL)
    total += canvas;
  if (ic->anim.save != NULL)
    total += canvas;

  for (i = 0; i < ic->anim.nframes; i++)
  {
    delta  = &ic->anim.frames[i].delta;
    total += sizeof(ic->anim.frames[i]);
    total += (unsigned long long) delta->rowbytes * delta->size.h;
    total += 256 * sizeof(*delta->palette); /* deltas are p8 */
  }

  return total;
}

/* Refill the Info box for the image shown. The format and file size come
 * from the file, so a RAM transfer, which has none, shows them as unknown. */
static result_t viewing_info_update(viewing_task_t *ic)
{
  static const char *const labels[VIEWING_INFO__LIMIT] =
  {
    "Name", "Format", "Dimensions", "Transparency", "File size", "Memory",
    "Frame rate"
  };

  wuss_info_row_t rows[VIEWING_INFO__LIMIT];
  char            values[VIEWING_INFO__LIMIT][VIEWING_INFO_VALUE];
  const char     *format;
  long            size;
  FILE           *f;
  unsigned char   magic[4];
  char            w[numfmt_GROUPED_MAX];
  char            h[numfmt_GROUPED_MAX];
  char            n[numfmt_GROUPED_MAX];
  int             nrows;
  int             i;

  format = ic->anim.nframes > 0 ? "Animated GIF" : "Unknown";
  size   = -1;
  f      = path_is_full(ic->path) ? fopen(ic->path, "rb") : NULL;
  if (f != NULL)
  {
    /* name the format from its signature, not the leaf's extension, which
     * RISC OS has none of */
    memset(magic, 0, sizeof(magic));
    (void) fread(magic, 1, sizeof(magic), f);
    if (magic[0] == 0x89 && magic[1] == 'P' && magic[2] == 'N' &&
        magic[3] == 'G')
      format = "PNG";
    else if (magic[0] == 0xFF && magic[1] == 0xD8)
      format = "JPEG";
    else if (magic[0] == 'G' && magic[1] == 'I' && magic[2] == 'F' &&
             ic->anim.nframes == 0)
      format = "GIF";
    else if (ic->anim.nframes == 0)
      format = "ZX Spectrum screen"; /* no signature, yet it loaded */

    if (fseek(f, 0, SEEK_END) == 0)
      size = ftell(f);
    fclose(f);
  }

  numfmt_grouped((unsigned long long) ic->bitmap.size.w, w);
  numfmt_grouped((unsigned long long) ic->bitmap.size.h, h);
  snprintf(values[VIEWING_INFO_FORMAT], VIEWING_INFO_VALUE, "%s", format);
  if (ic->anim.nframes > 0)
    snprintf(values[VIEWING_INFO_DIMENSIONS], VIEWING_INFO_VALUE,
             "%s x %s pixels, %s frames", w, h,
             numfmt_grouped((unsigned long long) ic->anim.nframes, n));
  else
    snprintf(values[VIEWING_INFO_DIMENSIONS], VIEWING_INFO_VALUE,
             "%s x %s pixels", w, h);
  snprintf(values[VIEWING_INFO_TRANSPARENCY], VIEWING_INFO_VALUE, "%s",
           ic->alpha ? "Yes" : "No");
  if (size < 0)
    snprintf(values[VIEWING_INFO_FILE_SIZE], VIEWING_INFO_VALUE, "Unknown");
  else
    snprintf(values[VIEWING_INFO_FILE_SIZE], VIEWING_INFO_VALUE, "%s bytes",
             numfmt_grouped((unsigned long long) size, n));
  snprintf(values[VIEWING_INFO_MEMORY], VIEWING_INFO_VALUE, "%s bytes",
           numfmt_grouped(viewing_memory(ic), n));

  nrows = VIEWING_INFO_FRAME_RATE;
  if (ic->anim.nframes > 0)
  {
    snprintf(values[VIEWING_INFO_FRAME_RATE], VIEWING_INFO_VALUE, "%.3g fps",
             bitmap_anim_frame_rate(&ic->anim));
    nrows++;
  }

  for (i = 0; i < nrows; i++)
  {
    rows[i].label = labels[i];
    rows[i].value = values[i];
  }
  rows[VIEWING_INFO_NAME].value = path_leaf(ic->path);

  return wuss_info_set_rows(ic->info, rows, nrows);
}

/* Nonzero if the image moves: an animation or a flashing screenshot */
static int viewing_moves(const viewing_task_t *ic)
{
  return ic->anim.nframes > 0 || ic->flash != NULL;
}

/* Bring every tick and shade into line with the task, on screen too if the
 * menu is open */
static void viewing_menu_update(viewing_task_t *ic)
{
  wuss_menu_handle_t handle;

  if (ic->menu == NULL)
    return; /* not opened yet */

  handle = ic->base.menu_handle;
  wuss_menu_tick_item_live(handle, ic->menu, VIEWING_MENU_STAGE, ic->stage);
  wuss_menu_disable_item_live(handle, ic->menu, VIEWING_MENU_STAGE, ic->tile);
  wuss_menu_tick_item_live(handle, ic->menu, VIEWING_MENU_TILE, ic->tile);
  wuss_menu_disable_item_live(handle, ic->menu, VIEWING_MENU_RESET_ORIGIN,
                              !ic->tile);
  wuss_menu_tick_item_live(handle, ic->menu, VIEWING_MENU_PAUSE, ic->paused);
  wuss_menu_disable_item_live(handle, ic->menu, VIEWING_MENU_PAUSE,
                              !viewing_moves(ic));
  displaymenu_disable_scale(&ic->display, handle, ic->tile);
}

/* Pause or resume an image that moves */
static void viewing_toggle_pause(viewing_task_t *ic)
{
  if (!viewing_moves(ic))
    return;

  ic->paused = !ic->paused;
  viewing_menu_update(ic);
}

/* Free the image shown */
static void viewing_release(viewing_task_t *ic)
{
  if (ic->anim.nframes > 0)
    bitmap_anim_destroy(NULL, &ic->anim);
  else
    free(ic->bitmap.base);
  ic->bitmap.base = NULL;
  free(ic->flash);
  ic->flash = NULL;
}

/* Show next, an rgba8888 bitmap whose pixels it takes, named path, resizing
 * the window to fit. If flash is not NULL, it is taken too: pixels laid out
 * as next's, to alternate with them. If anim is not NULL, it is taken instead
 * and next and flash are ignored. */
static result_t viewing_take(viewing_task_t      *ic,
                             const bitmap_t      *next,
                             void                *flash,
                             const bitmap_anim_t *anim,
                             const char          *path)
{
  result_t rc;

  viewing_release(ic);
  if (anim != NULL)
  {
    ic->anim   = *anim;
    ic->bitmap = ic->anim.canvas;
    ic->alpha  = 1; /* the canvas starts transparent */
    bitmap_anim_play(&ic->anim, 0, ic->anim.nframes - 1, 1,
                     wuss_get_time(ic->base.wuss));
  }
  else
  {
    ic->bitmap    = *next;
    ic->alpha     = bitmap_has_transparency(&ic->bitmap);
    ic->flash     = flash;
    ic->flash_due = wuss_get_time(ic->base.wuss) + zxscreen_FLASH_MS;
  }
  ic->paused = 0;
  viewing_menu_update(ic);

  rc = viewing_fit(ic);
  if (rc != result_OK)
    return rc;

  snprintf(ic->path, sizeof(ic->path), "%s", path);
  viewing_title(ic);
  return viewing_info_update(ic);
}

/* Load the PNG, JPEG, GIF or ZX Spectrum screenshot at path and show it,
 * resizing the window to fit. On failure the current image stays and the
 * error is returned. */
static result_t viewing_show(viewing_task_t *ic, const char *path)
{
  result_t      rc;
  bitmap_anim_t anim;
  bitmap_t      next;
  bitmap_t      flash;

  /* a GIF of more than one frame plays; anything else is a still */
  if (bitmap_anim_load_gif(NULL, &anim, path) == result_OK)
  {
    if (anim.nframes > 1)
      return viewing_take(ic, NULL, NULL, &anim, path);
    bitmap_anim_destroy(NULL, &anim);
  }

  flash.base = NULL;
  rc = bitmap_load_deep(NULL, &next, path, pixelfmt_rgba8888);
  /* last, as only its length identifies a screenshot */
  if (rc != result_OK && zxscreen_load(&next, &flash, path) == result_OK)
    rc = result_OK;
  if (rc != result_OK)
  {
    logf_warning("viewing: cannot load \"%s\" (rc=0x%X)", path, rc);
    return rc;
  }

  return viewing_take(ic, &next, flash.base, NULL, path);
}

/* taskapp_data_load_bitmap_fn_t: show a RAM transfer, titled leafname */
static result_t viewing_show_bitmap(void       *instance,
                                    bitmap_t   *bm,
                                    const char *leafname)
{
  (void) viewing_take(instance, bm, NULL, NULL, leafname);
  free(bm); /* its pixels are taken */
  return result_OK;
}

/* Show the image 'step' places (+1 or -1) from the current one in its
 * directory, in leafname order and wrapping at either end. Files that fail
 * to load are skipped. */
static result_t viewing_page(viewing_task_t *ic, int step)
{
  char                   dir[DPTLIB_MAXPATH];
  char                   next[DPTLIB_MAXPATH];
  dirlist_t             *list;
  const char            *leaf;
  size_t                 dirlen;
  int                    n;
  int                    cur;
  int                    i;
  int                    idx;
  const dirlist_entry_t *entry;

  if (ic->path[0] == '\0' || !path_parent(ic->path, dir, sizeof(dir)))
    return result_OK;
  if (dirlist_scan(NULL, dir, &list) != result_OK)
    return result_OK;

  leaf   = path_leaf(ic->path);
  dirlen = (size_t) (leaf - ic->path); /* keeps the separator */
  n      = dirlist_count(list);

  for (cur = 0; cur < n; cur++)
    if (strcmp(dirlist_get(list, cur)->leaf, leaf) == 0)
      break;
  if (cur == n)
    cur = step > 0 ? -1 : n; /* current file gone: start from an end */

  for (i = 1; i <= n; i++)
  {
    idx = ((cur + step * i) % n + n) % n;
    if (idx == cur)
      break; /* back round to the current file */
    entry = dirlist_get(list, idx);
    if (entry->is_dir || !taskapp_edits(&viewing_desc, entry->type.riscos))
      continue;
    if (dirlen + strlen(entry->leaf) >= sizeof(next))
      continue;
    memcpy(next, ic->path, dirlen);
    strcpy(next + dirlen, entry->leaf);
    if (viewing_show(ic, next) == result_OK)
      break;
  }

  dirlist_destroy(list);
  return result_OK;
}

/* The untiled image's top left in the document, as viewing_redraw puts it */
static point_t viewing_origin(const viewing_task_t *ic)
{
  box_t      content;
  size2d_t   img;
  int        w, h;
  stagebox_t boxes[stage_MAX_BOXES];
  size_t     nboxes;
  size_t     i;

  if (ic->stage)
  {
    wuss_window_get_content_bounds(ic->base.window, &content);
    img = viewing_scaled_size(ic);
    stage_generate(&ic->stagecfg, content.x1 - content.x0,
                   content.y1 - content.y0, img.w, img.h, &w, &h, boxes,
                   &nboxes);
    for (i = 0; i < nboxes; i++)
      if (boxes[i].kind == stageboxkind_CONTENT)
        return POINT(boxes[i].box.x0, h - boxes[i].box.y1);
  }

  return POINT(VIEWING_MARGINSZ, VIEWING_MARGINSZ);
}

/* Set the scale to percent, refitting the window. Tiling stays 1:1. */
static result_t viewing_zoom(viewing_task_t *ic, int percent)
{
  result_t             rc;
  displaymenu_anchor_t anchor;

  percent = CLAMP(percent, wuss_SCALEVIEW_MIN, wuss_SCALEVIEW_MAX);
  if (ic->tile || ic->base.window == NULL || percent == ic->scale)
    return result_OK;

  anchor    = displaymenu_anchor_get(ic->base.wuss, ic->base.window,
                                     viewing_origin(ic), ic->scale);
  ic->scale = percent;
  viewing_title(ic);
  if (ic == viewing_scaleview.owner)
    (void) wuss_scaleview_set_percent(ic->scaleview, percent);

  rc = viewing_fit(ic);
  displaymenu_anchor_restore(&anchor, ic->base.window, viewing_origin(ic),
                             ic->scale);

  return rc;
}

/* The scale at which the window's furniture and the image fit avail */
static int viewing_fit_percent(const viewing_task_t *ic, size2d_t avail)
{
  size2d_t win;
  size2d_t img;

  win = viewing_size(ic);
  img = viewing_scaled_size(ic);

  /* ponytail: assumes the stage's margins do not change with scale */
  avail.w -= win.w - img.w;
  avail.h -= win.h - img.h;

  return MIN(avail.w * 100 / ic->bitmap.size.w,
             avail.h * 100 / ic->bitmap.size.h);
}

/* Fit the view to the screen (to_screen non-zero) or to the window. Tiling
 * stays 1:1. */
static result_t viewing_fit_view(viewing_task_t *ic, int to_screen)
{
  result_t rc;
  box_t    visible;
  box_t    content;
  size2d_t avail;

  if (ic->tile)
    return result_OK;

  if (to_screen)
  {
    /* a resize stops at the screen's edge, so start from its top left, as
     * tiling does, then place the window for its new size */
    wuss_window_get_visible_bounds(ic->base.window, &visible);
    wuss_window_get_content_bounds(ic->base.window, &content);
    wuss_window_move(ic->base.window, POINT(content.x0 - visible.x0,
                                            content.y0 - visible.y0));
    wuss_window_get_max_content(ic->base.window, &avail);
    rc = viewing_zoom(ic, viewing_fit_percent(ic, avail));
    if (rc != result_OK)
      return rc;
    (void) wuss_window_place(ic->base.window, &displaymenu_fit_place);
    return result_OK;
  }

  wuss_window_get_content_bounds(ic->base.window, &content);
  avail = SIZE2D(content.x1 - content.x0, content.y1 - content.y0);

  return viewing_zoom(ic, viewing_fit_percent(ic, avail));
}

/* Arrows, Page Up/Down and Home/End scroll the image; Space shows the next
 * image in the directory and Shift-Space the previous one; P pauses, as Space
 * is taken; + and - zoom and 1 to 9 set the scale to 100% to 900% */
static result_t viewing_key(viewing_task_t *ic, const wuss_event_t *event)
{
  box_t content;
  int   page;
  int   percent;

  if (event->data.key.modifiers & (wuss_KEY_MOD_CTRL | wuss_KEY_MOD_ALT))
    return result_WUSS_KEY_UNCLAIMED;

  percent = displaymenu_zoom_key(event->data.key.code,
                                 event->data.key.modifiers, ic->scale);
  if (percent > 0)
    return viewing_zoom(ic, percent);

  wuss_window_get_content_bounds(ic->base.window, &content);
  page = MAX(content.y1 - content.y0 - VIEWING_SCROLL_STEP, 1);

  switch (event->data.key.code)
  {
  case ' ':
    return viewing_page(ic,
             (event->data.key.modifiers & wuss_KEY_MOD_SHIFT) ? -1 : 1);

  case 'p':
  case 'P':
    viewing_toggle_pause(ic);
    break;

  case wuss_KEY_UP:
    wuss_window_scroll_by(ic->base.window, POINT(0, -VIEWING_SCROLL_STEP));
    break;

  case wuss_KEY_DOWN:
    wuss_window_scroll_by(ic->base.window, POINT(0, VIEWING_SCROLL_STEP));
    break;

  case wuss_KEY_LEFT:
    wuss_window_scroll_by(ic->base.window, POINT(-VIEWING_SCROLL_STEP, 0));
    break;

  case wuss_KEY_RIGHT:
    wuss_window_scroll_by(ic->base.window, POINT(VIEWING_SCROLL_STEP, 0));
    break;

  case wuss_KEY_PAGE_UP:
    wuss_window_scroll_by(ic->base.window, POINT(0, -page));
    break;

  case wuss_KEY_PAGE_DOWN:
    wuss_window_scroll_by(ic->base.window, POINT(0, page));
    break;

  case wuss_KEY_HOME:
    wuss_window_scroll_by(ic->base.window, POINT(-INT_MAX / 2, -INT_MAX / 2));
    break;

  case wuss_KEY_END:
    wuss_window_scroll_by(ic->base.window, POINT(0, INT_MAX / 2));
    break;

  default:
    return result_WUSS_KEY_UNCLAIMED;
  }

  return result_OK;
}

/* A DataLoad on the viewing window: show the file it names. */
static result_t viewing_message(viewing_task_t     *ic,
                                wuss_window_t      *window,
                                const wuss_event_t *event)
{
  if (ic->base.window == NULL || window != ic->base.window)
    return result_OK;

  return taskapp_window_data_load(ic->base.wuss, ic->base.delegate, ic,
                                  (taskapp_data_load_fn_t) viewing_show,
                                  event->data.message);
}

/* Menu shape built from a descriptor string. The tree must outlive the open
 * chain, so it is kept on the task and rebuilt (previous one freed) on each
 * open. Freed for good in the QUIT handler. */
static result_t viewing_open_menu(viewing_task_t *ic)
{

  result_t     rc;
  wuss_menu_t *m;
  int          i;

  rc = wuss_menu_create_from_desc(&m,
         "Viewing, Info, Display, Colours, Stage, Tile, Reset origin, |Pause");
  if (rc != result_OK)
    return rc;

  rc = wuss_scaleview_set_percent(ic->scaleview, ic->scale);
  if (rc != result_OK)
  {
    wuss_menu_destroy(m);
    return rc;
  }
  viewing_scaleview.owner = ic;

  /* '>' would deep-copy a submenu, so its picks would not match ours: point
   * "Display" and "Colours" at per-instance submenus built at create time,
   * by hand.
   * Marked BORROWED_SUBMENU so wuss_menu_destroy leaves them alone -- they
   * belong to the task, not to this per-open tree. */
  wuss_menu_tick_exclusive(&ic->display.dithering, (int) ic->dithering);
  for (i = 0; i < m->nitems; i++)
  {
    wuss_menu_item_t *it = (wuss_menu_item_t *) &m->items[i];

    if (it->text == NULL)
      continue;
    if (strcmp(it->text, "Info") == 0)
    {
      it->window = wuss_info_window(ic->info); /* borrowed, as below */
      continue;
    }
    if (strcmp(it->text, "Pause") == 0)
    {
      it->shortcut = "P"; /* a descriptor cannot give one */
      continue;
    }
    if (strcmp(it->text, "Display") == 0)
      it->submenu = &ic->display.menu;
    else if (strcmp(it->text, "Colours") == 0)
      it->submenu = &ic->colours.list.menu;
    else
      continue;

    it->flags |= wuss_MENU_ITEM_BORROWED_SUBMENU;
  }

  wuss_menu_destroy(ic->menu);
  ic->menu = m;
  viewing_menu_update(ic);

  return wuss_menu_open_at_pointer(ic->base.delegate, ic->menu,
                                   &ic->base.menu_handle);
}

/* MENU opens the menu; a drag grabs the image, except that while tiled SELECT
 * drag moves the tile origin */
static result_t viewing_mouse(viewing_task_t *ic, const wuss_event_t *event)
{
  point_t point;

  point = event->data.mouse.point;

  if (event->data.mouse.action == wuss_MOUSE_UP)
  {
    ic->dragging = 0;
  }
  else if (event->data.mouse.action == wuss_MOUSE_DOWN)
  {
    if (event->data.mouse.button & wuss_BUTTON_MENU)
      return viewing_open_menu(ic);

    if (!ic->tile)
      return wuss_drag_start_grab(ic->base.window);

    if (event->data.mouse.button & wuss_BUTTON_SELECT)
    {
      ic->dragging = 1;
      ic->grab     = point;
    }
  }
  else if (ic->dragging) /* wuss_MOUSE_MOVE */
  {
    ic->origin.x += point.x - ic->grab.x;
    ic->origin.y += point.y - ic->grab.y;
    ic->grab      = point;
    wuss_window_invalidate_visible(ic->base.window);
  }

  return result_OK;
}

/* Turn tiling on or off, shading the rows that apply only to the other mode,
 * and refit the window: to the screen, or back to the image */
static result_t viewing_toggle_tile(viewing_task_t *ic)
{
  result_t rc;
  box_t    visible;
  box_t    content;

  ic->tile     = !ic->tile;
  ic->dragging = 0;
  viewing_title(ic);
  viewing_menu_update(ic);

  /* a resize stops at the screen's edge, so start from its top left */
  if (ic->tile)
  {
    wuss_window_get_visible_bounds(ic->base.window, &visible);
    wuss_window_get_content_bounds(ic->base.window, &content);
    wuss_window_move(ic->base.window, POINT(content.x0 - visible.x0,
                                            content.y0 - visible.y0));
  }

  rc = viewing_fit(ic);
  if (rc != result_OK)
    return rc;

  /* see viewing_mouse */
  wuss_window_set_pointer(ic->base.window, ic->tile
                                           ? wuss_POINTER_SHAPE_GRAB
                                           : wuss_POINTER_SHAPE_ARROW);

  if (ic->tile)
    return result_OK;

  return wuss_window_place(ic->base.window, &task_place);
}

/* Step an animation on once its frame's delay is up, or flash a screenshot */
static void viewing_idle(viewing_task_t *ic)
{
  unsigned int now;

  if (ic->base.window == NULL || ic->paused)
    return;

  now =wuss_get_time(ic->base.wuss);
  if (ic->anim.nframes > 0)
  {
    if (!bitmap_anim_tick(&ic->anim, now))
      return;
  }
  else
  {
    /* compare by difference, as the clock may wrap */
    if (ic->flash == NULL || (int) (now - ic->flash_due) < 0)
      return;

    SWAP(ic->bitmap.base, ic->flash);
    ic->flash_due = now + zxscreen_FLASH_MS;
  }

  wuss_window_invalidate_visible(ic->base.window);
}

static result_t viewing_handle(wuss_window_t      *window,
                               const wuss_event_t *event,
                               void               *task_data)
{
  viewing_task_t    *ic;
  const wuss_menu_t *menu;
  int                index;

  ic = task_data;

  switch (event->kind)
  {
  case wuss_EVENT_REDRAW:
    return viewing_redraw(event, task_data);

  case wuss_EVENT_MOUSE:
    return viewing_mouse(ic, event);

  case wuss_EVENT_MENU_SELECT:
    if (wuss_colourlist_selected(&ic->colours.list, ic->base.wuss, event))
    {
      wuss_window_invalidate_visible(ic->base.window);
      return result_OK;
    }

    menu  = event->data.menu_select.menu;
    index = event->data.menu_select.index;
    if (menu == ic->menu && index == VIEWING_MENU_STAGE)
    {
      ic->stage = !ic->stage;
      viewing_menu_update(ic);
      return viewing_fit(ic);
    }
    if (menu == ic->menu && index == VIEWING_MENU_PAUSE)
    {
      viewing_toggle_pause(ic);
      return result_OK;
    }
    if (menu == ic->menu && index == VIEWING_MENU_TILE)
      return viewing_toggle_tile(ic);
    if (menu == ic->menu && index == VIEWING_MENU_RESET_ORIGIN)
    {
      ic->origin = POINT(0, 0);
      wuss_window_invalidate_visible(ic->base.window);
      return result_OK;
    }
    if (menu == &ic->display.dithering)
    {
      ic->dithering = displaymenu_select(&ic->display, ic->base.menu_handle,
                                         index);
      wuss_window_invalidate_visible(ic->base.window);
    }
    if (menu == &ic->display.menu)
    {
      if (index == DISPLAYMENU_FIT_SCREEN)
        return viewing_fit_view(ic, 1);
      if (index == DISPLAYMENU_FIT_WINDOW)
        return viewing_fit_view(ic, 0);
    }
    return result_OK;

  case wuss_EVENT_PRE_SUBMENU_OPEN:
    {
      result_t rc;

      if (wuss_colourlist_pre_open(&ic->colours.list, ic->base.wuss, event,
                                   &rc))
        return rc;

      return result_OK;
    }

  case wuss_EVENT_MESSAGE:
    return viewing_message(ic, window, event);

  case wuss_EVENT_CLOSE:
    if (window == ic->base.window)
    {
      /* the hidden dialogues are more windows on this autoclose task: close
       * them too, else the instance outlives its window. Close the menu
       * first, as it borrows them. */
      wuss_menu_close(ic->base.menu_handle);
      ic->base.menu_handle = NULL;
      wuss_info_destroy(ic->info);
      ic->info = NULL;
      if (viewing_scaleview.owner == ic)
        viewing_scaleview.owner = NULL;
    }
    return result_OK;

  case wuss_EVENT_CLOSE_ADJUST:
    if (window != ic->base.window)
      return result_OK;
    return task_close_adjust(ic->base.wuss, ic->base.delegate, window, ic->path,
                             event);

  case wuss_EVENT_QUIT:
    wuss_menu_destroy(ic->menu);
    displaymenu_scale_put(&viewing_scaleview, ic, &ic->scaleview);
    wuss_info_destroy(ic->info);
    viewing_release(ic);
    return result_OK;

  case wuss_EVENT_IDLE:
    viewing_idle(ic);
    return result_OK;

  case wuss_EVENT_SCROLL:
  {
    int percent;

    percent = displaymenu_zoom_wheel(event, ic->scale);
    return percent > 0 ? viewing_zoom(ic, percent) : result_OK;
  }

  case wuss_EVENT_KEY:
    return viewing_key(ic, event);

  default:
    return result_OK;
  }
}

const taskapp_desc_t viewing_desc =
{
  .name          = "Viewing",
  .purpose       = "View PNG, JPEG and GIF images",
  .data_load     = (taskapp_data_load_fn_t) viewing_show,
  .data_load_bitmap = viewing_show_bitmap,
  .flags         = taskapp_desc_FLAG_DROP_ONLY,
  .opens         = taskapp_image_zx_types,
  .instance_size = sizeof(viewing_task_t),
  .init          = (taskapp_init_fn_t) viewing_init,
  .handle        = viewing_handle
};

result_t viewing_app_create(wuss_t *wuss)
{
  return taskapp_install(wuss, &viewing_desc);
}

#endif /* WUSS_APP */
