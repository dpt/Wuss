/* wuss/tasks/sparking/sparking.c -- looping particle animations task */

#ifdef WUSS_APP

#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#ifdef FORTIFY
#include "fortify/fortify.h"
#endif

#include "base/utils.h"
#include "framebuf/bitmap-anim.h"
#include "framebuf/bitmap.h"
#include "framebuf/colour.h"
#include "framebuf/particles.h"
#include "geom/point.h"
#include "io/filetype.h"
#include "utils/rng.h"
#include "wuss/component/dialogue.h"
#include "wuss/component/saveas.h"
#include "wuss/menu.h"
#include "wuss/window.h"

#include "../common/common.h"
#include "../common/confdlg.h"
#include "../common/displaymenu.h"

#include "../apps.h"
#include "../common/taskapp.h"

#define SPARKING_DELAY  40 /* of a frame, in ms */
#define SPARKING_MUTATE 8  /* most a setting moves, in percent of its range */

/* Main menu rows */
enum
{
  SPARKING_MENU_DISPLAY,
  SPARKING_MENU_SAVE,
  SPARKING_MENU_SIZE,
  SPARKING_MENU_LENGTH,
  SPARKING_MENU_COLOURS,
  SPARKING_MENU_CONFIG,
  SPARKING_MENU_PRESETS,
  SPARKING_MENU_MUTATE,
  SPARKING_MENU_RANDOMISE,
  SPARKING_MENU_RESET,
  SPARKING_MENU_PAUSE,
  SPARKING_MENU__LIMIT
};

/* ----------------------------------------------------------------------- */

static const int sparking_sizes[] = { 64, 128, 256, 512 };
static const char *const sparking_size_names[] =
{
  "64 x 64", "128 x 128", "256 x 256", "512 x 512"
};

static const int sparking_lengths[] = { 16, 32, 64, 128 };
static const char *const sparking_length_names[] =
{
  "16 frames", "32 frames", "64 frames", "128 frames"
};

/* Rows of sparking_colours */
enum
{
  SPARKING_FIRE,
  SPARKING_ICE,
  SPARKING_SLIME,
  SPARKING_MAGIC,
  SPARKING_SMOKE
};

/* The colours for brightnesses from none to full */
static const struct
{
  const char *name;
  struct
  {
    unsigned int pos;
    unsigned int rgb;
  }
  stops[4];
}
sparking_colours[] =
{
  { "Fire",
    { { 0, 0x000000 }, { 90, 0xB01000 }, { 180, 0xFFA010 },
      { 255, 0xFFFFE0 } } },
  { "Ice",
    { { 0, 0x000000 }, { 90, 0x0838A0 }, { 180, 0x40B8F0 },
      { 255, 0xF0FFFF } } },
  { "Slime",
    { { 0, 0x000000 }, { 90, 0x0A6018 }, { 180, 0x80E020 },
      { 255, 0xF8FFD0 } } },
  { "Magic",
    { { 0, 0x000000 }, { 90, 0x6010A0 }, { 180, 0xF050C0 },
      { 255, 0xFFF0FF } } },
  { "Smoke",
    { { 0, 0x000000 }, { 90, 0x404448 }, { 180, 0x9098A0 },
      { 255, 0xFFFFFF } } }
};

/* The dialogue's Default restores only what its rows edit: the rest, set by
 * the menus and drags, is put in by sparking_params */
static const particles_params_t sparking_defaults =
{
  .count      = 50,
  .life       = 50,
  .speed      = 15,
  .direction  = 270,
  .spread     = 60,
  .wander     = 20,
  .scatter    = 5,
  .size       = 12,
  .brightness = 50,
  .trail      = 80,
  .damping    = 2,
  .pull       = 0
};

/* Whole looks, sorted by name: the settings, in the dialogue's order, the
 * colours, the emitter and the attractor */
