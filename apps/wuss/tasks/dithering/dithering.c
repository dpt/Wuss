/* wuss/tasks/dithering/dithering.c -- error-diffusion dithering task */

#ifdef WUSS_APP

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef FORTIFY
#include "fortify/fortify.h"
#endif

#include "base/debug.h"
#include "base/utils.h"
#include "framebuf/bitmap.h"
#include "framebuf/bmfont.h"
#include "framebuf/dither.h"
#include "framebuf/kmeans.h"
#include "framebuf/octree.h"
#include "framebuf/palettes.h"
#include "framebuf/pixelfmt.h"
#include "framebuf/wu.h"
#include "io/path.h"
#include "wuss/component/dialogue.h"
#include "wuss/component/saveas.h"
#include "wuss/gadget/swatches.h"
#include "wuss/icon-spec.h"
#include "wuss/icon.h"
#include "wuss/menu.h"
#include "wuss/window.h"

#include "../common/common.h"
#include "../common/displaymenu.h"
#include "../common/maskedit.h"
#include "../palette/palette.h"

#include "../apps.h"
#include "../tasks.h"
#include "../common/taskapp.h"

#define DITHERING_MAX_NAME_LEN TASKAPP_IMAGE_NAME_MAX
#define DITHERING_SLIDER_W     128 /* slider dialogues' slider */
#define DITHERING_SWATCHES_W   128 /* Show palette window's initial side */
#define DITHERING_COLOURS_STEPS 8 /* Colours slider positions per doubling */
#define DITHERING_STRENGTH_STEP 1 /* strength animation: percent per tick */
/* ponytail: largest per-channel miss (0..255) a screen palette may make on a
 * target colour before the dither is flagged as unshowable. A plain RGB
 * distance; a perceptual one if the warning proves too eager or lax. */
#define DITHERING_SCREEN_TOLERANCE 32

/* dithering_task_t.palette: one of these five, or
 * DITHERING_PALETTE_FIRST_HEX plus an index into palettes[]. Octree, Wu and
 * K-means are computed from the image. Current is the screen mode's own
 * palette, so it needs a paletted mode. */
#define DITHERING_PALETTE_OCTREE 0
#define DITHERING_PALETTE_WU 1
#define DITHERING_PALETTE_KMEANS 2
#define DITHERING_PALETTE_DESKTOP 3
#define DITHERING_PALETTE_CURRENT 4
#define DITHERING_PALETTE_FIRST_HEX 5

/* Palette submenu rows: a submenu per kind of palette, then Show palette */
enum
{
  DITHERING_PALETTE_ROW_COMPUTED,
  DITHERING_PALETTE_ROW_FIXED,
  DITHERING_PALETTE_ROW_SHOW,
  DITHERING_PALETTE_ROW__LIMIT
};

/* Computed submenu rows */
enum
{
  DITHERING_COMPUTED_OCTREE,
  DITHERING_COMPUTED_WU,
  DITHERING_COMPUTED_KMEANS,
  DITHERING_COMPUTED_COLOURS,
  DITHERING_COMPUTED__LIMIT
};

/* Mask submenu rows */
enum
{
  DITHERING_MASK_EDIT,
  DITHERING_MASK_SAVE,
  DITHERING_MASK_CLEAR,
  DITHERING_MASK_STRENGTH,
  DITHERING_MASK_PALETTE,
  DITHERING_MASK__LIMIT
};

/* Fixed submenu rows: Desktop, Current, then one "N-colour" submenu per *.hex
 * file size */
#define DITHERING_FIXED_DESKTOP     0
#define DITHERING_FIXED_CURRENT     1
#define DITHERING_FIXED_FIRST_GROUP 2

/* Method submenu rows: Nearest alone, then a submenu per family, then
 * Linear light, which applies to both families */
enum
{
  DITHERING_METHOD_NEAREST,
  DITHERING_METHOD_ORDERED,
  DITHERING_METHOD_DIFFUSION,
  DITHERING_METHOD_LINEAR,
  DITHERING_METHOD__LIMIT
};

/* Error diffusion submenu rows: this option, then a row per method */
#define DITHERING_DIFFUSION_SERPENTINE 0
#define DITHERING_DIFFUSION_FIRST      1

/* Main menu rows */
enum
{
  DITHERING_MENU_SAVE,
  DITHERING_MENU_DISPLAY,
  DITHERING_MENU_COMPARE,
  DITHERING_MENU_PALETTE,
  DITHERING_MENU_METHOD,
  DITHERING_MENU_STRENGTH,
  DITHERING_MENU_MASK,
  DITHERING_MENU_PAUSE,
  DITHERING_MENU__LIMIT
};

/* window's task: a PNG or JPEG dropped on its icon or window (DataLoad)
 * reduced by dither_bitmap, optionally to a computed palette. A SELECT click toggles
 * between the dithered result and the original; MENU picks the options, and
 * every change re-dithers at once; Colours and Strength are slider
 * dialogues. Show palette opens a second window of swatches for the palette
 * the last dither targeted: SELECT selects one and a double-click edits it in
 * a colour picker, re-dithering live. An edit lasts until something builds a
 * fresh palette. A mask painted over the image scales the dither's strength at
 * each pixel and limits the pixels a computed palette is built from; the menu
 * turns either use off. Save writes the dithered result as a PNG. */
typedef struct dithering_task
{
  taskapp_instance_t base;
  wuss_window_t     *palette_window; /* Show palette's swatches, or NULL */
  bitmap_t           source;  /* owned base: rgbx8888 or rgba8888; NULL
                                * base until the first DataLoad */
  bitmap_t          *dithered; /* owned; NULL if the last dither failed */
  dither_scratch_t   scratch;  /* kept for re-dithering without allocating */
  int                show_original;
  int                compare;  /* split view: the original left of
                                * compare_x, the dither right of it */
  int                compare_x; /* the split, in document x, following
                                 * the pointer */
  colour_t           target[256]; /* the palette dithered to; ntarget is 0
                                   * if the last dither failed */
  int                ntarget;
  int                cell;     /* selected swatch, or -1 */
  int                editing;  /* target[] entry the open picker edits */
  int                edited;   /* target differs from the palette it was
                                * built as */
  wuss_colourpicker_t *picker; /* made on first edit; else NULL */
  maskedit_t         mask;     /* painted over the image */
  int                mask_strength; /* mask scales the strength per pixel */
  int                mask_palette;  /* mask picks the pixels a computed
                                     * palette is built from */
  int                mask_open; /* the mask was being edited when mask last
                                 * reported a change */

  dither_method_t    method;
  int                palette;  /* a DITHERING_PALETTE_* row */
  int                colours_pos; /* Colours slider position: computed
                                   * palette size is 2^(pos / STEPS) */
  int                strength; /* percent */
  int                animate;  /* cycle strength up and down while idle */
  int                strength_step; /* animated change per idle tick */
  int                serpentine;
  int                linear;   /* dither in linear light */
  screen_dither_t    dithering; /* how the image is blitted to the screen */
  int                scale;    /* percent the image is shown at */
  wuss_scaleview_t  *scaleview; /* borrowed: "Display"'s "Scale view" leaf,
                                 * shared by every instance; dropped at
                                 * QUIT */

  char               path[DPTLIB_MAXPATH]; /* file shown; "" until the
                                * first DataLoad */
  char               name[DITHERING_MAX_NAME_LEN]; /* leafname of the shown
                                * image, less ".png" */
  palette_groups_t   pals;     /* the *.hex files, grouped by size */

  wuss_menu_item_t   method_items[DITHERING_METHOD__LIMIT];
  wuss_menu_t        method_menu;
  wuss_menu_item_t   family_items[dither__LIMIT - 1 +
                                  DITHERING_DIFFUSION_FIRST]; /* every
                                * method but Nearest, plus the options
                                * heading the diffusion family; each family's
                                * menu is a slice */
  wuss_menu_t        ordered_menu;
  wuss_menu_t        diffusion_menu;
  wuss_menu_item_t   mask_items[DITHERING_MASK__LIMIT];
  wuss_menu_t        mask_menu;
  wuss_menu_item_t   computed_items[DITHERING_COMPUTED__LIMIT];
  wuss_menu_t        computed_menu;
  wuss_menu_item_t   fixed_items[DITHERING_FIXED_FIRST_GROUP +
                                 PALETTE_MAX_GROUPS];
  wuss_menu_t        fixed_menu;
  wuss_menu_item_t   palette_items[DITHERING_PALETTE_ROW__LIMIT];
  wuss_menu_t        palette_menu;
  displaymenu_t       display;  /* "Display" submenu */
  wuss_menu_item_t   menu_items[DITHERING_MENU__LIMIT];
  wuss_dialogue_t   *strength_dialogue; /* NULL once the window closes */
  wuss_slider_row_t  strength_row;
  wuss_dialogue_t   *colours_dialogue; /* NULL once the window closes */
  wuss_slider_row_t  colours_row;
}
dithering_task_t;

