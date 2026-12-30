/* wuss/tasks/flowing/flowing.c -- fluid simulation in characters or pixels */

#ifdef WUSS_APP

#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef FORTIFY
#include "fortify/fortify.h"
#endif

#include "base/utils.h"
#include "framebuf/bmfont.h"
#include "framebuf/bmfontcache.h"
#include "framebuf/bmfontfamily.h"
#include "framebuf/colour.h"
#include "framebuf/screen.h"
#include "geom/box.h"
#include "geom/point.h"
#include "geom/size.h"
#include "io/filetype.h"
#include "io/path.h"
#include "utils/rng.h"
#include "wuss/component/dialogue.h"
#include "wuss/menu.h"
#include "wuss/window.h"

#include "../apps.h"
#include "../common/common.h"
#include "../common/confdlg.h"
#include "../common/speedmenu.h"
#include "../common/taskapp.h"
#include "flowing-sim.h"

/* window task: Yusuke Endoh's IOCCC fluid (see flowing-sim.c). Text is the
 * starting layout: '#' is wall and every other character is fluid. Menu >
 * Scene picks a layout and a text file dropped on the window or the icon
 * supplies another. Menu > Pixels (P) draws the fluid as a surface in place
 * of the original's characters. Menu > Configuration sets the gravity,
 * pressure and viscosity. Menu > Randomise (^R) picks a scene and those
 * settings. Menu > Reset (R) starts the layout again, Space toggles Menu >
 * Pause and < and > step Menu > Speed. Menu > Save writes the window's content
 * out. */

/* twice as tall as it is wide, as the simulation's units are */
#define FLOWING_FONT "RISC-OS-SystemTall Regular"

/* a character cell, in samples of the pixel mode's field */
#define FLOWING_CELL_W (FLOWING_FIELD_W / FLOWING_COLS)
#define FLOWING_CELL_H (FLOWING_FIELD_H / FLOWING_ROWS)

/* The boxes redrawn after a step. The window manager keeps 16 for the whole
 * screen, so leave some for others */
#define FLOWING_MAX_BOXES 12
#define FLOWING_MAX_GAP   4 /* unchanged cells worth redrawing to save a box */

/* ponytail: the rest of a longer file is ignored. This is room for every row
 * the simulation keeps, at an average of 1600 characters each */
#define FLOWING_FILE_MAX 65536

enum
{
  FLOWING_MENU_SAVE,
  FLOWING_MENU_PIXELS,
  FLOWING_MENU_PAUSE,
  FLOWING_MENU_SPEED,
  FLOWING_MENU_SCENE,
  FLOWING_MENU_CONFIG,
  FLOWING_MENU_RANDOMISE,
  FLOWING_MENU_RESET,
  FLOWING_MENU__COUNT
};