static const struct
{
  const char *name;
  int         settings[12];
  int         colours;
  point_t     emitter;
  point_t     attractor;
}
sparking_presets[] =
{
  { "Bubbles",
    { 60, 90, 6, 270, 30, 25, 80, 16, 100, 50, 0, 0 },
    SPARKING_SLIME, { 500, 900 }, { 500, 250 } },
  { "Explosion",
    { 300, 40, 45, 0, 360, 15, 3, 10, 50, 80, 10, 0 },
    SPARKING_FIRE, { 500, 500 }, { 500, 250 } },
  { "Fountain",
    { 300, 60, 35, 270, 40, 5, 2, 6, 80, 70, 0, 40 },
    SPARKING_ICE, { 500, 850 }, { 500, 850 } },
  { "Smoke",
    { 80, 90, 12, 270, 40, 25, 20, 32, 9, 85, 1, 0 },
    SPARKING_SMOKE, { 500, 850 }, { 500, 250 } },
  { "Snow",
    { 200, 100, 8, 90, 40, 15, 100, 6, 100, 30, 0, 0 },
    SPARKING_SMOKE, { 500, 500 }, { 500, 250 } },
  { "Sparkler",
    { 500, 25, 45, 0, 360, 60, 0, 5, 100, 65, 5, 0 },
    SPARKING_FIRE, { 500, 500 }, { 500, 250 } },
  { "Torch",
    { 200, 50, 20, 270, 20, 15, 10, 16, 18, 80, 3, 0 },
    SPARKING_FIRE, { 500, 800 }, { 500, 250 } },
  { "Vortex",
    { 200, 100, 20, 0, 20, 5, 10, 6, 60, 85, 0, 50 },
    SPARKING_MAGIC, { 500, 200 }, { 500, 500 } }
};

#define SPARKING_ROW(label, min, max, field) \
  { label, min, max, 0, offsetof(particles_params_t, field), NULL }

/* The Configuration dialogue */
static const confdlg_row_t sparking_rows[] =
{
  SPARKING_ROW("Particles", 1, 500, count),
  SPARKING_ROW("Life", 1, 100, life),
  SPARKING_ROW("Speed", 0, 100, speed),
  SPARKING_ROW("Direction", 0, 360, direction),
  SPARKING_ROW("Spread", 0, 360, spread),
  SPARKING_ROW("Wander", 0, 100, wander),
  SPARKING_ROW("Scatter", 0, 100, scatter),
  SPARKING_ROW("Size", 1, 50, size),
  SPARKING_ROW("Brightness", 1, 100, brightness),
  SPARKING_ROW("Trail", 0, 95, trail),
  SPARKING_ROW("Damping", 0, 50, damping),
  SPARKING_ROW("Pull", -100, 100, pull)
};

/* ----------------------------------------------------------------------- */

/* Window's task: an emitter's particles, drawn by DPTLib's particles in a
 * loop that also tiles. SELECT puts the emitter at the pointer and ADJUST the
 * attractor. Save writes one loop as an animated GIF. */
typedef struct sparking_task
{
  taskapp_instance_t base;
  particles_t       *particles;
  unsigned char     *frame; /* owned: a brightness per pixel */
  bitmap_t           shown; /* owned base: rgbx8888, frame in colour */
  int                side;  /* of both, in pixels */
  int                paused;
  unsigned int       due; /* time of the next frame */
  rng_t              rng; /* for Mutate and Randomise */

  int                length; /* of the loop, in frames */
  int                colours;
  colour_t           palette[256];
  particles_params_t config; /* the dialogue's rows, no more */
  point_t            emitter; /* in thousandths of the side */
  point_t            attractor;
  point_t           *held; /* whichever a press is moving, or NULL */
  uint32_t          seed;
  confdlg_t          conf;

  wuss_menu_item_t   size_items[NELEMS(sparking_sizes)];
  wuss_menu_t        size_menu;
  wuss_menu_item_t   length_items[NELEMS(sparking_lengths)];
  wuss_menu_t        length_menu;
  wuss_menu_item_t   colours_items[NELEMS(sparking_colours)];
  wuss_menu_t        colours_menu;
  wuss_menu_item_t   preset_items[NELEMS(sparking_presets)];
  wuss_menu_t        preset_menu;
  displaymenu_t      display; /* "Display" submenu */
  screen_dither_t    dithering;
  wuss_menu_item_t   menu_items[SPARKING_MENU__LIMIT];
}
sparking_task_t;