/* ----------------------------------------------------------------------- */

/* indexed by dither_method_t */
static const char *const dithering_method_names[dither__LIMIT] =
{
  [dither_NONE]                = "Nearest",

  [dither_CLUSTERED]           = "Clustered dot",
  [dither_RANDOM]              = "Random",
  [dither_BAYER_2]             = "Bayer 2x2",
  [dither_BAYER_4]             = "Bayer 4x4",
  [dither_BAYER_8]             = "Bayer 8x8",
  [dither_BAYER_16]            = "Bayer 16x16",
  [dither_BLUE_NOISE]          = "Blue noise",
  [dither_KNOLL]               = "Knoll",
  [dither_YLILUOMA]            = "Yliluoma",

  [dither_FLOYD_STEINBERG]     = "Floyd-Steinberg",
  [dither_JARVIS_JUDICE_NINKE] = "Jarvis-Judice-Ninke",
  [dither_STUCKI]              = "Stucki",
  [dither_ATKINSON]            = "Atkinson",
  [dither_BURKES]              = "Burkes",
  [dither_SIERRA]              = "Sierra",
  [dither_SIERRA_TWO_ROW]      = "Sierra Two-Row",
  [dither_SIERRA_LITE]         = "Sierra Lite",
  [dither_FAN]                 = "Fan",
  [dither_SHIAU_FAN]           = "Shiau-Fan",
  [dither_SHIAU_FAN_2]         = "Shiau-Fan 2",
  [dither_RIEMERSMA]           = "Riemersma",
  [dither_OSTROMOUKHOV]        = "Ostromoukhov",
  [dither_ZHOU_FANG]           = "Zhou-Fang"
};

/* every method but Nearest in menu order: the ordered family, then the error
 * diffusion family, each oldest first */
static const dither_method_t dithering_family_methods[] =
{
  dither_CLUSTERED,           /* printed halftones, 1880s */
  dither_RANDOM,              /* Roberts, 1962 */
  dither_BAYER_2,             /* 1973 */
  dither_BAYER_4,
  dither_BAYER_8,
  dither_BAYER_16,
  dither_BLUE_NOISE,          /* Ulichney, 1993 */
  dither_KNOLL,               /* Knoll, 1999 */
  dither_YLILUOMA,            /* Yliluoma, 2011 */

  dither_FLOYD_STEINBERG,     /* 1976 */
  dither_JARVIS_JUDICE_NINKE, /* 1976 */
  dither_STUCKI,              /* 1981 */
  dither_ATKINSON,            /* 1984 */
  dither_BURKES,              /* 1988 */
  dither_SIERRA,              /* 1989 */
  dither_SIERRA_TWO_ROW,      /* 1990 */
  dither_SIERRA_LITE,         /* 1990 */
  dither_FAN,                 /* 1992 */
  dither_SHIAU_FAN,           /* 1996 */
  dither_SHIAU_FAN_2,         /* 1996 */
  dither_RIEMERSMA,           /* 1998 */
  dither_OSTROMOUKHOV,        /* 2001 */
  dither_ZHOU_FANG            /* 2003 */
};

#define DITHERING_NORDERED 9 /* leading ordered entries in the table above */

/* a method's index in dithering_family_methods, or -1 for Nearest */
static int dithering_family_index(dither_method_t method)
{
  int i;

  for (i = 0; i < (int) NELEMS(dithering_family_methods); i++)
    if (dithering_family_methods[i] == method)
      return i;

  return -1;
}

/* ordered methods, Knoll's and Yliluoma's included, carry no error between
 * rows, so Serpentine does nothing for them. Riemersma walks a curve rather
 * than rows, so it has no use for Serpentine either. */
static int dithering_ordered(dither_method_t method)
{
  int i;

  i = dithering_family_index(method);
  return i >= 0 && i < DITHERING_NORDERED;
}

/* the Method submenu row a method sits on or under */
static int dithering_method_row(dither_method_t method)
{
  if (method == dither_NONE)
    return DITHERING_METHOD_NEAREST;

  return dithering_ordered(method) ? DITHERING_METHOD_ORDERED
                                   : DITHERING_METHOD_DIFFUSION;
}

#define dithering_rows(method) \
  (!dithering_ordered(method) && (method) != dither_RIEMERSMA)

/* ----------------------------------------------------------------------- */

/* Colours slider position to palette size: logarithmic, so each doubling
 * gets the same travel and every power of two is exact */
static int dithering_colours(int pos)
{
  return (int) floor(pow(2.0, (double) pos / DITHERING_COLOURS_STEPS) + 0.5);
}

static void dithering_free_dithered(dithering_task_t *dt)
{
  bitmap_destroy(NULL, dt->dithered);
  dt->dithered = NULL;
}

/* Drop the swatch selection and any open picker: the entry they refer to has
 * gone, or its window has */
static void dithering_edit_end(dithering_task_t *dt)
{
  wuss_colourpicker_destroy(dt->picker);
  dt->picker = NULL;
  dt->cell   = -1;
}

/* Gather the source pixels the mask lets through into area, a one-row bitmap
 * whose base the caller frees. The base is NULL if none are let through.
 * ponytail: a pixel is in or out, at half level; weight it by its level if
 * soft masks need to count, which needs weights in DPTLib's quantisers. */
static result_t dithering_mask_area(const dithering_task_t *dt,
                                    const bitmap_t         *mask,
                                    bitmap_t               *area)
{
  result_t        rc;
  uint32_t       *out;
  int             n;
  int             x, y;
  const uint32_t *src;
  const uint8_t  *m;

  rc = bitmap_create(NULL, area, dt->source.size, dt->source.format, NULL);
  if (rc != result_OK)
    return rc;

  out = area->base;
  n   = 0;
  for (y = 0; y < dt->source.size.h; y++)
  {
    src = (const uint32_t *) ((const char *) dt->source.base +
                              (size_t) y * dt->source.rowbytes);
    m   = (const uint8_t *) mask->base + (size_t) y * mask->rowbytes;
    for (x = 0; x < dt->source.size.w; x++)
      if (m[x] >= 128)
        out[n++] = src[x];
  }

  area->size = SIZE2D(n, 1);
  if (n == 0)
  {
    free(area->base);
    area->base = NULL;
  }

  return result_OK;
}

/* Compute an Octree, Wu or K-means palette from the pixels the mask lets
 * through, or from the whole image if there is no mask, it lets none through or
 * Limit palette is off. Sort it, as the quantisers' own orders mean nothing to
 * the eye. */
static result_t dithering_compute_palette(const dithering_task_t *dt,
                                          colour_t               *palette,
                                          int                    *ncolours)
{
  result_t        rc;
  bitmap_t        area;
  const bitmap_t *mask;
  const bitmap_t *src;
  int             max;

  area.base = NULL;
  mask      = dt->mask_palette ? maskedit_mask(&dt->mask) : NULL;
  if (mask != NULL)
  {
    rc = dithering_mask_area(dt, mask, &area);
    if (rc != result_OK)
      return rc;
  }

  src = area.base != NULL ? &area : &dt->source;
  max = dithering_colours(dt->colours_pos);
  if (dt->palette == DITHERING_PALETTE_OCTREE)
    rc = octree_make_palette(NULL, src, max, palette, ncolours);
  else if (dt->palette == DITHERING_PALETTE_KMEANS)
    rc = kmeans_make_palette(NULL, src, max, palette, ncolours);
  else
    rc = wu_make_palette(NULL, src, max, palette, ncolours);
  if (rc == result_OK)
    palettes_sort(palette, *ncolours);

  free(area.base);
  return rc;
}

static int dithering_computed_row(const dithering_task_t *dt);

/* Build the chosen palette and dither the source with it. If keep_palette is
 * set and the last dither succeeded, reuse its palette instead, sparing a
 * palette build when only the strength changed. On failure the window shows
 * the original instead. */