static const struct
{
  const char *name;
  const char *text;
}
flowing_scenes[] =
{
  {
    "Column",
    "\n\n\n"
    "     #                                                                   #\n"
    "     #oooooooooooooooooo                                                 #\n"
    "     #oooooooooooooooooo                                                 #\n"
    "     #oooooooooooooooooo                                                 #\n"
    "     #oooooooooooooooooo                                                 #\n"
    "     #oooooooooooooooooo                                                 #\n"
    "     #oooooooooooooooooo                                                 #\n"
    "     #oooooooooooooooooo                                                 #\n"
    "     #oooooooooooooooooo                                                 #\n"
    "     #oooooooooooooooooo                                                 #\n"
    "     #oooooooooooooooooo                                                 #\n"
    "     #oooooooooooooooooo                                                 #\n"
    "     #oooooooooooooooooo                                                 #\n"
    "     #oooooooooooooooooo                                                 #\n"
    "     #oooooooooooooooooo                       ####                      #\n"
    "     #oooooooooooooooooo                       ####                      #\n"
    "     #oooooooooooooooooo                       ####                      #\n"
    "     #####################################################################\n"
  },
  {
    "Terraces",
    "  #ooooooooooooooo\n"
    "  #ooooooooooooooo\n"
    "  #ooooooooooooooo\n"
    "  #ooooooooooooooo\n"
    "  #ooooooooooooooo\n"
    "  #ooooooooooooooo\n"
    "  #ooooooooooooooo\n"
    "  #ooooooooooooooo\n"
    "  ##################\n"
    "\n"
    "                  #\n"
    "                  ##################\n"
    "\n"
    "\n"
    "                                  #\n"
    "                                  ##################\n"
    "\n"
    "\n"
    "                                                  #                     #\n"
    "                                                  #                     #\n"
    "                                                  #                     #\n"
    "                                                  #######################\n"
  },
  {
    "Funnel",
    "              #oooooooooooooooooooooooooooooooooooooooooooooooo#\n"
    "              #oooooooooooooooooooooooooooooooooooooooooooooooo#\n"
    "              ##oooooooooooooooooooooooooooooooooooooooooooooo##\n"
    "                ###oooooooooooooooooooooooooooooooooooooooo###\n"
    "                   ###oooooooooooooooooooooooooooooooooo###\n"
    "                      ###oooooooooooooooooooooooooooo###\n"
    "                         ###oooooooooooooooooooooo###\n"
    "                            ###oooooooooooooooo###\n"
    "                               ###oooooooooo###\n"
    "                                  ##      ##\n"
    "\n"
    "\n"
    "\n"
    "\n"
    "                                     ##\n"
    "                                    ####\n"
    "\n"
    "              #                                                #\n"
    "              #                                                #\n"
    "              #                                                #\n"
    "              #                                                #\n"
    "              ##################################################\n"
  },
  {
    "Collision",
    "\n\n\n"
    "     #                                                                   #\n"
    "     #                                                                   #\n"
    "     #                                                                   #\n"
    "     #ooooooooooooooo                                     ooooooooooooooo#\n"
    "     #ooooooooooooooo                                     ooooooooooooooo#\n"
    "     #ooooooooooooooo                                     ooooooooooooooo#\n"
    "     #ooooooooooooooo                                     ooooooooooooooo#\n"
    "     #ooooooooooooooo                                     ooooooooooooooo#\n"
    "     #ooooooooooooooo                                     ooooooooooooooo#\n"
    "     #ooooooooooooooo                                     ooooooooooooooo#\n"
    "     #ooooooooooooooo                                     ooooooooooooooo#\n"
    "     #ooooooooooooooo                                     ooooooooooooooo#\n"
    "     #ooooooooooooooo                                     ooooooooooooooo#\n"
    "     #ooooooooooooooo                                     ooooooooooooooo#\n"
    "     #ooooooooooooooo                                     ooooooooooooooo#\n"
    "     #ooooooooooooooo                                     ooooooooooooooo#\n"
    "     #ooooooooooooooo                                     ooooooooooooooo#\n"
    "     #####################################################################\n"
  },
  {
    "Drop",
    "\n"
    "                                ooooooooooooooo\n"
    "                                ooooooooooooooo\n"
    "     #                          ooooooooooooooo                          #\n"
    "     #                          ooooooooooooooo                          #\n"
    "     #                          ooooooooooooooo                          #\n"
    "     #                          ooooooooooooooo                          #\n"
    "     #                          ooooooooooooooo                          #\n"
    "     #                          ooooooooooooooo                          #\n"
    "     #                                                                   #\n"
    "     #                                                                   #\n"
    "     #                                                                   #\n"
    "     #                                                                   #\n"
    "     #                                                                   #\n"
    "     #                                                                   #\n"
    "     #                                                                   #\n"
    "     #ooooooooooooooooooooooooooooooooooooooooooooooooooooooooooooooooooo#\n"
    "     #ooooooooooooooooooooooooooooooooooooooooooooooooooooooooooooooooooo#\n"
    "     #ooooooooooooooooooooooooooooooooooooooooooooooooooooooooooooooooooo#\n"
    "     #ooooooooooooooooooooooooooooooooooooooooooooooooooooooooooooooooooo#\n"
    "     #ooooooooooooooooooooooooooooooooooooooooooooooooooooooooooooooooooo#\n"
    "     #####################################################################\n"
  },
  {
    "Zigzag",
    "              #oooooooooooooooooooo                             #\n"
    "              #oooooooooooooooooooo                             #\n"
    "              #oooooooooooooooooooo                             #\n"
    "              #oooooooooooooooooooo                             #\n"
    "              #oooooooooooooooooooo                             #\n"
    "              #######################################           #\n"
    "              #                                                 #\n"
    "              #                                                 #\n"
    "              #                                                 #\n"
    "              #                                                 #\n"
    "              #           #######################################\n"
    "              #                                                 #\n"
    "              #                                                 #\n"
    "              #                                                 #\n"
    "              #                                                 #\n"
    "              #######################################           #\n"
    "              #                                                 #\n"
    "              #                                                 #\n"
    "              #                                                 #\n"
    "              #                                                 #\n"
    "              #                                                 #\n"
    "              #                                                 #\n"
    "              ###################################################\n"
  },
  {
    "Pegs",
    "              #         ooooooooooooooooooooooooooooooo         #\n"
    "              #         ooooooooooooooooooooooooooooooo         #\n"
    "              #         ooooooooooooooooooooooooooooooo         #\n"
    "              #         ooooooooooooooooooooooooooooooo         #\n"
    "              #         ooooooooooooooooooooooooooooooo         #\n"
    "              #         ooooooooooooooooooooooooooooooo         #\n"
    "              #                                                 #\n"
    "              #                                                 #\n"
    "              #    ##      ##      ##      ##      ##      ##   #\n"
    "              #                                                 #\n"
    "              #                                                 #\n"
    "              #        ##      ##      ##      ##      ##       #\n"
    "              #                                                 #\n"
    "              #                                                 #\n"
    "              #    ##      ##      ##      ##      ##      ##   #\n"
    "              #                                                 #\n"
    "              #                                                 #\n"
    "              #        ##      ##      ##      ##      ##       #\n"
    "              #                                                 #\n"
    "              #                                                 #\n"
    "              #                                                 #\n"
    "              #                                                 #\n"
    "              ###################################################\n"
  },
  {
    "Sluice",
    "\n\n\n"
    "     #                       ##                                          #\n"
    "     #                       ##                                          #\n"
    "     #ooooooooooooooooooooooo##                                          #\n"
    "     #ooooooooooooooooooooooo##                                          #\n"
    "     #ooooooooooooooooooooooo##                                          #\n"
    "     #ooooooooooooooooooooooo##                                          #\n"
    "     #ooooooooooooooooooooooo##                                          #\n"
    "     #ooooooooooooooooooooooo##                                          #\n"
    "     #ooooooooooooooooooooooo##                                          #\n"
    "     #ooooooooooooooooooooooo##                                          #\n"
    "     #ooooooooooooooooooooooo##                                          #\n"
    "     #ooooooooooooooooooooooo##                                          #\n"
    "     #ooooooooooooooooooooooo##                                          #\n"
    "     #ooooooooooooooooooooooo##                                          #\n"
    "     #ooooooooooooooooooooooo                                            #\n"
    "     #ooooooooooooooooooooooo                                            #\n"
    "     #ooooooooooooooooooooooo                                            #\n"
    "     #####################################################################\n"
  },
  {
    "U-bend",
    "\n\n"
    "            #                  ##################                 #\n"
    "            #oooooooooooooooooo##################                 #\n"
    "            #oooooooooooooooooo##              ##                 #\n"
    "            #oooooooooooooooooo##              ##                 #\n"
    "            #oooooooooooooooooo##              ##                 #\n"
    "            #oooooooooooooooooo##              ##                 #\n"
    "            #oooooooooooooooooo##              ##                 #\n"
    "            #oooooooooooooooooo##              ##                 #\n"
    "            #oooooooooooooooooo##              ##                 #\n"
    "            #oooooooooooooooooo##              ##                 #\n"
    "            #oooooooooooooooooo##              ##                 #\n"
    "            #oooooooooooooooooo##              ##                 #\n"
    "            #oooooooooooooooooo##              ##                 #\n"
    "            #oooooooooooooooooo##              ##                 #\n"
    "            #oooooooooooooooooo##              ##                 #\n"
    "            #oooooooooooooooooo##              ##                 #\n"
    "            #oooooooooooooooooo##################                 #\n"
    "            #oooooooooooooooooo                                   #\n"
    "            #oooooooooooooooooo                                   #\n"
    "            #######################################################\n"
  },
  {
    "Wuss",
    "\n\n\n"
    "        oo      oo  oo    oo   oooooo    oooooo   oo\n"
    "        oo      oo  oo    oo  oooooooo  oooooooo  oo\n"
    "        oo      oo  oo    oo  oo        oo        oo\n"
    "        oo  oo  oo  oo    oo  ooooooo   ooooooo   oo\n"
    "        oo  oo  oo  oo    oo   ooooooo   ooooooo  oo\n"
    "        oo oooo oo  oo    oo        oo        oo\n"
    "         ooo  ooo   oooooooo  oooooooo  oooooooo  oo\n"
    "         oo    oo    oooooo    oooooo    oooooo   oo\n"
    "\n"
    "\n"
    "\n"
    "      #             ##            ##            ##          #\n"
    "      #                                                     #\n"
    "      #                                                     #\n"
    "      #                                                     #\n"
    "      #                                                     #\n"
    "      #                                                     #\n"
    "      #######################################################\n"
  }
};