/* ----------------------------------------------------------------------- */

/* Tick the current settings, whether or not the menu is open. */
static void sparking_menu_update(sparking_task_t *task)
{
  wuss_menu_handle_t handle;
  int                i;

  handle = task->base.menu_handle;

  for (i = 0; sparking_sizes[i] != task->side; i++)
    ;
  wuss_menu_tick_exclusive_live(handle, &task->size_menu, i);
  for (i = 0; sparking_lengths[i] != task->length; i++)
    ;
  wuss_menu_tick_exclusive_live(handle, &task->length_menu, i);
  wuss_menu_tick_exclusive_live(handle, &task->colours_menu, task->colours);
  wuss_menu_tick_item_live(handle, &task->base.menu, SPARKING_MENU_PAUSE,
                           task->paused);
}

/* All that the particles depend on */
static particles_params_t sparking_params(const sparking_task_t *task)
{
  particles_params_t params;

  params             = task->config;
  params.frames      = task->length;
  params.emitter_x   = task->emitter.x / 1000.0f;
  params.emitter_y   = task->emitter.y / 1000.0f;
  params.attractor_x = task->attractor.x / 1000.0f;
  params.attractor_y = task->attractor.y / 1000.0f;
  params.seed        = task->seed;

  return params;
}

/* Give the running particles the current settings. */
static result_t sparking_update(sparking_task_t *task)
{
  particles_params_t params;

  params = sparking_params(task);

  return particles_set_params(task->particles, &params);
}

/* confdlg_applied_fn_t */
static result_t sparking_applied(sparking_task_t *task, int old)
{
  NOT_USED(old);

  return sparking_update(task);
}

static const confdlg_desc_t sparking_conf =
{
  sparking_rows, NELEMS(sparking_rows),
  &sparking_defaults, sizeof(sparking_defaults),
  (confdlg_applied_fn_t) sparking_applied
};

/* Show the current frame in the current colours. */
static void sparking_paint(sparking_task_t *task)
{
  int       i;
  uint32_t  pixels[256];
  uint32_t *out;

  for (i = 0; i < 256; i++)
    pixels[i] = colour_to_pixel(NULL, 0, task->palette[i], pixelfmt_rgbx8888);

  out = task->shown.base; /* its rows have no padding */
  for (i = 0; i < task->side * task->side; i++)
    out[i] = pixels[task->frame[i]];

  if (task->base.window != NULL)
    wuss_window_invalidate_visible(task->base.window);
}

/* Move on by a frame and show it. */
static void sparking_step(sparking_task_t *task)
{
  particles_step(task->particles, task->frame, task->side);
  sparking_paint(task);
}

static void sparking_set_colours(sparking_task_t *task, int colours)
{
  int           i;
  colour_stop_t stops[NELEMS(sparking_colours[0].stops)];

  task->colours = colours;
  for (i = 0; i < NELEMS(stops); i++)
  {
    stops[i].pos    = sparking_colours[colours].stops[i].pos;
    stops[i].colour = colour_hex(sparking_colours[colours].stops[i].rgb);
  }
  colour_ramp(stops, NELEMS(stops), task->palette, NELEMS(task->palette));
}