static result_t dithering_dither(dithering_task_t *dt, int keep_palette)
{
  result_t         rc;
  colour_t         palette[256];
  int              ncolours;
  const colour_t  *desktop;
  const char      *name;
  int              reuse;
  dither_options_t opts;
  bitmap_t        *out;

  if (dt->source.base == NULL)
    return result_OK;

  keep_palette = keep_palette && dt->ntarget > 0;
  if (keep_palette)
  {
    ncolours = dt->ntarget;
    memcpy(palette, dt->target, ncolours * sizeof(*palette));
    rc = result_OK;
  }
  else if (dithering_computed_row(dt) >= 0)
  {
    rc = dithering_compute_palette(dt, palette, &ncolours);
  }
  else if (dt->palette == DITHERING_PALETTE_DESKTOP)
  {
    desktop  = wuss_get_palette(dt->base.wuss, &ncolours);
    ncolours = MIN(ncolours, 256);
    memcpy(palette, desktop, ncolours * sizeof(*palette));
    rc = result_OK;
  }
  else if (dt->palette == DITHERING_PALETTE_CURRENT)
  {
    ncolours = pixelfmt_paletted_nentries(g_tasks.bm->format);
    if (g_tasks.bm->palette == NULL || ncolours == 0)
    {
      rc = result_NOT_SUPPORTED; /* a direct-colour mode has no palette */
    }
    else
    {
      memcpy(palette, g_tasks.bm->palette, ncolours * sizeof(*palette));
      rc = result_OK;
    }
  }
  else
  {
    name = dt->pals.names[dt->palette - DITHERING_PALETTE_FIRST_HEX];
    rc = palette_load_hex_n(wuss_get_resources(dt->base.wuss), name, palette,
                            NELEMS(palette), &ncolours);
  }

  /* the same palette means the same format, so the last result can be
   * overwritten, unless the source has since changed size */
  reuse = keep_palette && dt->dithered != NULL &&
          dt->dithered->size.w == dt->source.size.w &&
          dt->dithered->size.h == dt->source.size.h;

  if (rc == result_OK)
  {
    opts.method     = dt->method;
    opts.palette    = palette;
    opts.ncolours   = ncolours;
    opts.strength   = dt->strength;
    opts.serpentine = dt->serpentine;
    opts.linear     = dt->linear;
    opts.mask       = dt->mask_strength ? maskedit_mask(&dt->mask) : NULL;
    if (reuse)
    {
      rc  = dither_bitmap_into(NULL, &dt->source, &opts, &dt->scratch,
                               dt->dithered);
      out = dt->dithered;
    }
    else
    {
      rc = dither_bitmap(NULL, &dt->source, &opts, &out);
    }
  }

  if (!reuse || rc != result_OK)
    dithering_free_dithered(dt);
  dt->ntarget = 0;
  if (rc == result_OK)
  {
    dt->dithered = out;
    memcpy(dt->target, palette, ncolours * sizeof(*palette));
    dt->ntarget  = ncolours;
  }
  else
  {
    logf_warning("dithering: dither failed (rc=0x%X)", rc);
  }

  wuss_window_invalidate_visible(dt->base.window);
  /* a reused palette leaves the swatches as they were, unless the dither
   * failed and they go blank */
  if (!keep_palette || rc != result_OK)
  {
    dt->edited = 0;
    dithering_edit_end(dt);
    wuss_window_invalidate_visible(dt->palette_window);
  }

  return result_OK;
}

/* A dither which may be slow on a big image, so show the hourglass. The
 * strength animation's per-tick dithers go without, lest it flicker. */
static result_t dithering_apply(dithering_task_t *dt, int keep_palette)
{
  result_t rc;

  wuss_hourglass_on(dt->base.wuss);
  rc = dithering_dither(dt, keep_palette);
  wuss_hourglass_off(dt->base.wuss);

  return rc;
}

static void dithering_menu_refresh(dithering_task_t *dt);

/* Re-dither for a changed mask. The palette and any edits to it stay unless
 * the mask has a say in it. */
static result_t dithering_mask_apply(dithering_task_t *dt)
{
  return dithering_apply(dt,
                         !(dt->mask_palette && dithering_computed_row(dt) >= 0));
}

/* maskedit_changed_fn_t: a finished edit re-dithers. Mid-stroke, or when
 * editing only started or ended, just the tint changes. opaque is the
 * dithering_task_t */
static void dithering_mask_changed(void *opaque, int done)
{
  dithering_task_t *dt;
  int               open;
  int               toggled;

  dt = opaque;

  open          = maskedit_editing(&dt->mask);
  toggled       = open != dt->mask_open;
  dt->mask_open = open;

  if (done && !toggled)
    (void) dithering_mask_apply(dt);
  else
    wuss_window_invalidate_visible(dt->base.window);

  if (done)
    dithering_menu_refresh(dt);
}

/* wuss_saveas_save_fn_t: opaque is the dithering_task_t */
static result_t dithering_saveas_save(const char *path, void *opaque)
{
  dithering_task_t *dt;

  dt = opaque;
  if (dt->dithered == NULL)
    return result_BAD_ARG; /* the last dither failed; nothing to save */

  return bitmap_save_png(NULL, dt->dithered, path);
}

/* Seed Save As with "<image>-dithered.png". */
static void dithering_saveas_name(dithering_task_t *dt)
{
  char leafname[DITHERING_MAX_NAME_LEN + 16];

  snprintf(leafname, sizeof(leafname), "%s-dithered.png", dt->name);
  wuss_saveas_set_leafname(dt->base.saveas, leafname);
}

/* Fit the window to the image at the current scale. The window opens with
 * the first image, sized and placed for it. */
static result_t dithering_fit(dithering_task_t *dt)
{
  return task_window_fit(dt->base.delegate, &dt->base.window, "Dithering",
                         wuss_WINDOW_DEFAULT | wuss_WINDOW_FOCUSABLE,
                         wuss_NO_BACKDROP, /* the image covers it all */
                         maskedit_fit(&dt->mask,
                                      displaymenu_scaled_size(dt->source.size,
                                                              dt->scale)),
                         SIZE2D(0, 0));
}

/* Dither next, an rgba8888 bitmap whose pixels it takes, named path and
 * name, resizing the window to fit */
static result_t dithering_take(dithering_task_t *dt,
                               const bitmap_t   *next,
                               const char       *path,
                               const char       *name)
{
  result_t rc;

  free(dt->source.base);
  dt->source = *next;
  maskedit_reset(&dt->mask, dt->source.size); /* a mask is for one image */
  dithering_menu_refresh(dt);
  strcpy(dt->name, name);
  dithering_saveas_name(dt);

  rc = dithering_fit(dt);
  if (rc != result_OK)
    return rc;

  snprintf(dt->path, sizeof(dt->path), "%s", path);
  task_set_doc_title(dt->base.window, path_leaf(path), "Dithering", 0,
                     dt->scale);
  return dithering_apply(dt, 0);
}

/* Load the PNG or JPEG at path and dither it, resizing the window to fit. A
 * load failure keeps the current image and is returned. */
static result_t dithering_show(dithering_task_t *dt, const char *path)
{
  result_t rc;
  char     name[DITHERING_MAX_NAME_LEN];
  bitmap_t next;

  rc = task_image_load(path, name, sizeof(name), &next, "dithering");
  if (rc != result_OK)
    return rc;

  return dithering_take(dt, &next, path, name);
}

/* taskapp_desc_t::bitmap: instance is the dithering_task_t */
static const bitmap_t *dithering_bitmap(void *instance)
{
  return ((dithering_task_t *) instance)->dithered;
}

/* ----- slider dialogues ----- */

static result_t dithering_strength_fillout(void *opaque)
{
  dithering_task_t *dt;

  dt = opaque;

  return wuss_slider_row_set(wuss_dialogue_window(dt->strength_dialogue),
                             &dt->strength_row, dt->strength);
}

/* The Colours row echoes its slider position; show the palette size
 * instead. */
static result_t dithering_colours_label(dithering_task_t *dt)
{
  char buf[WUSS_SLIDER_ROW_BUF];

  snprintf(buf, sizeof(buf), "%d", dithering_colours(dt->colours_pos));

  return wuss_icon_set_text(wuss_dialogue_window(dt->colours_dialogue),
                            dt->colours_row.value, buf);
}

static result_t dithering_colours_fillout(void *opaque)
{
  result_t          rc;
  dithering_task_t *dt;

  dt = opaque;

  rc = wuss_slider_row_set(wuss_dialogue_window(dt->colours_dialogue),
                           &dt->colours_row, dt->colours_pos);
  if (rc != result_OK)
    return rc;

  return dithering_colours_label(dt);
}

/* Build a slider dialogue titled and labelled title: the label, a min..max
 * slider and its value echo (fmt, sized to fit 0..shown_max, the values it
 * shows) in one row. Hover on the menu row opens it as a submenu; every drag
 * re-dithers at once. */