typedef struct flowing_task
{
  taskapp_instance_t base; /* must be first */
  wuss_menu_item_t   menu_items[FLOWING_MENU__COUNT];
  wuss_menu_item_t   scene_items[NELEMS(flowing_scenes)];
  wuss_menu_t        scene_menu;
  int                scene;    /* index into flowing_scenes; -1 for a file */
  speedmenu_t        speeds;
  int                paused;
  double             owed;     /* steps due, carried between idle ticks */
  confdlg_t          conf;
  flowing_config_t   config;
  rng_t              rng;      /* for Randomise */
  bmfont_t          *font;
  int                own_font; /* font came from the cache */
  int                cw, ch;   /* character cell */
  int                ascent;
  flowing_sim_t      sim;
  int                pixels;   /* draw bands, not sim.cells */
  flowing_field_t    field;    /* workspace for bands */

  /* what was last shown in each mode, to find what a step changes */
  int                looks[FLOWING_ROWS][FLOWING_COLS];
  unsigned char      bands[FLOWING_FIELD_H][FLOWING_FIELD_W];
}
flowing_task_t;

/* ----- configuration ----- */

static const flowing_config_t g_flowing_default_config =
  FLOWING_CONFIG_DEFAULT;

static const confdlg_row_t g_flowing_rows[] =
{
  { "Gravity",   -5,  5, 0, offsetof(flowing_config_t, gravity),   NULL },
  { "Sideways",  -5,  5, 0, offsetof(flowing_config_t, sideways),  NULL },
  { "Pressure",   0, 10, 0, offsetof(flowing_config_t, pressure),  NULL },
  { "Viscosity",  0, 20, 0, offsetof(flowing_config_t, viscosity), NULL }
};