/* Start afresh with frames of the given side. A failure changes nothing. */
static result_t sparking_resize(sparking_task_t *task, int side)
{
  result_t           rc;
  unsigned char     *frame;
  bitmap_t           shown;
  particles_params_t params;
  particles_t       *particles;

  shown.base = NULL;
  frame      = malloc((size_t) side * side);
  if (frame == NULL)
    return result_OOM;

  rc = bitmap_create(NULL, &shown, SIZE2D(side, side), pixelfmt_rgbx8888,
                     NULL);
  if (rc != result_OK)
    goto failed;

  params = sparking_params(task);
  rc = particles_create(NULL, side, &params, &particles);
  if (rc != result_OK)
    goto failed;

  particles_destroy(task->particles);
  free(task->frame);
  free(task->shown.base);
  task->particles = particles;
  task->frame     = frame;
  task->shown     = shown;
  task->side      = side;

  particles_settle(task->particles); /* so as not to start empty */
  sparking_step(task);

  return result_OK;

failed:
  free(shown.base);
  free(frame);

  return rc;
}

/* Put the settings, colours, emitter and attractor as they start out. */
static void sparking_set_defaults(sparking_task_t *task)
{
  task->config    = sparking_defaults;
  task->emitter   = POINT(500, 750);
  task->attractor = POINT(500, 250);
  sparking_set_colours(task, 0);
}

static result_t sparking_reset(sparking_task_t *task)
{
  sparking_set_defaults(task);
  sparking_paint(task);

  return sparking_update(task);
}

/* Take on a preset's look, keeping the seed. */
static result_t sparking_preset(sparking_task_t *task, int preset)
{
  int i;

  for (i = 0; i < NELEMS(sparking_rows); i++)
    *(int *) ((char *) &task->config + sparking_rows[i].offset) =
      sparking_presets[preset].settings[i];
  task->emitter   = sparking_presets[preset].emitter;
  task->attractor = sparking_presets[preset].attractor;
  sparking_set_colours(task, sparking_presets[preset].colours);
  sparking_paint(task);

  return sparking_update(task);
}

/* Nudge every setting. The seed stays, so that the result resembles what it
 * came from. */
static result_t sparking_mutate(sparking_task_t *task)
{
  int                  i;
  const confdlg_row_t *row;
  int                 *value;
  int                  most;
  int                  nudged;

  for (i = 0; i < NELEMS(sparking_rows); i++)
  {
    row    = &sparking_rows[i];
    value  = (int *) ((char *) &task->config + row->offset);
    most   = (row->max - row->min) * SPARKING_MUTATE / 100;
    nudged = *value + (int) rng_range(&task->rng, 2 * most + 1) - most;
    *value = CLAMP(nudged, row->min, row->max);
  }

  return sparking_update(task);
}

/* New particles, with settings that suit a lively result. */
static result_t sparking_randomise(sparking_task_t *task)
{
  particles_params_t *config;

  config             = &task->config;
  config->count      = 40 + rng_range(&task->rng, 120);
  config->life       = 30 + rng_range(&task->rng, 71);
  config->speed      = 3 + rng_range(&task->rng, 30);
  config->direction  = rng_range(&task->rng, 361);
  config->spread     = 20 + rng_range(&task->rng, 341);
  config->wander     = rng_range(&task->rng, 60);
  config->scatter    = rng_range(&task->rng, 40);
  config->size       = 6 + rng_range(&task->rng, 15);
  config->brightness = 50 + rng_range(&task->rng, 51);
  config->trail      = 60 + rng_range(&task->rng, 31);
  config->damping    = rng_range(&task->rng, 10);
  config->pull       = rng_range(&task->rng, 81) - 40;
  task->seed         = rng_xorshift32(&task->rng);
  sparking_set_colours(task, rng_range(&task->rng, NELEMS(sparking_colours)));

  sparking_menu_update(task);
  sparking_paint(task);

  return sparking_update(task);
}

/* ----------------------------------------------------------------------- */

/* wuss_saveas_save_fn_t: opaque is the sparking_task_t.
 *
 * ponytail: draws and holds the whole loop at once, at most 32MB. Longer or
 * larger loops would want a writer that takes a frame at a time. */