static result_t dithering_slider_create(dithering_task_t           *dt,
                                        const char                 *title,
                                        int                         min,
                                        int                         max,
                                        int                         value,
                                        const char                 *fmt,
                                        int                         shown_max,
                                        wuss_dialogue_fillout_fn_t *fillout,
                                        wuss_dialogue_t           **dialogue,
                                        wuss_slider_row_t          *row)
{
  result_t         rc;
  wuss_icon_spec_t specs[3];
  wuss_icon_t     *made[3];
  char             buf[WUSS_SLIDER_ROW_BUF];
  int              label_w, value_w, slider_h, width, height;
  box_t            label_box, slider_box, value_box;

  label_w  = task_text_width(dt->base.wuss, title);
  value_w  = wuss_slider_row_value_width(dt->base.wuss, fmt, 0, shown_max);
  slider_h = wuss_std_height(dt->base.wuss, wuss_STD_SLIDER);
  width    = 2 * wuss_STD_INSET + label_w + DITHERING_SLIDER_W + value_w +
             2 * wuss_STD_GAP;
  height   = 2 * wuss_STD_INSET + slider_h;

  rc = wuss_dialogue_create(dt->base.delegate, SIZE2D(width, height), title,
                            fillout, dt, dialogue);
  if (rc != result_OK)
    return rc;

  wuss_dialogue_set_focusable(*dialogue, 0);

  label_box  = (box_t) BOX_POS_SIZE(wuss_STD_INSET, wuss_STD_INSET, label_w,
                                    slider_h);
  slider_box = (box_t) BOX_POS_SIZE(label_box.x1 + wuss_STD_GAP,
                                    wuss_STD_INSET, DITHERING_SLIDER_W,
                                    slider_h);
  value_box  = (box_t) BOX_POS_SIZE(slider_box.x1 + wuss_STD_GAP,
                                    wuss_STD_INSET, value_w, slider_h);

  wuss_icon_spec_label(&specs[0], label_box, title,
                       wuss_ICON_FLAGS_JUSTIFY_RIGHT);
  wuss_icon_spec_slider_row(&specs[1], &specs[2], slider_box, value_box,
                            wuss_SLIDER_HORIZONTAL, min, max, value, fmt, 0,
                            buf, sizeof(buf));

  rc = wuss_icon_create_array(wuss_dialogue_window(*dialogue), specs,
                              NELEMS(specs), made);
  if (rc != result_OK)
  {
    wuss_dialogue_destroy(*dialogue);
    *dialogue = NULL;
    return rc;
  }

  wuss_slider_row_bind(row, made[1], made[2], fmt, min, max, 0);

  return result_OK;
}

/* ----------------------------------------------------------------------- */

/* group the *.hex files by entry count, then add a Fixed row per group */
static void dithering_group_palettes(dithering_task_t *dt)
{
  int              i;
  palette_group_t *grp;

  palette_groups_build(&dt->pals, wuss_get_resources(dt->base.wuss));

  for (i = 0; i < dt->pals.ngroups; i++)
  {
    grp = &dt->pals.groups[i];
    WUSS_MENU_ITEM_MENU(dt->fixed_items, DITHERING_FIXED_FIRST_GROUP + i,
                        grp->title,
                        i == 0 ? wuss_MENU_ITEM_DASHED : wuss_MENU_ITEM_NONE,
                        &grp->menu);
  }
}

/* the group holding the current palette, or -1 for a computed palette, Desktop
 * or Current */
static int dithering_current_group(const dithering_task_t *dt)
{
  int file;
  int i;

  file = dt->palette - DITHERING_PALETTE_FIRST_HEX;
  for (i = 0; i < dt->pals.ngroups; i++)
    if (file >= dt->pals.groups[i].start &&
        file < dt->pals.groups[i].start + dt->pals.groups[i].n)
      return i;

  return -1;
}

/* the Computed submenu row of the current palette, or -1 */
static int dithering_computed_row(const dithering_task_t *dt)
{
  if (dt->palette == DITHERING_PALETTE_OCTREE)
    return DITHERING_COMPUTED_OCTREE;
  if (dt->palette == DITHERING_PALETTE_WU)
    return DITHERING_COMPUTED_WU;
  if (dt->palette == DITHERING_PALETTE_KMEANS)
    return DITHERING_COMPUTED_KMEANS;

  return -1;
}

/* the Palette submenu row the current palette sits under */
static int dithering_palette_row(const dithering_task_t *dt)
{
  return dithering_computed_row(dt) >= 0 ? DITHERING_PALETTE_ROW_COMPUTED
                                         : DITHERING_PALETTE_ROW_FIXED;
}

/* the Fixed submenu row the current palette sits on or under, or -1 */
static int dithering_fixed_row(const dithering_task_t *dt)
{
  int group;

  if (dt->palette == DITHERING_PALETTE_DESKTOP)
    return DITHERING_FIXED_DESKTOP;
  if (dt->palette == DITHERING_PALETTE_CURRENT)
    return DITHERING_FIXED_CURRENT;

  group = dithering_current_group(dt);
  return group < 0 ? -1 : DITHERING_FIXED_FIRST_GROUP + group;
}

/* one "Scale view" dialogue for every instance */
static displaymenu_scale_t dithering_scaleview;

/* Set the view's scale to percent, clamped, refitting the window. */
static result_t dithering_scale(dithering_task_t *dt, int percent)
{
  result_t             rc;
  displaymenu_anchor_t anchor;
  int                  old;

  if (dt->base.window == NULL)
    return result_OK;

  anchor    = displaymenu_anchor_get(dt->base.wuss, dt->base.window,
                                     POINT(0, 0), dt->scale);
  old       = dt->scale;
  dt->scale = CLAMP(percent, wuss_SCALEVIEW_MIN, wuss_SCALEVIEW_MAX);
  /* the compare divider is in the document: keep it on the same image point */
  dt->compare_x = (int) ((int64_t) dt->compare_x * dt->scale / old);
  task_set_doc_title(dt->base.window, path_leaf(dt->path), "Dithering", 0,
                     dt->scale);
  if (dt == dithering_scaleview.owner)
    (void) wuss_scaleview_set_percent(dt->scaleview, dt->scale);

  rc = dithering_fit(dt);
  displaymenu_anchor_restore(&anchor, dt->base.window, POINT(0, 0),
                             dt->scale);

  return rc;
}

/* Fit the view to the screen (to_screen non-zero) or to the window. */
static result_t dithering_fit_view(dithering_task_t *dt, int to_screen)
{
  result_t rc;
  int      percent;

  if (dt->base.window == NULL)
    return result_OK;

  percent = displaymenu_fit_percent(dt->base.window, to_screen,
                                    dt->source.size);
  rc = dithering_scale(dt, percent);
  if (rc == result_OK && to_screen)
    (void) wuss_window_place(dt->base.window, &displaymenu_fit_place);

  return rc;
}