/* confdlg_applied_fn_t: the next step reads the config, so nothing to do */
static result_t flowing_applied(void *instance, int old)
{
  NOT_USED(instance);
  NOT_USED(old);

  return result_OK;
}

static const confdlg_desc_t g_flowing_conf =
{
  g_flowing_rows, NELEMS(g_flowing_rows),
  &g_flowing_default_config, sizeof(g_flowing_default_config),
  flowing_applied
};

/* ----- updates ----- */

/* the colours of the pixel mode, each for field values below its limit.
 * Below the first is empty */
static const struct
{
  int           limit;
  unsigned char r, g, b;
}
flowing_bands[] =
{
  { FLOWING_FIELD_ONE * 3 / 8, 0x00, 0x00, 0x00 },
  { FLOWING_FIELD_ONE,         0xC8, 0xF0, 0xFF }, /* spray and surface */
  { FLOWING_FIELD_ONE * 2,     0x40, 0xB0, 0xFF },
  { FLOWING_FIELD_ONE * 4,     0x20, 0x48, 0x90 }, /* navy in 16 colours */
  { FLOWING_FIELD_WALL,        0x18, 0x28, 0x58 }, /* squeezed */
  { FLOWING_FIELD_WALL + 1,    0xA0, 0x98, 0x90 }
};

static int flowing_band(int value)
{
  int i;

  for (i = 0; value >= flowing_bands[i].limit; i++)
    ;

  return i;
}

/* all that decides how a cell is drawn, in one number: 0 if it is empty */
static int flowing_look(const flowing_cell_t *cell)
{
  int levels[3];

  if (cell->corners == 0)
    return 0;

  flowing_cell_levels(cell, levels);

  return flowing_cell_glyph(cell) |
         (levels[0] << 8) | (levels[1] << 12) | (levels[2] << 16);
}

/* bring looks up to date and mark the cells that differ */
static void flowing_update_looks(flowing_task_t *task,
                                 unsigned char   changed[FLOWING_ROWS][FLOWING_COLS])
{
  int row, col;
  int look;

  for (row = 0; row < FLOWING_ROWS; row++)
    for (col = 0; col < FLOWING_COLS; col++)
    {
      look = flowing_look(&task->sim.cells[row][col]);
      if (look == task->looks[row][col])
        continue;

      task->looks[row][col] = look;
      changed[row][col]     = 1;
    }
}