static result_t sparking_save(const char *path, void *opaque)
{
  result_t           rc;
  sparking_task_t   *task;
  size_t             npixels;
  bitmap_anim_t      anim;
  unsigned char     *pixels;
  particles_params_t params;
  particles_t       *particles;
  int                i;
  bitmap_t          *delta;

  task      = opaque;
  npixels   = (size_t) task->side * task->side;
  particles = NULL;

  memset(&anim, 0, sizeof(anim));
  anim.canvas.size = SIZE2D(task->side, task->side);
  anim.nframes     = task->length;
  anim.loop        = 1;
  anim.frames      = calloc(anim.nframes, sizeof(*anim.frames));
  pixels           = malloc(npixels * anim.nframes);
  if (anim.frames == NULL || pixels == NULL)
  {
    rc = result_OOM;
    goto exit;
  }

  params = sparking_params(task);
  rc = particles_create(NULL, task->side, &params, &particles);
  if (rc != result_OK)
    goto exit;

  particles_settle(particles);
  for (i = 0; i < anim.nframes; i++)
  {
    delta = &anim.frames[i].delta;
    bitmap_init(NULL, delta, anim.canvas.size, pixelfmt_p8, task->side, NULL,
                pixels + i * npixels);
    delta->palette          = task->palette;
    anim.frames[i].delay_ms = SPARKING_DELAY;
    particles_step(particles, delta->base, delta->rowbytes);
  }

  rc = bitmap_anim_save_gif(NULL, &anim, path);

exit:
  particles_destroy(particles);
  free(pixels);
  free(anim.frames);

  return rc;
}

/* ----------------------------------------------------------------------- */

/* Build a submenu of names and hang it off row of the main menu. */
static void sparking_submenu(sparking_task_t       *task,
                             int                    row,
                             wuss_menu_item_flags_t flags,
                             const char            *title,
                             wuss_menu_t           *menu,
                             wuss_menu_item_t      *items,
                             const char *const     *names,
                             int                    nnames)
{
  int i;

  for (i = 0; i < nnames; i++)
    WUSS_MENU_ITEM(items, i, names[i], wuss_MENU_ITEM_NONE);
  WUSS_MENU_TITLE(*menu, title, items, nnames);
  WUSS_MENU_ITEM_MENU(task->menu_items, row, title, flags, menu);
}