/* The window opens with the first image. */
static result_t dithering_init(dithering_task_t *task)
{
  result_t rc;
  int      i;

  task->method     = dither_FLOYD_STEINBERG;
  task->palette    = DITHERING_PALETTE_OCTREE;
  task->cell       = -1;
  task->colours_pos = 4 * DITHERING_COLOURS_STEPS; /* 16 */
  task->strength   = 100;
  task->strength_step = DITHERING_STRENGTH_STEP;
  task->serpentine = 1;
  task->mask_strength = 1;
  task->mask_palette  = 1;
  /* the dither already targets a palette: a second, ordered one on the way
   * to the screen would only muddy it */
  task->dithering  = screen_DITHER_NEAREST;
  task->scale      = 100;

  rc = displaymenu_scale_get(&dithering_scaleview, task->base.wuss,
                             (displaymenu_scale_fn_t) dithering_scale,
                             &task->scaleview);
  if (rc != result_OK)
    return rc;

  rc = maskedit_init(&task->mask, &task->base, dithering_mask_changed, task);
  if (rc != result_OK)
    return rc;

  /* a diffusion method's row sits after the option's row, the first of them
   * below a rule */
  for (i = 0; i < (int) NELEMS(dithering_family_methods); i++)
    WUSS_MENU_ITEM(task->family_items,
                   i < DITHERING_NORDERED ? i : i + DITHERING_DIFFUSION_FIRST,
                   dithering_method_names[dithering_family_methods[i]],
                   i == DITHERING_NORDERED ? wuss_MENU_ITEM_DASHED
                                           : wuss_MENU_ITEM_NONE);
  WUSS_MENU_ITEM(task->family_items,
                 DITHERING_NORDERED + DITHERING_DIFFUSION_SERPENTINE,
                 "Serpentine", wuss_MENU_ITEM_NONE);
  WUSS_MENU_TITLE(task->ordered_menu, "Ordered", task->family_items,
                  DITHERING_NORDERED);
  WUSS_MENU_TITLE(task->diffusion_menu, "Error diffusion",
                  &task->family_items[DITHERING_NORDERED],
                  DITHERING_DIFFUSION_FIRST +
                  (int) NELEMS(dithering_family_methods) - DITHERING_NORDERED);

  WUSS_MENU_ITEM(task->method_items, DITHERING_METHOD_NEAREST,
                 dithering_method_names[dither_NONE], wuss_MENU_ITEM_NONE);
  WUSS_MENU_ITEM_MENU(task->method_items, DITHERING_METHOD_ORDERED,
                      "Ordered", wuss_MENU_ITEM_NONE, &task->ordered_menu);
  WUSS_MENU_ITEM_MENU(task->method_items, DITHERING_METHOD_DIFFUSION,
                      "Error diffusion", wuss_MENU_ITEM_NONE,
                      &task->diffusion_menu);
  WUSS_MENU_ITEM(task->method_items, DITHERING_METHOD_LINEAR, "Linear light",
                 wuss_MENU_ITEM_DASHED);
  WUSS_MENU_TITLE(task->method_menu, "Method", task->method_items,
                  DITHERING_METHOD__LIMIT);

  WUSS_MENU_ITEM(task->computed_items, DITHERING_COMPUTED_OCTREE, "Octree",
                 wuss_MENU_ITEM_NONE);
  WUSS_MENU_ITEM(task->computed_items, DITHERING_COMPUTED_WU, "Wu",
                 wuss_MENU_ITEM_NONE);
  WUSS_MENU_ITEM(task->computed_items, DITHERING_COMPUTED_KMEANS, "K-means",
                 wuss_MENU_ITEM_NONE);
  /* window set once the dialogue exists */
  WUSS_MENU_ITEM(task->computed_items, DITHERING_COMPUTED_COLOURS, "Colours",
                 wuss_MENU_ITEM_DASHED | wuss_MENU_ITEM_BORROWED_SUBMENU |
                 wuss_MENU_ITEM_PRE_OPEN);
  WUSS_MENU_TITLE(task->computed_menu, "Computed", task->computed_items,
                  DITHERING_COMPUTED__LIMIT);

  WUSS_MENU_ITEM_SHORTCUT(task->mask_items, DITHERING_MASK_EDIT, "Edit mask",
                          wuss_MENU_ITEM_NONE, "T");
  WUSS_MENU_ITEM(task->mask_items, DITHERING_MASK_SAVE, "Save mask",
                 wuss_MENU_ITEM_NONE);
  wuss_saveas_attach(maskedit_saveas(&task->mask),
                     &task->mask_items[DITHERING_MASK_SAVE]);
  WUSS_MENU_ITEM(task->mask_items, DITHERING_MASK_CLEAR, "Clear mask",
                 wuss_MENU_ITEM_NONE);
  WUSS_MENU_ITEM(task->mask_items, DITHERING_MASK_STRENGTH, "Limit strength",
                 wuss_MENU_ITEM_DASHED);
  WUSS_MENU_ITEM(task->mask_items, DITHERING_MASK_PALETTE, "Limit palette",
                 wuss_MENU_ITEM_NONE);
  WUSS_MENU_TITLE(task->mask_menu, "Mask", task->mask_items,
                  DITHERING_MASK__LIMIT);

  WUSS_MENU_ITEM(task->fixed_items, DITHERING_FIXED_DESKTOP, "Desktop",
                 wuss_MENU_ITEM_NONE);
  WUSS_MENU_ITEM(task->fixed_items, DITHERING_FIXED_CURRENT, "Current",
                 wuss_MENU_ITEM_NONE);
  dithering_group_palettes(task);
  WUSS_MENU_TITLE(task->fixed_menu, "Fixed", task->fixed_items,
                  DITHERING_FIXED_FIRST_GROUP + task->pals.ngroups);

  WUSS_MENU_ITEM(task->palette_items, DITHERING_PALETTE_ROW_SHOW,
                 "Show palette", wuss_MENU_ITEM_DASHED);
  WUSS_MENU_ITEM_MENU(task->palette_items, DITHERING_PALETTE_ROW_COMPUTED,
                      "Computed", wuss_MENU_ITEM_NONE, &task->computed_menu);
  WUSS_MENU_ITEM_MENU(task->palette_items, DITHERING_PALETTE_ROW_FIXED,
                      "Fixed", wuss_MENU_ITEM_NONE, &task->fixed_menu);
  WUSS_MENU_TITLE(task->palette_menu, "Palette", task->palette_items,
                  DITHERING_PALETTE_ROW__LIMIT);

  displaymenu_init(&task->display, task->dithering);
  displaymenu_add_scale(&task->display,
                        wuss_scaleview_window(task->scaleview));
  taskapp_save_row(&task->base, task->menu_items, DITHERING_MENU_SAVE,
                   wuss_MENU_ITEM_NONE);
  WUSS_MENU_ITEM_MENU(task->menu_items, DITHERING_MENU_DISPLAY, "Display",
                      wuss_MENU_ITEM_NONE, &task->display.menu);
  WUSS_MENU_ITEM(task->menu_items, DITHERING_MENU_COMPARE, "Compare",
                 wuss_MENU_ITEM_NONE);
  WUSS_MENU_ITEM_MENU(task->menu_items, DITHERING_MENU_PALETTE, "Palette",
                      wuss_MENU_ITEM_NONE, &task->palette_menu);
  WUSS_MENU_ITEM_MENU(task->menu_items, DITHERING_MENU_METHOD, "Method",
                      wuss_MENU_ITEM_NONE, &task->method_menu);
  /* window set once the dialogue exists */
  WUSS_MENU_ITEM(task->menu_items, DITHERING_MENU_STRENGTH, "Strength",
                 wuss_MENU_ITEM_BORROWED_SUBMENU | wuss_MENU_ITEM_PRE_OPEN);
  WUSS_MENU_ITEM_MENU(task->menu_items, DITHERING_MENU_MASK, "Mask",
                      wuss_MENU_ITEM_NONE, &task->mask_menu);
  WUSS_MENU_ITEM_SHORTCUT(task->menu_items, DITHERING_MENU_PAUSE, "Pause",
                          wuss_MENU_ITEM_NONE, "SPACE");
  WUSS_MENU_TITLE(task->base.menu, "Dithering", task->menu_items,
                  DITHERING_MENU__LIMIT);

  rc = dithering_slider_create(task, "Strength", 0, 100, task->strength,
                               "%d%%", 100, dithering_strength_fillout,
                               &task->strength_dialogue, &task->strength_row);
  if (rc != result_OK)
    return rc;
  task->menu_items[DITHERING_MENU_STRENGTH].window =
    wuss_dialogue_window(task->strength_dialogue);

  /* 2..256 colours; the fillout replaces the position echo with the size */
  rc = dithering_slider_create(task, "Colours", 1 * DITHERING_COLOURS_STEPS,
                               8 * DITHERING_COLOURS_STEPS, task->colours_pos,
                               "%d", 256, dithering_colours_fillout,
                               &task->colours_dialogue, &task->colours_row);
  if (rc != result_OK)
    return rc;
  task->computed_items[DITHERING_COMPUTED_COLOURS].window =
    wuss_dialogue_window(task->colours_dialogue);

  return result_OK;
}

/* ----------------------------------------------------------------------- */

/* Show palette: open the swatches window beside the image, or close it */
static result_t dithering_toggle_palette_window(dithering_task_t *dt)
{
  wuss_place_t place;

  if (dt->palette_window != NULL)
  {
    wuss_window_destroy(dt->palette_window); /* fires no CLOSE */
    dt->palette_window = NULL;
    dithering_edit_end(dt);
    return result_OK;
  }

  place = task_place_after(dt->base.window);
  return wuss_window_create_at(dt->base.delegate, &place,
                               SIZE2D(DITHERING_SWATCHES_W,
                                      DITHERING_SWATCHES_W),
                               "Target palette",
                               (wuss_WINDOW_DEFAULT & ~wuss_WINDOW_HSCROLL) | wuss_WINDOW_NO_RESIZE_BLIT, /* the grid spans the window, so a resize redraws all of it */
                               wuss_BACKDROP_COLOUR(wuss_COLOUR_WINDOW),
                               SIZE2D(DITHERING_SWATCHES_W,
                                      DITHERING_SWATCHES_W),
                               SIZE2D(0, 0), &dt->palette_window);
}