/* bring bands up to date and mark the cells that differ */
static void flowing_update_bands(flowing_task_t *task,
                                 unsigned char   changed[FLOWING_ROWS][FLOWING_COLS])
{
  int x, y;
  int band;

  flowing_sim_sample(&task->sim, task->field);

  for (y = 0; y < FLOWING_FIELD_H; y++)
    for (x = 0; x < FLOWING_FIELD_W; x++)
    {
      band = flowing_band(task->field[y][x]);
      if (band == task->bands[y][x])
        continue;

      task->bands[y][x] = band;
      changed[y / FLOWING_CELL_H][x / FLOWING_CELL_W] = 1;
    }
}

/* show the simulation as it now is, redrawing only the cells that differ */
static void flowing_refresh(flowing_task_t *task)
{
  unsigned char changed[FLOWING_ROWS][FLOWING_COLS];
  box_t         boxes[FLOWING_MAX_BOXES]; /* in cells */
  int           nboxes;
  int           row, col;
  box_t         run;
  int           i;

  memset(changed, 0, sizeof(changed));
  if (task->pixels)
    flowing_update_bands(task, changed);
  else
    flowing_update_looks(task, changed);

  nboxes = 0;
  for (row = 0; row < FLOWING_ROWS; row++)
  {
    run = (box_t) BOX_POS_SIZE(0, row, 0, 1);
    for (col = 0; col < FLOWING_COLS; col++)
    {
      if (!changed[row][col])
        continue;

      if (box_is_empty(&run) || col - run.x1 > FLOWING_MAX_GAP)
      {
        /* adds nothing if the run is still empty */
        (void) box_list_add(boxes, &nboxes, FLOWING_MAX_BOXES, &run);
        run.x0 = col;
      }
      run.x1 = col + 1;
    }
    (void) box_list_add(boxes, &nboxes, FLOWING_MAX_BOXES, &run);
  }

  for (i = 0; i < nboxes; i++)
  {
    boxes[i].x0 *= task->cw;
    boxes[i].y0 *= task->ch;
    boxes[i].x1 *= task->cw;
    boxes[i].y1 *= task->ch;
    wuss_window_invalidate(task->base.window, &boxes[i]);
  }
}

/* ----- layouts ----- */

static void flowing_menu_update(flowing_task_t *task)
{
  wuss_menu_tick_item_live(task->base.menu_handle, &task->base.menu,
                           FLOWING_MENU_PIXELS, task->pixels);
  wuss_menu_tick_item_live(task->base.menu_handle, &task->base.menu,
                           FLOWING_MENU_PAUSE, task->paused);
  wuss_menu_tick_exclusive_live(task->base.menu_handle, &task->scene_menu,
                                task->scene);
  speedmenu_set(&task->speeds, task->base.menu_handle, task->speeds.rate);
}

static void flowing_set_scene(flowing_task_t *task, int scene)
{
  const char *text;

  task->scene = scene;
  text        = flowing_scenes[scene].text;
  flowing_sim_load(&task->sim, text, strlen(text));
  flowing_refresh(task);
}

/* a scene and settings picked at random. The ranges are those that keep most
 * of the fluid in the scenes; any sideways pull soon empties them */
static void flowing_randomise(flowing_task_t *task)
{
  task->config.gravity   = 1 + rng_range(&task->rng, 2);
  task->config.sideways  = 0;
  task->config.pressure  = 2 + rng_range(&task->rng, 4);
  task->config.viscosity = 5 + rng_range(&task->rng, 7);
  flowing_set_scene(task, rng_range(&task->rng, NELEMS(flowing_scenes)));
}

/* taskapp_data_load_fn_t: take the text file at path as the layout */
static result_t flowing_show(flowing_task_t *task, const char *path)
{
  result_t rc;
  FILE    *f;
  char    *text;
  size_t   len;
  char     message[DPTLIB_MAXPATH + 96];

  text = NULL;

  rc = result_FILE_NOT_FOUND;
  f  = fopen(path, "rb");
  if (f == NULL)
    goto exit;

  rc   = result_OOM;
  text = malloc(FLOWING_FILE_MAX);
  if (text == NULL)
    goto exit;

  rc  = result_FILE_NOT_FOUND;
  len = fread(text, 1, FLOWING_FILE_MAX, f);
  if (ferror(f))
    goto exit;

  task->scene = -1;
  flowing_sim_load(&task->sim, text, len);
  flowing_menu_update(task);
  flowing_refresh(task);
  rc = result_OK;

exit:
  free(text);
  if (f != NULL)
    fclose(f);
  if (rc != result_OK)
  {
    snprintf(message, sizeof(message), "'%s' will not open: %s.",
             path_leaf(path), wuss_result_string(rc));
    taskapp_report(task->base.wuss, "Flowing", message);
  }
  return rc;
}