static result_t sparking_init(sparking_task_t *task)
{
  result_t    rc;
  filetype_t  type;
  int         i;
  const char *names[NELEMS(sparking_colours)];
  const char *presets[NELEMS(sparking_presets)];

  rng_seed(&task->rng, (uint32_t) rand());
  task->seed      = rng_xorshift32(&task->rng);
  task->length    = 64;
  task->dithering = screen_DITHER_BLUE_NOISE;
  sparking_set_defaults(task);

  rc = sparking_resize(task, 256);
  if (rc != result_OK)
    return rc;

  task->due = wuss_get_time(task->base.wuss) + SPARKING_DELAY;

  rc = task_window_create(task->base.delegate, task->shown.size, "Sparking",
                          &task->base.window);
  if (rc != result_OK)
    return rc;

  type = filetype_from_riscos(filetype_RISCOS_GIF);
  wuss_saveas_set_filetype(task->base.saveas, &type);

  displaymenu_init(&task->display, task->dithering);
  WUSS_MENU_ITEM_MENU(task->menu_items, SPARKING_MENU_DISPLAY, "Display",
                      wuss_MENU_ITEM_NONE, &task->display.menu);
  taskapp_save_row(&task->base, task->menu_items, SPARKING_MENU_SAVE,
                   wuss_MENU_ITEM_DASHED);
  sparking_submenu(task, SPARKING_MENU_SIZE, wuss_MENU_ITEM_DASHED, "Size",
                   &task->size_menu, task->size_items, sparking_size_names,
                   NELEMS(sparking_size_names));
  sparking_submenu(task, SPARKING_MENU_LENGTH, wuss_MENU_ITEM_NONE, "Length",
                   &task->length_menu, task->length_items,
                   sparking_length_names, NELEMS(sparking_length_names));
  for (i = 0; i < NELEMS(sparking_colours); i++)
    names[i] = sparking_colours[i].name;
  sparking_submenu(task, SPARKING_MENU_COLOURS, wuss_MENU_ITEM_NONE,
                   "Colours", &task->colours_menu, task->colours_items, names,
                   NELEMS(names));
  WUSS_MENU_ITEM(task->menu_items, SPARKING_MENU_CONFIG, "Configuration",
                 wuss_MENU_ITEM_BORROWED_SUBMENU | wuss_MENU_ITEM_PRE_OPEN);
  for (i = 0; i < NELEMS(sparking_presets); i++)
    presets[i] = sparking_presets[i].name;
  sparking_submenu(task, SPARKING_MENU_PRESETS, wuss_MENU_ITEM_NONE,
                   "Presets", &task->preset_menu, task->preset_items, presets,
                   NELEMS(presets));
  WUSS_MENU_ITEM_SHORTCUT(task->menu_items, SPARKING_MENU_MUTATE, "Mutate",
                          wuss_MENU_ITEM_NONE, "M");
  WUSS_MENU_ITEM_SHORTCUT(task->menu_items, SPARKING_MENU_RANDOMISE,
                          "Randomise", wuss_MENU_ITEM_NONE, "^R");
  WUSS_MENU_ITEM_SHORTCUT(task->menu_items, SPARKING_MENU_RESET, "Reset",
                          wuss_MENU_ITEM_NONE, "R");
  WUSS_MENU_ITEM_SHORTCUT(task->menu_items, SPARKING_MENU_PAUSE, "Pause",
                          wuss_MENU_ITEM_DASHED, "SPACE");
  WUSS_MENU_TITLE(task->base.menu, "Sparking", task->menu_items,
                  SPARKING_MENU__LIMIT);

  rc = confdlg_create(&task->conf, &task->base, &sparking_conf,
                      &task->config);
  if (rc != result_OK)
    return rc;

  task->menu_items[SPARKING_MENU_CONFIG].window =
    wuss_dialogue_window(task->conf.dialogue);

  return result_OK;
}

/* ----------------------------------------------------------------------- */

/* MENU opens the menu. SELECT moves the emitter to the pointer and ADJUST the
 * attractor, for as long as they are held. */
static result_t sparking_mouse(sparking_task_t    *task,
                               const wuss_event_t *event)
{
  if (event->data.mouse.action == wuss_MOUSE_UP)
  {
    task->held = NULL;
    return result_OK;
  }

  /* only a press says which button it is */
  if (event->data.mouse.action == wuss_MOUSE_DOWN)
  {
    if (event->data.mouse.button & wuss_BUTTON_MENU)
    {
      sparking_menu_update(task);
      return wuss_menu_open_at_pointer(task->base.delegate, &task->base.menu,
                                       &task->base.menu_handle);
    }

    task->held = event->data.mouse.button & wuss_BUTTON_SELECT ?
                   &task->emitter : &task->attractor;
  }

  if (task->held == NULL)
    return result_OK;

  task->held->x = CLAMP(event->data.mouse.point.x * 1000 / task->side, 0,
                        1000);
  task->held->y = CLAMP(event->data.mouse.point.y * 1000 / task->side, 0,
                        1000);

  return sparking_update(task);
}

static result_t sparking_redraw(const sparking_task_t *task,
                                const wuss_event_t    *event)
{
  const box_t *bounds;

  bounds = event->data.redraw.bounds;

  return screen_copy_bitmap_dithered(event->data.redraw.scr,
                                     bounds->x0 - event->data.redraw.scroll.x,
                                     bounds->y0 - event->data.redraw.scroll.y,
                                     &task->shown, task->dithering);
}