/* a roughly-square grid of the target palette across the visible content */
static void dithering_swatches(const dithering_task_t *dt,
                               const box_t            *bounds,
                               wuss_swatches_t        *swatches)
{
  swatches->bbox     = (box_t) BOX_POS_SIZE(0, 0, bounds->x1 - bounds->x0,
                                            bounds->y1 - bounds->y0);
  swatches->columns  = 0;
  swatches->gap      = 0;
  swatches->outline  = 0;
  swatches->colours  = dt->target;
  swatches->ncolours = dt->ntarget;
  swatches->selected = dt->cell;
}

static void dithering_redraw_palette(dithering_task_t   *dt,
                                     const wuss_event_t *event)
{
  wuss_swatches_t swatches;

  if (dt->ntarget == 0)
    return; /* the backdrop shows */

  dithering_swatches(dt, event->data.redraw.bounds, &swatches);
  wuss_swatches_draw(&swatches, event);
}

/* wuss_colourpicker_changed_fn_t: re-dither to the palette with the edited
 * entry swapped in. A failed dither shows the original, so it is not passed
 * on. */
static result_t dithering_picker_changed(colour_t colour, void *opaque)
{
  dithering_task_t *dt;

  dt = opaque;

  if (dt->editing >= dt->ntarget)
    return result_OK; /* a failed dither emptied the palette */

  dt->target[dt->editing] = colour;
  dt->edited = 1;
  (void) dithering_dither(dt, 1);
  wuss_window_invalidate_visible(dt->palette_window);

  return result_OK;
}

/* SELECT on a swatch selects it, and a double-click edits it */
static result_t dithering_swatch_click(dithering_task_t   *dt,
                                       const wuss_event_t *event)
{
  result_t        rc;
  box_t           content;
  wuss_swatches_t swatches;
  int             i;

  wuss_window_get_content_bounds(dt->palette_window, &content);
  dithering_swatches(dt, &content, &swatches);

  i = wuss_swatches_hit_test(&swatches, event->data.mouse.point);
  if (i < 0)
    return result_OK;

  if (i != dt->cell)
  {
    dt->cell = i;
    wuss_window_invalidate_visible(dt->palette_window);
  }

  if (!(event->data.mouse.button & wuss_BUTTON_DOUBLE))
    return result_OK;

  if (dt->picker == NULL)
  {
    wuss_set_task_parent(dt->base.wuss, wuss_task_get_root(dt->base.delegate));
    rc = wuss_colourpicker_create(dt->base.wuss, "Target colour",
                                  dithering_picker_changed, dt, &dt->picker);
    wuss_set_task_parent(dt->base.wuss, NULL);
    if (rc != result_OK)
      return rc;
  }

  dt->editing = i;

  return wuss_colourpicker_open(dt->picker, dt->target[i]);
}

/* True if the screen can show every target colour near enough: always in a
 * direct-colour mode, else each must have a close entry in the screen's
 * palette, or the dither's careful mix is lost to nearest-colour mapping. */
static int dithering_screen_shows(const dithering_task_t *dt,
                                  const screen_t         *scr)
{
  int            n;
  int            i;
  pixelfmt_any_t idx;
  unsigned int   tr, tg, tb;
  unsigned int   sr, sg, sb;

  n = pixelfmt_paletted_nentries(scr->format);
  if (scr->palette == NULL || n == 0)
    return 1;

  for (i = 0; i < dt->ntarget; i++)
  {
    idx = colour_to_pixel(scr->palette, n, dt->target[i], scr->format);
    colour_get_rgb(&dt->target[i], &tr, &tg, &tb);
    colour_get_rgb(&scr->palette[idx], &sr, &sg, &sb);
    if (abs((int) tr - (int) sr) > DITHERING_SCREEN_TOLERANCE ||
        abs((int) tg - (int) sg) > DITHERING_SCREEN_TOLERANCE ||
        abs((int) tb - (int) sb) > DITHERING_SCREEN_TOLERANCE)
      return 0;
  }

  return 1;
}

/* Compare: draw the original left of the split and the dither right of it,
 * each clipped to its side, with the image's top left at x,y. */
static result_t dithering_redraw_compare(dithering_task_t *dt,
                                         screen_t         *scr,
                                         int               x,
                                         int               y)
{
  result_t rc;
  int      split;
  screen_t side;

  split = x + dt->compare_x;

  side         = *scr;
  side.clip.x1 = MIN(scr->clip.x1, split);
  if (!box_is_empty(&side.clip))
  {
    rc = displaymenu_draw(&side, x, y, &dt->source, dt->scale, dt->dithering);
    if (rc != result_OK)
      return rc;
  }

  side         = *scr;
  side.clip.x0 = MAX(scr->clip.x0, split);
  if (box_is_empty(&side.clip))
    return result_OK;

  return displaymenu_draw(&side, x, y, dt->dithered, dt->scale,
                          dt->dithering);
}

/* Compare: move the split to document x, repainting what lies between. */
static void dithering_compare_move(dithering_task_t *dt, int x)
{
  box_t band;

  if (x == dt->compare_x)
    return;

  band.x0       = MIN(x, dt->compare_x);
  band.x1       = MAX(x, dt->compare_x);
  band.y0       = 0;
  band.y1       = dt->source.size.h * dt->scale / 100 + 1;
  dt->compare_x = x;
  wuss_window_invalidate(dt->base.window, &band);
}

static result_t dithering_redraw(dithering_task_t   *dt,
                                 wuss_window_t      *window,
                                 const wuss_event_t *event)
{
  result_t        rc;
  const box_t    *bounds;
  const bitmap_t *bm;
  int             x, y;
  int             compare;
  const char     *label;
  bmfont_t       *font;
  int             ascent;
  point_t         pos;

  if (window == dt->palette_window)
  {
    dithering_redraw_palette(dt, event);
    return result_OK;
  }

  bounds = event->data.redraw.bounds;
  if (dt->source.base == NULL)
    return result_OK; /* unreachable: the window opens with the first image */

  bm = (dt->show_original || dt->dithered == NULL) ? &dt->source
                                                       : dt->dithered;

  x = bounds->x0 - event->data.redraw.scroll.x;
  y = bounds->y0 - event->data.redraw.scroll.y;
  compare = dt->compare && dt->dithered != NULL;
  if (compare)
    rc = dithering_redraw_compare(dt, event->data.redraw.scr, x, y);
  else
    rc = displaymenu_draw(event->data.redraw.scr, x, y, bm, dt->scale,
                          dt->dithering);
  if (rc == result_OK && maskedit_editing(&dt->mask))
    rc = maskedit_draw(&dt->mask, event->data.redraw.scr, x, y, dt->scale);
  if (rc != result_OK || compare)
    return rc;

  /* say over the image's top left when it isn't the dither, or the screen
   * can't show the dither faithfully */
  if (dt->show_original)
    label = "(Dither disabled)";
  else if (bm == dt->dithered &&
           !dithering_screen_shows(dt, event->data.redraw.scr))
    label = "(Screen mode can't show this palette)";
  else
    return result_OK;

  font = wuss_get_font(dt->base.wuss);
  if (font == NULL)
    return result_OK;

  bmfont_get_info(font, NULL, NULL, &ascent, NULL);
  pos = POINT(x + 2, y + 2 + ascent);
  return wuss_text_draw(dt->base.wuss, wuss_FONT_SLOT_REGULAR,
                        event->data.redraw.scr, label,
                        (int) strlen(label), colour_rgb(0x00, 0x00, 0x00),
                        colour_rgb(0xFF, 0xFF, 0xFF), &pos, NULL);
}

/* the Error diffusion submenu row of a method, or -1 if it has none */
static int dithering_diffusion_row(dither_method_t method)
{
  int family;

  family = dithering_family_index(method);
  if (family < DITHERING_NORDERED)
    return -1;

  return family - DITHERING_NORDERED + DITHERING_DIFFUSION_FIRST;
}

/* Set the submenus' ticks and the rows' disabled states from the task, in
 * the items for the next open and in place on any level now open, as an
 * ADJUST pick leaves the menu open. Run on open, after every pick and when
 * the mask changes. Colours and Limit palette only apply to the computed
 * palettes, Serpentine only to methods which scan rows and Current only to a
 * paletted screen mode, so each is disabled otherwise. */