/* taskapp_data_load_fn_t, on a fresh instance: close it if path won't load */
static result_t flowing_load(flowing_task_t *task, const char *path)
{
  result_t rc;

  rc = flowing_show(task, path);
  if (rc != result_OK)
    wuss_task_destroy(task->base.delegate); /* its QUIT frees task */

  return rc;
}

/* ----- drawing ----- */

/* find a font and measure its cell. Falls back on the desktop's */
static void flowing_find_font(flowing_task_t *task)
{
  result_t rc;
  wuss_t  *wuss;
  char     path[DPTLIB_MAXPATH];

  wuss = task->base.wuss;

  rc = bmfontfamily_label_path(pathf("%s/resources/bmfonts",
                                     wuss_get_resources(wuss)),
                               FLOWING_FONT, path, sizeof(path));
  if (rc == result_OK)
    rc = bmfontcache_acquire(wuss_get_font_cache(wuss), path, &task->font);

  task->own_font = (rc == result_OK);
  if (!task->own_font)
    task->font = wuss_get_font(wuss);

  bmfont_get_info(task->font, NULL, &task->ch, &task->ascent, NULL);
  task->cw = bmfont_get_pitch(task->font);
}

/* a level of 0..5 in the 6x6x6 cube of a 256-colour terminal */
static unsigned int flowing_level(int level)
{
  return (level > 0) ? 55 + level * 40 : 0;
}

/* draw the bands of some cells, a run of one colour at a time. origin is the
 * top left of the whole grid */
static void flowing_draw_pixels(const flowing_task_t *task,
                                screen_t             *scr,
                                point_t               origin,
                                const box_t          *cells)
{
  int            i;
  pixelfmt_any_t pxls[NELEMS(flowing_bands)];
  int            w, h;
  int            x, y;
  int            y0, y1;
  int            start, end;
  int            band, next;
  int            x0, x1;

  for (i = 0; i < (int) NELEMS(flowing_bands); i++)
    pxls[i] = screen_colour_to_pixel(scr, colour_rgb(flowing_bands[i].r,
                                                     flowing_bands[i].g,
                                                     flowing_bands[i].b));

  w = FLOWING_COLS * task->cw;
  h = FLOWING_ROWS * task->ch;

  end = cells->x1 * FLOWING_CELL_W;

  for (y = cells->y0 * FLOWING_CELL_H; y < cells->y1 * FLOWING_CELL_H; y++)
  {
    y0 = y * h / FLOWING_FIELD_H;
    y1 = (y + 1) * h / FLOWING_FIELD_H;

    start = cells->x0 * FLOWING_CELL_W;
    band  = task->bands[y][start];
    for (x = start + 1; x <= end; x++)
    {
      next = (x < end) ? task->bands[y][x] : -1;
      if (next == band)
        continue;

      if (band > 0)
      {
        x0 = start * w / FLOWING_FIELD_W;
        x1 = x * w / FLOWING_FIELD_W;
        screen_fill_rect_value(scr, origin.x + x0, origin.y + y0,
                               SIZE2D(x1 - x0, y1 - y0), pxls[band]);
      }
      start = x;
      band  = next;
    }
  }
}