static result_t sparking_menu_select(sparking_task_t    *task,
                                     const wuss_event_t *event)
{
  result_t           rc;
  const wuss_menu_t *menu;
  int                index;

  menu  = event->data.menu_select.menu;
  index = event->data.menu_select.index;

  rc = result_OK;
  if (menu == &task->display.dithering)
  {
    task->dithering = displaymenu_select(&task->display,
                                         task->base.menu_handle, index);
    wuss_window_invalidate_visible(task->base.window);
  }
  else if (menu == &task->size_menu)
  {
    rc = sparking_resize(task, sparking_sizes[index]);
    if (rc == result_OK)
      rc = task_refit_window(task->base.window, task->shown.size);
  }
  else if (menu == &task->length_menu)
  {
    task->length = sparking_lengths[index];
    rc = sparking_update(task);
  }
  else if (menu == &task->colours_menu)
  {
    sparking_set_colours(task, index);
    sparking_paint(task);
  }
  else if (menu == &task->preset_menu)
  {
    rc = sparking_preset(task, index);
  }
  else if (wuss_menu_select_is(event, &task->base.menu, SPARKING_MENU_MUTATE))
  {
    rc = sparking_mutate(task);
  }
  else if (wuss_menu_select_is(event, &task->base.menu,
                               SPARKING_MENU_RANDOMISE))
  {
    rc = sparking_randomise(task);
  }
  else if (wuss_menu_select_is(event, &task->base.menu, SPARKING_MENU_RESET))
  {
    rc = sparking_reset(task);
  }
  else if (wuss_menu_select_is(event, &task->base.menu, SPARKING_MENU_PAUSE))
  {
    task->paused = !task->paused;
  }

  sparking_menu_update(task);

  return rc;
}

static result_t sparking_idle(sparking_task_t *task)
{
  unsigned int now;

  /* the Configuration window shares this delegate, so the task can outlive
   * its main window */
  if (task->base.window == NULL || task->paused)
    return result_OK;

  now = wuss_get_time(task->base.wuss);
  if ((int) (now - task->due) < 0)
    return result_OK;

  /* a late frame does not hurry the ones after it */
  task->due += SPARKING_DELAY;
  if ((int) (now - task->due) >= 0)
    task->due = now + SPARKING_DELAY;

  sparking_step(task);

  return result_OK;
}

static result_t sparking_handle(wuss_window_t      *window,
                                const wuss_event_t *event,
                                void               *task_data)
{
  result_t         rc;
  sparking_task_t *task;

  task = task_data;

  switch (event->kind)
  {
  case wuss_EVENT_REDRAW:
    return sparking_redraw(task, event);

  case wuss_EVENT_MOUSE:
    return sparking_mouse(task, event);

  case wuss_EVENT_KEY:
    if (!task_key_is_plain(task->base.delegate, &task->base.menu, event, &rc))
      return rc;
    return result_WUSS_KEY_UNCLAIMED;

  case wuss_EVENT_IDLE:
    return sparking_idle(task);

  case wuss_EVENT_MENU_SELECT:
    return sparking_menu_select(task, event);

  case wuss_EVENT_QUIT:
    particles_destroy(task->particles);
    free(task->frame);
    free(task->shown.base);
    return confdlg_event(&task->conf, window, event);

  case wuss_EVENT_ICON:
  case wuss_EVENT_PRE_SHOW:
  case wuss_EVENT_CLOSE:
  case wuss_EVENT_RELAYOUT:
    return confdlg_event(&task->conf, window, event);

  default:
    return result_OK;
  }
}

result_t sparking_app_create(wuss_t *wuss)
{
  static const taskapp_desc_t desc =
  {
    .name          = "Sparking",
    .purpose       = "Looping particle animations",
    .instance_size = sizeof(sparking_task_t),
    .init          = (taskapp_init_fn_t) sparking_init,
    .handle        = sparking_handle,
    .save_name     = "sparking.gif",
    .save          = sparking_save
  };

  return taskapp_install(wuss, &desc);
}

#endif /* WUSS_APP */