static void dithering_menu_refresh(dithering_task_t *dt)
{
  wuss_menu_handle_t h;
  int                family;
  int                group;
  int                i;

  h = dt->base.menu_handle;

  wuss_menu_disable_item_live(h, &dt->computed_menu,
                              DITHERING_COMPUTED_COLOURS,
                              dithering_computed_row(dt) < 0);
  wuss_menu_disable_item_live(h, &dt->mask_menu, DITHERING_MASK_PALETTE,
                              dithering_computed_row(dt) < 0);
  wuss_menu_tick_item_live(h, &dt->mask_menu, DITHERING_MASK_EDIT,
                           maskedit_editing(&dt->mask));
  wuss_menu_tick_item_live(h, &dt->mask_menu, DITHERING_MASK_STRENGTH,
                           dt->mask_strength);
  wuss_menu_tick_item_live(h, &dt->mask_menu, DITHERING_MASK_PALETTE,
                           dt->mask_palette);
  wuss_menu_disable_item_live(h, &dt->mask_menu, DITHERING_MASK_SAVE,
                              maskedit_mask(&dt->mask) == NULL);
  wuss_menu_disable_item_live(h, &dt->mask_menu, DITHERING_MASK_CLEAR,
                              maskedit_mask(&dt->mask) == NULL);
  wuss_menu_disable_item_live(h, &dt->fixed_menu, DITHERING_FIXED_CURRENT,
                              g_tasks.bm->palette == NULL);
  wuss_menu_disable_item_live(h, &dt->diffusion_menu,
                              DITHERING_DIFFUSION_SERPENTINE,
                              !dithering_rows(dt->method));

  /* a method's tick shows on both its row and its family's row */
  family = dithering_family_index(dt->method);
  wuss_menu_tick_exclusive_live(h, &dt->method_menu,
                                dithering_method_row(dt->method));
  wuss_menu_tick_item_live(h, &dt->method_menu, DITHERING_METHOD_LINEAR,
                           dt->linear);
  wuss_menu_tick_exclusive_live(h, &dt->ordered_menu,
                                family < DITHERING_NORDERED ? family : -1);
  wuss_menu_tick_exclusive_live(h, &dt->diffusion_menu,
                                dithering_diffusion_row(dt->method));
  wuss_menu_tick_item_live(h, &dt->diffusion_menu,
                           DITHERING_DIFFUSION_SERPENTINE, dt->serpentine);

  /* a palette's tick shows on its own row and on every row leading to it */
  group = dithering_current_group(dt);
  wuss_menu_tick_exclusive_live(h, &dt->palette_menu,
                                dithering_palette_row(dt));
  wuss_menu_tick_item_live(h, &dt->palette_menu, DITHERING_PALETTE_ROW_SHOW,
                           dt->palette_window != NULL);
  wuss_menu_tick_exclusive_live(h, &dt->computed_menu,
                                dithering_computed_row(dt));
  wuss_menu_tick_exclusive_live(h, &dt->fixed_menu, dithering_fixed_row(dt));
  for (i = 0; i < dt->pals.ngroups; i++)
    wuss_menu_tick_exclusive_live(h, &dt->pals.groups[i].menu,
                                  i == group ? dt->palette -
                                               DITHERING_PALETTE_FIRST_HEX -
                                               dt->pals.groups[i].start
                                             : -1);
}

static result_t dithering_menu_open(dithering_task_t *dt)
{
  result_t     rc;
  unsigned int ticks;
  point_t      at;

  dithering_menu_refresh(dt);

  rc = wuss_scaleview_set_percent(dt->scaleview, dt->scale);
  if (rc != result_OK)
    return rc;
  dithering_scaleview.owner = dt;

  ticks = 0;
  if (dt->compare)
    ticks |= 1u << DITHERING_MENU_COMPARE;
  if (!dt->animate)
    ticks |= 1u << DITHERING_MENU_PAUSE;

  wuss_get_pointer(dt->base.wuss, &at);
  return wuss_menu_open_ticked(dt->base.delegate, &dt->base.menu, ticks, at,
                               &dt->base.menu_handle);
}

static result_t dithering_menu_select(dithering_task_t   *dt,
                                      const wuss_event_t *event)
{
  result_t           rc;
  const wuss_menu_t *menu;
  int                index;
  int                group;

  menu  = event->data.menu_select.menu;
  index = event->data.menu_select.index;

  if (menu == &dt->palette_menu && index == DITHERING_PALETTE_ROW_SHOW)
  {
    rc = dithering_toggle_palette_window(dt);
    wuss_menu_tick_item_live(dt->base.menu_handle, menu, index,
                             dt->palette_window != NULL);
    return rc;
  }

  if (menu == &dt->mask_menu && index == DITHERING_MASK_EDIT &&
      dt->base.window != NULL)
    return maskedit_toggle(&dt->mask, dt->base.window); /* updates the menu */

  if (menu == &dt->mask_menu && index == DITHERING_MASK_CLEAR)
  {
    maskedit_reset(&dt->mask, dt->source.size);
    dithering_menu_refresh(dt);
    return dithering_mask_apply(dt);
  }

  /* without a mask, neither use changes the result */
  if (menu == &dt->mask_menu && index == DITHERING_MASK_STRENGTH)
  {
    dt->mask_strength = !dt->mask_strength;
    dithering_menu_refresh(dt);
    return maskedit_mask(&dt->mask) ? dithering_apply(dt, 1) : result_OK;
  }

  if (menu == &dt->mask_menu && index == DITHERING_MASK_PALETTE)
  {
    dt->mask_palette = !dt->mask_palette;
    dithering_menu_refresh(dt);
    return maskedit_mask(&dt->mask) ? dithering_apply(dt, 0) : result_OK;
  }

  if (menu == &dt->base.menu && index == DITHERING_MENU_COMPARE)
  {
    dt->compare   = !dt->compare;
    dt->compare_x = dt->source.size.w * dt->scale / 200; /* the middle */
    wuss_menu_tick_item_live(dt->base.menu_handle, menu, index, dt->compare);
    wuss_window_invalidate_visible(dt->base.window);
    return result_OK;
  }

  if (menu == &dt->base.menu && index == DITHERING_MENU_PAUSE)
  {
    dt->animate = !dt->animate;
    wuss_menu_tick_item_live(dt->base.menu_handle, menu, index, !dt->animate);
    return result_OK;
  }

  /* display only: the dither itself is unchanged */
  if (menu == &dt->display.dithering)
  {
    dt->dithering = displaymenu_select(&dt->display, dt->base.menu_handle,
                                       index);
    wuss_window_invalidate_visible(dt->base.window);
    return result_OK;
  }

  if (menu == &dt->display.menu)
  {
    if (index == DISPLAYMENU_FIT_SCREEN)
      return dithering_fit_view(dt, 1);
    if (index == DISPLAYMENU_FIT_WINDOW)
      return dithering_fit_view(dt, 0);
    return result_OK;
  }

  group = palette_groups_find(&dt->pals, menu);

  if (menu == &dt->method_menu && index == DITHERING_METHOD_NEAREST)
    dt->method = dither_NONE;
  else if (menu == &dt->method_menu && index == DITHERING_METHOD_LINEAR)
    dt->linear = !dt->linear;
  else if (menu == &dt->ordered_menu)
    dt->method = dithering_family_methods[index];
  else if (menu == &dt->diffusion_menu &&
           index == DITHERING_DIFFUSION_SERPENTINE)
    dt->serpentine = !dt->serpentine;
  else if (menu == &dt->diffusion_menu)
    dt->method = dithering_family_methods[DITHERING_NORDERED + index -
                                          DITHERING_DIFFUSION_FIRST];
  else if (menu == &dt->computed_menu && index == DITHERING_COMPUTED_OCTREE)
    dt->palette = DITHERING_PALETTE_OCTREE;
  else if (menu == &dt->computed_menu && index == DITHERING_COMPUTED_WU)
    dt->palette = DITHERING_PALETTE_WU;
  else if (menu == &dt->computed_menu && index == DITHERING_COMPUTED_KMEANS)
    dt->palette = DITHERING_PALETTE_KMEANS;
  else if (menu == &dt->fixed_menu && index == DITHERING_FIXED_DESKTOP)
    dt->palette = DITHERING_PALETTE_DESKTOP;
  else if (menu == &dt->fixed_menu && index == DITHERING_FIXED_CURRENT)
    dt->palette = DITHERING_PALETTE_CURRENT;
  else if (group >= 0)
    dt->palette = DITHERING_PALETTE_FIRST_HEX + dt->pals.groups[group].start +
                  index;
  else
    return result_OK; /* includes a click on a submenu row */

  dithering_menu_refresh(dt);

  /* a method and its options don't affect the palette: keep it, sparing a
   * rebuild and any edits */
  return dithering_apply(dt, menu == &dt->method_menu ||
                             menu == &dt->ordered_menu ||
                             menu == &dt->diffusion_menu);
}

/* True if the Current palette no longer matches the screen's: a mode or
 * screen palette change sends tasks no event of its own. An edited palette
 * differs from the screen's on purpose, so never counts. */