static result_t flowing_redraw(flowing_task_t     *task,
                               const wuss_event_t *event)
{
  screen_t             *scr;
  const box_t          *content, *bounds;
  point_t               origin;
  box_t                 cells;
  int                   row, col;
  const flowing_cell_t *cell;
  int                   levels[3];
  point_t               pos;
  char                  glyph;

  scr     = event->data.redraw.scr;
  content = event->data.redraw.content;
  bounds  = event->data.redraw.bounds;

  origin.x = bounds->x0 - event->data.redraw.scroll.x;
  origin.y = bounds->y0 - event->data.redraw.scroll.y;

  screen_fill_rect(scr, content->x0, content->y0, box_size(content),
                   colour_rgb(0x00, 0x00, 0x00));

  /* the cells that content touches: none if it is beyond the grid */
  cells.x0 = (content->x0 - origin.x) / task->cw;
  cells.y0 = (content->y0 - origin.y) / task->ch;
  cells.x1 = DIVIDE_ROUNDING_UP(content->x1 - origin.x, task->cw);
  cells.y1 = DIVIDE_ROUNDING_UP(content->y1 - origin.y, task->ch);
  cells.x1 = MIN(cells.x1, FLOWING_COLS);
  cells.y1 = MIN(cells.y1, FLOWING_ROWS);
  if (box_is_empty(&cells))
    return result_OK;

  if (task->pixels)
  {
    flowing_draw_pixels(task, scr, origin, &cells);
    return result_OK;
  }

  for (row = cells.y0; row < cells.y1; row++)
    for (col = cells.x0; col < cells.x1; col++)
    {
      cell = &task->sim.cells[row][col];
      if (cell->corners == 0)
        continue; /* empty: black, with a space for its character */

      pos.x = origin.x + col * task->cw;
      pos.y = origin.y + row * task->ch;

      flowing_cell_levels(cell, levels);
      screen_fill_rect(scr, pos.x, pos.y, SIZE2D(task->cw, task->ch),
                       colour_rgb(flowing_level(levels[0]),
                                  flowing_level(levels[1]),
                                  flowing_level(levels[2])));

      pos.y += task->ascent;
      glyph  = flowing_cell_glyph(cell);
      (void) bmfont_draw(task->font, scr, &glyph, 1,
                         colour_rgb(0xC0, 0xC0, 0xC0),
                         colour_rgba(0, 0, 0, 0), NULL, &pos, NULL);
    }

  return result_OK;
}

/* ----- events ----- */

static result_t flowing_mouse(flowing_task_t     *task,
                              const wuss_event_t *event)
{
  if (event->data.mouse.action != wuss_MOUSE_DOWN ||
      !(event->data.mouse.button & wuss_BUTTON_MENU))
    return result_OK;

  flowing_menu_update(task);

  return wuss_menu_open_at_pointer(task->base.delegate, &task->base.menu,
                                   &task->base.menu_handle);
}

static result_t flowing_key(flowing_task_t *task, const wuss_event_t *event)
{
  result_t rc;

  if (!task_key_is_plain(task->base.delegate, &task->base.menu, event, &rc))
    return rc;

  if (speedmenu_key(&task->speeds, task->base.menu_handle,
                    event->data.key.code))
    return result_OK;

  return result_WUSS_KEY_UNCLAIMED;
}

static result_t flowing_menu_select(flowing_task_t     *task,
                                    const wuss_event_t *event)
{
  if (speedmenu_selected(&task->speeds, task->base.menu_handle, event))
    return result_OK;

  if (event->data.menu_select.menu == &task->scene_menu)
  {
    flowing_set_scene(task, event->data.menu_select.index);
  }
  else if (wuss_menu_select_is(event, &task->base.menu, FLOWING_MENU_PAUSE))
  {
    task->paused = !task->paused;
  }
  else if (wuss_menu_select_is(event, &task->base.menu,
                               FLOWING_MENU_RANDOMISE))
  {
    flowing_randomise(task);
  }
  else if (wuss_menu_select_is(event, &task->base.menu, FLOWING_MENU_RESET))
  {
    flowing_sim_restart(&task->sim);
    flowing_refresh(task);
  }
  else if (wuss_menu_select_is(event, &task->base.menu, FLOWING_MENU_PIXELS))
  {
    task->pixels = !task->pixels;
    flowing_refresh(task);
    wuss_window_invalidate_visible(task->base.window);
  }

  flowing_menu_update(task);

  return result_OK;
}

static result_t flowing_idle(flowing_task_t *task)
{
  result_t rc;

  /* the Configuration window shares this delegate, so the task can outlive
   * its main window */
  if (task->base.window == NULL || task->paused)
    return result_OK;

  /* ponytail: speed follows the frame rate, as in Fireworks; feed a real
   * clock's delta here if that ever matters */
  task->owed += speedmenu_scale(&task->speeds);
  if (task->owed < 1.0)
    return result_OK;

  for (; task->owed >= 1.0; task->owed -= 1.0)
  {
    rc = flowing_sim_step(&task->sim, &task->config);
    if (rc != result_OK)
    {
      /* pause, or every tick would report it again */
      task->owed   = 0.0;
      task->paused = 1;
      flowing_menu_update(task);
      taskapp_report(task->base.wuss, "Flowing", wuss_result_string(rc));
      break;
    }
  }

  flowing_refresh(task);

  return result_OK;
}