static int dithering_current_stale(const dithering_task_t *dt)
{
  int n;

  if (dt->palette != DITHERING_PALETTE_CURRENT || dt->edited)
    return 0;

  n = pixelfmt_paletted_nentries(g_tasks.bm->format);
  if (g_tasks.bm->palette == NULL || n == 0)
    return dt->ntarget > 0; /* now direct colour: drop the old dither */

  return n != dt->ntarget ||
         memcmp(dt->target, g_tasks.bm->palette, n * sizeof(*dt->target)) != 0;
}

/* Re-dither if Current has gone stale. Unless paused, bounce strength
 * between 0 and 100 a step per idle tick, re-dithering each time. The
 * dialogue's slider follows, in case it is open. */
static result_t dithering_idle(dithering_task_t *dt)
{
  result_t rc;
  int      next;

  /* the dialogues outlive the main window until they close too */
  if (dt->base.window == NULL || dt->source.base == NULL)
    return result_OK;

  if (dithering_current_stale(dt))
    return dithering_apply(dt, 0);

  if (!dt->animate)
    return result_OK;

  next = dt->strength + dt->strength_step;
  if (next < 0 || next > 100)
  {
    dt->strength_step = -dt->strength_step;
    next = dt->strength + dt->strength_step;
  }
  dt->strength = next;

  rc = wuss_slider_row_set(wuss_dialogue_window(dt->strength_dialogue),
                           &dt->strength_row, dt->strength);
  if (rc != result_OK)
    return rc;

  return dithering_dither(dt, 1);
}

static result_t dithering_handle(wuss_window_t      *window,
                                 const wuss_event_t *event,
                                 void               *task_data)
{
  result_t          rc;
  dithering_task_t *dt;
  int               old;

  dt = task_data;

  if (maskedit_event(&dt->mask, window, event, &rc))
    return rc;

  switch (event->kind)
  {
  case wuss_EVENT_REDRAW:
    return dithering_redraw(dt, window, event);

  case wuss_EVENT_MOUSE:
    /* the pointer paints the mask while it is being edited, so the original's
     * toggle and Compare's split stay put; MENU still opens the menu */
    if (window == dt->base.window && maskedit_editing(&dt->mask) &&
        !(event->data.mouse.action == wuss_MOUSE_DOWN &&
          (event->data.mouse.button & wuss_BUTTON_MENU)))
      return maskedit_mouse(&dt->mask, event, dt->scale);

    if (event->data.mouse.action == wuss_MOUSE_MOVE &&
        window == dt->base.window)
    {
      wuss_window_set_pointer(window, dt->compare
                                      ? wuss_POINTER_SHAPE_HRESIZE
                                      : wuss_POINTER_SHAPE_ARROW);
      if (dt->compare)
        dithering_compare_move(dt, event->data.mouse.point.x);
      return result_OK;
    }

    if (event->data.mouse.action != wuss_MOUSE_DOWN)
      return result_OK;

    if (window == dt->palette_window &&
        (event->data.mouse.button & wuss_BUTTON_SELECT))
      return dithering_swatch_click(dt, event);

    if (window != dt->base.window)
      return result_OK;

    if (event->data.mouse.button & wuss_BUTTON_SELECT)
    {
      dt->show_original = !dt->show_original;
      wuss_window_invalidate_visible(dt->base.window);
    }
    else if (event->data.mouse.button & wuss_BUTTON_MENU)
    {
      return dithering_menu_open(dt);
    }
    return result_OK;

  case wuss_EVENT_MENU_SELECT:
    return dithering_menu_select(dt, event);

  case wuss_EVENT_IDLE:
    return dithering_idle(dt);

  case wuss_EVENT_ICON:
    /* a press or a move needn't change the slider's value */
    old = dt->strength;
    if (window == wuss_dialogue_window(dt->strength_dialogue) &&
        wuss_slider_row_event(window, &dt->strength_row, event,
                              &dt->strength))
      return (dt->strength != old) ? dithering_dither(dt, 1) : result_OK;

    old = dt->colours_pos;
    if (window == wuss_dialogue_window(dt->colours_dialogue) &&
        wuss_slider_row_event(window, &dt->colours_row, event,
                              &dt->colours_pos))
    {
      /* the row echoed the raw position, even if unchanged: relabel */
      rc = dithering_colours_label(dt);
      if (rc != result_OK || dt->colours_pos == old)
        return rc;

      return dithering_apply(dt, 0);
    }
    return result_OK;

  case wuss_EVENT_PRE_SHOW:
    if (window == wuss_dialogue_window(dt->strength_dialogue))
      rc = wuss_dialogue_handle_pre_show(dt->strength_dialogue);
    else if (window == wuss_dialogue_window(dt->colours_dialogue))
      rc = wuss_dialogue_handle_pre_show(dt->colours_dialogue);
    else
      rc = result_OK;
    if (rc != result_OK)
      return rc;

    if (event->data.pre_show.handle == NULL)
      return result_OK;
    return wuss_menu_open_window_now(event->data.pre_show.handle,
                                     event->data.pre_show.index);

  case wuss_EVENT_MESSAGE:
    if (dt->base.window == NULL || window != dt->base.window)
      return result_OK;
    return taskapp_window_data_load(dt->base.wuss, dt->base.delegate, dt,
                                    (taskapp_data_load_fn_t) dithering_show,
                                    event->data.message);

  case wuss_EVENT_PALETTE:
    if (dt->palette == DITHERING_PALETTE_DESKTOP)
      return dithering_apply(dt, 0);
    return result_OK;

  case wuss_EVENT_CLOSE_ADJUST:
    if (window != dt->base.window)
      return result_OK;
    return task_close_adjust(dt->base.wuss, dt->base.delegate, window, dt->path,
                             event);

  case wuss_EVENT_CLOSE:
    wuss_dialogue_handle_close(dt->strength_dialogue, window);
    wuss_dialogue_handle_close(dt->colours_dialogue, window);
    if (window == dt->palette_window)
    {
      dt->palette_window = NULL;
      dithering_edit_end(dt);
    }
    if (window == dt->base.window)
    {
      /* the swatches and mask are meaningless without their image */
      maskedit_destroy(&dt->mask);
      wuss_window_destroy(dt->palette_window);
      dt->palette_window = NULL;
      dithering_edit_end(dt);
      /* the hidden dialogues are more windows on this autoclose task:
       * close them too, else the task outlives its main window */
      wuss_dialogue_destroy(dt->strength_dialogue);
      dt->strength_dialogue = NULL;
      wuss_dialogue_destroy(dt->colours_dialogue);
      dt->colours_dialogue = NULL;
    }
    return result_OK;

  case wuss_EVENT_QUIT:
    displaymenu_scale_put(&dithering_scaleview, dt, &dt->scaleview);
    maskedit_destroy(&dt->mask);
    wuss_colourpicker_destroy(dt->picker);
    wuss_dialogue_destroy(dt->colours_dialogue);
    wuss_dialogue_destroy(dt->strength_dialogue);
    dithering_free_dithered(dt);
    dither_scratch_free(NULL, &dt->scratch);
    free(dt->source.base);
    return result_OK;

  case wuss_EVENT_SCROLL:
  {
    int percent;

    if (window != dt->base.window)
      return result_OK;

    percent = displaymenu_zoom_wheel(event, dt->scale);
    return percent > 0 ? dithering_scale(dt, percent) : result_OK;
  }

  case wuss_EVENT_KEY:
  {
    int percent;

    percent = displaymenu_zoom_key(event->data.key.code,
                                   event->data.key.modifiers, dt->scale);
    if (percent > 0)
      return dithering_scale(dt, percent);

    return wuss_menu_dispatch_shortcut(dt->base.delegate, &dt->base.menu,
                                       event);
  }

  default:
    return result_OK;
  }
}

const taskapp_desc_t dithering_desc =
{
  .name          = "Dithering",
  .purpose       = "Error-diffusion image dithering",
  .data_load     = (taskapp_data_load_fn_t) dithering_show,
  .flags         = taskapp_desc_FLAG_DROP_ONLY |
                   taskapp_desc_FLAG_ALL_WINDOWS, /* the palette window takes
                                                   * clicks too */
  .instance_size = sizeof(dithering_task_t),
  .init          = (taskapp_init_fn_t) dithering_init,
  .handle        = dithering_handle,
  .save          = dithering_saveas_save,
  .bitmap        = dithering_bitmap,
  .data_load_bitmap = taskapp_take_bitmap,
  .take_image    = (taskapp_take_image_fn_t) dithering_take,
  .edits         = taskapp_image_types
};

result_t dithering_app_create(wuss_t *wuss)
{
  return taskapp_install(wuss, &dithering_desc);
}

#endif /* WUSS_APP */