static result_t flowing_handle(wuss_window_t      *window,
                               const wuss_event_t *event,
                               void               *task_data)
{
  flowing_task_t *task;

  task = task_data;

  switch (event->kind)
  {
  case wuss_EVENT_REDRAW:
    return flowing_redraw(task, event);

  case wuss_EVENT_MOUSE:
    return flowing_mouse(task, event);

  case wuss_EVENT_KEY:
    return flowing_key(task, event);

  case wuss_EVENT_IDLE:
    return flowing_idle(task);

  case wuss_EVENT_MENU_SELECT:
    return flowing_menu_select(task, event);

  case wuss_EVENT_MESSAGE:
    if (window == NULL || window != task->base.window)
      return result_OK;
    return taskapp_window_data_load(task->base.wuss, task->base.delegate, task,
                                    (taskapp_data_load_fn_t) flowing_show,
                                    event->data.message);

  case wuss_EVENT_QUIT:
    flowing_sim_discard(&task->sim);
    if (task->own_font)
      bmfontcache_release(wuss_get_font_cache(task->base.wuss), task->font);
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

/* ----- setup ----- */

static result_t flowing_init(flowing_task_t *task)
{
  result_t rc;
  int      i;

  flowing_find_font(task);
  task->config = g_flowing_default_config;
  rng_seed(&task->rng, (uint32_t) rand());

  rc = task_window_create(task->base.delegate,
                          SIZE2D(FLOWING_COLS * task->cw,
                                 FLOWING_ROWS * task->ch),
                          "Flowing", &task->base.window);
  if (rc != result_OK)
    return rc;

  rc = confdlg_create(&task->conf, &task->base, &g_flowing_conf,
                      &task->config);
  if (rc != result_OK)
    return rc;

  taskapp_save_row(&task->base, task->menu_items, FLOWING_MENU_SAVE,
                   wuss_MENU_ITEM_NONE);

  WUSS_MENU_ITEM_SHORTCUT(task->menu_items, FLOWING_MENU_PIXELS, "Pixels",
                          wuss_MENU_ITEM_DASHED, "P");

  WUSS_MENU_ITEM_SHORTCUT(task->menu_items, FLOWING_MENU_PAUSE, "Pause",
                          wuss_MENU_ITEM_DASHED, "SPACE");

  task->speeds.rate = SPEEDMENU_NORMAL;
  speedmenu_init(&task->speeds, task->menu_items, FLOWING_MENU_SPEED);

  for (i = 0; i < (int) NELEMS(flowing_scenes); i++)
    WUSS_MENU_ITEM(task->scene_items, i, flowing_scenes[i].name,
                   wuss_MENU_ITEM_NONE);
  WUSS_MENU_TITLE(task->scene_menu, "Scene", task->scene_items,
                  NELEMS(task->scene_items));
  WUSS_MENU_ITEM_MENU(task->menu_items, FLOWING_MENU_SCENE, "Scene",
                      wuss_MENU_ITEM_NONE, &task->scene_menu);

  WUSS_MENU_ITEM(task->menu_items, FLOWING_MENU_CONFIG, "Configuration",
                 wuss_MENU_ITEM_BORROWED_SUBMENU | wuss_MENU_ITEM_PRE_OPEN);
  task->menu_items[FLOWING_MENU_CONFIG].window =
    wuss_dialogue_window(task->conf.dialogue);

  WUSS_MENU_ITEM_SHORTCUT(task->menu_items, FLOWING_MENU_RANDOMISE,
                          "Randomise", wuss_MENU_ITEM_NONE, "^R");

  WUSS_MENU_ITEM_SHORTCUT(task->menu_items, FLOWING_MENU_RESET, "Reset",
                          wuss_MENU_ITEM_NONE, "R");

  WUSS_MENU_TITLE(task->base.menu, "Flowing", task->menu_items,
                  NELEMS(task->menu_items));

  flowing_set_scene(task, 0);

  return result_OK;
}

static const unsigned short flowing_edits[] =
{
  filetype_RISCOS_TEXT, filetype_RISCOS_MARKDOWN, 0
};

result_t flowing_app_create(wuss_t *wuss)
{
  static const taskapp_desc_t desc =
  {
    .name          = "Flowing",
    .purpose       = "Fluid simulation",
    .data_load     = (taskapp_data_load_fn_t) flowing_load,
    .edits         = flowing_edits,
    .instance_size = sizeof(flowing_task_t),
    .init          = (taskapp_init_fn_t) flowing_init,
    .handle        = flowing_handle,
    .save_name     = "flowing.png",
    .author        = "© Wuss contributors, after Yusuke Endoh (IOCCC 2012)"
  };

  return taskapp_install(wuss, &desc);
}

#endif /* WUSS_APP */
