/* wuss/tasks/minesweeping/minesweeping.c -- minesweeper task */

#ifdef WUSS_APP

#include <limits.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#ifdef FORTIFY
#include "fortify/fortify.h"
#endif

#include "base/utils.h"
#include "framebuf/bitmap.h"
#include "framebuf/bmfont.h"
#include "framebuf/colour.h"
#include "framebuf/screen.h"
#include "geom/box.h"
#include "geom/point.h"
#include "io/path.h"
#include "utils/rng.h"
#include "wuss/menu.h"
#include "wuss/task.h"
#include "wuss/window.h"

#include "../common/fireball.h"

#include "../apps.h"
#include "../common/taskapp.h"
#include "../common/common.h"

#define MINESWEEPING_CELL 22 /* pixels per cell; matches mine.png/flag.png */

/* board sizes offered on the "Grid size" menu; arrays are sized for the
 * largest so a resize just changes ms->rows/cols/mines and re-clears */
#define MINESWEEPING_MAX_ROWS 24
#define MINESWEEPING_MAX_COLS 24

typedef enum minesweeping_size
{
  minesweeping_SIZE_24X24,
  minesweeping_SIZE_24X12,
  minesweeping_SIZE_16X16,
  minesweeping_SIZE_16X12,
  minesweeping_SIZE_12X12,
  minesweeping_NSIZES
}
minesweeping_size_t;

/* mine densities offered on the "Difficulty" menu; each scales the chosen
 * grid size's classic mine count */
typedef enum minesweeping_difficulty
{
  minesweeping_DIFFICULTY_EASY,
  minesweeping_DIFFICULTY_NORMAL,
  minesweeping_DIFFICULTY_HARD,
  minesweeping_NDIFFICULTIES
}
minesweeping_difficulty_t;

typedef enum minesweeping_cell_state
{
  minesweeping_HIDDEN,
  minesweeping_REVEALED,
  minesweeping_FLAGGED
}
minesweeping_cell_state_t;

/* minesweeping_task::game bits; flags counts flagged cells */
enum
{
  minesweeping_GAME_PLACED   = 1u << 0, /* mines placed yet? */
  minesweeping_GAME_DEAD     = 1u << 1, /* a mine was revealed */
  minesweeping_GAME_WON      = 1u << 2,
  minesweeping_GAME_NEW_BEST = 1u << 3  /* this win beat best[][] */
};

/* classic minesweeper: SELECT reveals a cell (flood-filling neighbouring
 * zeros), ADJUST toggles a flag. SELECT on a revealed number whose flags
 * match it reveals the rest of its neighbours ("chording"). Mines are
 * placed on the first reveal so the opening click is never a mine. A win
 * that beats the session's fastest time at that size and difficulty says
 * so on its banner. A
 * MENU-button click pops a menu with "New game", a "Grid size" submenu
 * that resets the board at a new size and a "Difficulty" submenu that
 * resets it with more or fewer mines; "Give up" ends a game in progress
 * and shows every mine. With the input focus, the arrow keys move a cursor
 * cell, Return reveals it, Space toggles its flag and N starts a new
 * game. Hitting a mine sets off a particle explosion at the clicked cell. */
typedef struct minesweeping_task
{
  taskapp_instance_t       base;
  wuss_menu_item_t         size_items[minesweeping_NSIZES];
  wuss_menu_t              size_menu;
  wuss_menu_item_t         difficulty_items[minesweeping_NDIFFICULTIES];
  wuss_menu_t              difficulty_menu;
  wuss_menu_item_t         menu_items[4]; /* per-instance: a shared static
                                            * would leak one instance's
                                            * .window pointer into another's
                                            * menu */
  bmfont_t                *font; /* borrowed; draws the neighbour counts */
  bmfont_t                *hud_font; /* owned; draws the mines/timer HUD */
  int                      hud_font_h; /* hud_font's glyph cell height */
  int                      hud_field_w; /* pixel width of a "999" field in
                                         * hud_font */
  const bitmap_t          *mine_bm; /* private pool "mine"; drawn on a revealed
                                     * mine cell */
  const bitmap_t          *flag_bm; /* private pool "flag"; drawn on a flagged
                                     * cell */
  minesweeping_size_t       size;
  minesweeping_difficulty_t difficulty;
  int                      rows, cols, mines;
  bool                     mine[MINESWEEPING_MAX_ROWS][MINESWEEPING_MAX_COLS];
  minesweeping_cell_state_t state[MINESWEEPING_MAX_ROWS][MINESWEEPING_MAX_COLS];
  unsigned int             game;    /* minesweeping_GAME_* */
  int                      best[minesweeping_NSIZES][minesweeping_NDIFFICULTIES];
                                     /* fastest win in seconds + 1, per
                                      * size and difficulty; 0 = none yet */
  int                      flags;   /* flagged cell count, for the counter */
  time_t                   start_time; /* set on first reveal */
  int                      elapsed; /* seconds, frozen on dead/won */
  int                      cur_r, cur_c; /* keyboard cursor cell */
  rng_t                    rng;     /* mine placement */
  struct
  {
    colour_t number[9];     /* [1..8] neighbour-count colours; [0] unused */
    colour_t cell_revealed;
    colour_t cell_hidden;
    colour_t cell_border;
    colour_t mines_fg;      /* mines-remaining counter */
    colour_t timer_fg;      /* elapsed-seconds timer */
    colour_t hud_bg;
    colour_t fill;          /* HUD strip and board frame */
    colour_t dead_bg;       /* banner background on death */
    colour_t won_bg;        /* banner background on win */
    colour_t banner_fg;
    colour_t cursor;        /* keyboard cursor outline */
    colour_t bevel_light;   /* board indent, bottom/right */
    colour_t bevel_dark;    /* board indent, top/left */
  }                          colours;

  fireball_t               boom; /* death explosion over the board */
}
minesweeping_task_t;

/* one gutter width all round: around the board, above the HUD and between the
 * HUD and the board */
#define MS_BORDER (MINESWEEPING_CELL / 2)

#define MS_BOOM_PARTICLES (MAX_PARTICLES / 2) /* particles per detonation */

/* the HUD strip's height and the mines/timer fields' width are sized off the
 * HUD font's own metrics (DPT-Digits/20 Bold), not MINESWEEPING_CELL -- that
 * only sizes the board grid. hud_field_w is the width of "999", measured (not
 * guessed) at font-load time: see minesweeping_init. The strip includes the
 * gutter above the digits. */
#define MS_HUD_H(ms) (MS_BORDER + (ms)->hud_font_h)

/* board geometry depends on the current grid size, so these are functions
 * rather than macros; MS_GRID_W/H, MS_WIDTH/HEIGHT below are their obvious
 * shorthand */
#define MS_GRID_W(ms) ((ms)->cols * MINESWEEPING_CELL)
#define MS_GRID_H(ms) ((ms)->rows * MINESWEEPING_CELL)
#define MS_WIDTH(ms)  (MAX(MS_GRID_W(ms) + 2 * MS_BORDER, \
                           2 * MS_BORDER + 2 * (ms)->hud_field_w))
#define MS_HEIGHT(ms) (MS_GRID_H(ms) + 2 * MS_BORDER + MS_HUD_H(ms))

/* the timer's field, window-local content coords: right-aligned in the HUD
 * strip, mirroring minesweeping_draw_hud's placement */
#define MS_TIMER_X0(ms) (MS_WIDTH(ms) - MS_BORDER - (ms)->hud_field_w)
#define MS_TIMER_BOX(ms) \
  ((box_t) { MS_TIMER_X0(ms), 0, MS_WIDTH(ms) - MS_BORDER, MS_HUD_H(ms) })

/* the mines-remaining field, window-local content coords: left-aligned in
 * the HUD strip, mirroring minesweeping_draw_hud's placement */
#define MS_MINES_BOX(ms) \
  ((box_t) { MS_BORDER, 0, MS_BORDER + (ms)->hud_field_w, MS_HUD_H(ms) })

/* window-local pixel box of the cell range [r0,r1) x [c0,c1); mirrors
 * minesweeping_draw_cell's own x,y placement */
#define MS_CELLS_BOX(ms, r0, c0, r1, c1) \
  ((box_t) { MS_BORDER + (c0) * MINESWEEPING_CELL, \
            MS_HUD_H(ms) + MS_BORDER + (r0) * MINESWEEPING_CELL, \
            MS_BORDER + (c1) * MINESWEEPING_CELL, \
            MS_HUD_H(ms) + MS_BORDER + (r1) * MINESWEEPING_CELL })

/* rows, cols, mines offered by the "Grid size" submenu, indexed by
 * minesweeping_size_t; mine counts follow the classic ~14% density */
static const struct { int rows, cols, mines; }
g_minesweeping_sizes[minesweeping_NSIZES] =
{
  { 24, 24, 99 },
  { 12, 24, 50 },
  { 16, 16, 40 },
  { 12, 16, 30 },
  { 12, 12, 20 }
};

static const char *const g_minesweeping_size_names[minesweeping_NSIZES] =
{
  "24x24", "24x12", "16x16", "16x12", "12x12"
};

/* "Difficulty" submenu rows, indexed by minesweeping_difficulty_t: each
 * scales g_minesweeping_sizes' mine count by percent. Normal is the classic
 * count; Hard tops out near 22% density, well short of the board filling up
 * around the safe 3x3 opening. */
static const struct { const char *name; int percent; }
g_minesweeping_difficulties[minesweeping_NDIFFICULTIES] =
{
  { "Easy",    70 },
  { "Normal", 100 },
  { "Hard",   130 }
};

/* MENU click over the board pops this menu; the item tables and wuss_menu_t
 * values live per-instance in minesweeping_task_t, not as file-scope
 * statics, so that two instances don't fight over one shared tick mark on the
 * Grid size or Difficulty submenus */
enum
{
  MINESWEEPING_MENU_NEW_GAME,
  MINESWEEPING_MENU_GIVE_UP,
  MINESWEEPING_MENU_SIZE,
  MINESWEEPING_MENU_DIFFICULTY
};

/* cache all constant palette entries; call once at create and again whenever
 * wuss_EVENT_PALETTE fires, in case colour_to_pixel results have changed */
static void minesweeping_prepare_colours(minesweeping_task_t *ms)
{
  wuss_config_t   config;
  const colour_t *palette;

  wuss_get_config(ms->base.wuss, &config);
  palette = wuss_get_palette(ms->base.wuss, NULL);

  ms->colours.number[1]     = colour_rgb(0x00, 0x00, 0xFF);
  ms->colours.number[2]     = colour_rgb(0x00, 0x80, 0x00);
  ms->colours.number[3]     = colour_rgb(0xFF, 0x00, 0x00);
  ms->colours.number[4]     = colour_rgb(0x00, 0x00, 0x80);
  ms->colours.number[5]     = colour_rgb(0x80, 0x00, 0x00);
  ms->colours.number[6]     = colour_rgb(0x00, 0x80, 0x80);
  ms->colours.number[7]     = colour_rgb(0x00, 0x00, 0x00);
  ms->colours.number[8]     = colour_rgb(0x80, 0x80, 0x80);
  ms->colours.cell_revealed = colour_rgb(0xE0, 0xE0, 0xE0);
  ms->colours.cell_hidden   = colour_rgb(0xC0, 0xC0, 0xC0);
  ms->colours.cell_border   = colour_rgb(0x80, 0x80, 0x80);
  ms->colours.mines_fg      = colour_rgb(0xFF, 0x00, 0x00);
  ms->colours.timer_fg      = colour_rgb(0xFF, 0xFF, 0x00);
  ms->colours.hud_bg        = colour_rgba(0x00, 0x00, 0x00, 0x00);
  ms->colours.fill          = colour_rgb(0x80, 0x80, 0x80);
  ms->colours.dead_bg       = colour_rgb(0x80, 0x00, 0x00);
  ms->colours.won_bg        = colour_rgb(0x00, 0x60, 0x00);
  ms->colours.banner_fg     = colour_rgb(0xFF, 0xFF, 0xFF);
  ms->colours.cursor        = colour_rgb(0xFF, 0x80, 0x00);
  ms->colours.bevel_light   = palette[config.bevel.light];
  ms->colours.bevel_dark    = palette[config.bevel.dark];
}

/* ----------------------------------------------------------------------- */

/* ----------------------------------------------------------------------- */

static bool minesweeping_in_bounds(minesweeping_task_t *ms, int r, int c)
{
  return r >= 0 && r < ms->rows && c >= 0 && c < ms->cols;
}

static int minesweeping_count_neighbours(minesweeping_task_t *ms,
                                         int                  r,
                                         int                  c)
{
  int dr, dc, n;

  n = 0;
  for (dr = -1; dr <= 1; dr++)
    for (dc = -1; dc <= 1; dc++)
      if ((dr || dc) &&
          minesweeping_in_bounds(ms, r + dr, c + dc) &&
          ms->mine[r + dr][c + dc])
        n++;

  return n;
}

/* mines are placed on the first reveal, excluding (safe_r,safe_c) and its
 * neighbours, so the opening click always lands on a clear patch; the four
 * board corners never hold a mine */
static void minesweeping_place_mines(minesweeping_task_t *ms,
                                     int                  safe_r,
                                     int                  safe_c)
{
  int placed, r, c;

  placed = 0;
  while (placed < ms->mines)
  {
    r = rng_range(&ms->rng, ms->rows);
    c = rng_range(&ms->rng, ms->cols);
    if (ms->mine[r][c] ||
        ((r == 0 || r == ms->rows - 1) && (c == 0 || c == ms->cols - 1)) ||
        (abs(r - safe_r) <= 1 && abs(c - safe_c) <= 1))
      continue;
    ms->mine[r][c] = true;
    placed++;
  }

  ms->game |= minesweeping_GAME_PLACED;
}

/* inclusive-exclusive board-cell range [r0,r1) x [c0,c1) touched by a flood
 * reveal, accumulated by minesweeping_reveal so the caller can invalidate
 * just that area instead of the whole board */
typedef struct { int r0, c0, r1, c1; } minesweeping_cellbox_t;

/* reveals (r,c) and, if it has no adjacent mines, floods outward to its
 * neighbours; recursion depth is bounded by the (small, fixed) board size */
static void minesweeping_reveal(minesweeping_task_t    *ms,
                                int                     r,
                                int                     c,
                                minesweeping_cellbox_t *touched)
{
  int dr, dc;

  if (r < touched->r0) touched->r0 = r;
  if (c < touched->c0) touched->c0 = c;
  if (r + 1 > touched->r1) touched->r1 = r + 1;
  if (c + 1 > touched->c1) touched->c1 = c + 1;

  if (!minesweeping_in_bounds(ms, r, c) || ms->state[r][c] != minesweeping_HIDDEN)
    return;

  ms->state[r][c] = minesweeping_REVEALED;

  if (ms->mine[r][c])
  {
    ms->game |= minesweeping_GAME_DEAD;
    return;
  }

  if (minesweeping_count_neighbours(ms, r, c) == 0)
    for (dr = -1; dr <= 1; dr++)
      for (dc = -1; dc <= 1; dc++)
        if (dr || dc)
          minesweeping_reveal(ms, r + dr, c + dc, touched);
}

/* "chording": on a revealed number whose flagged neighbours match it,
 * reveals every other hidden neighbour; a misplaced flag means a mine goes
 * off, as in the classic game */
static void minesweeping_chord(minesweeping_task_t    *ms,
                               int                     r,
                               int                     c,
                               minesweeping_cellbox_t *touched)
{
  int flags;
  int dr, dc;

  flags = 0;
  for (dr = -1; dr <= 1; dr++)
    for (dc = -1; dc <= 1; dc++)
      if (minesweeping_in_bounds(ms, r + dr, c + dc) &&
          ms->state[r + dr][c + dc] == minesweeping_FLAGGED)
        flags++;

  if (flags == 0 || flags != minesweeping_count_neighbours(ms, r, c))
    return;

  for (dr = -1; dr <= 1; dr++)
    for (dc = -1; dc <= 1; dc++)
      if (dr || dc)
        minesweeping_reveal(ms, r + dr, c + dc, touched);
}

/* on a win, keeps the fastest time for the current size and difficulty;
 * minesweeping_GAME_NEW_BEST says whether this game set it. Session only:
 * not saved. */
static void minesweeping_record_time(minesweeping_task_t *ms)
{
  int *best;

  best = &ms->best[ms->size][ms->difficulty];
  if (*best == 0 || ms->elapsed + 1 < *best)
  {
    ms->game |= minesweeping_GAME_NEW_BEST;
    *best     = ms->elapsed + 1;
  }
}

/* on death, reveal every mine so the player sees where they all were */
static void minesweeping_reveal_all_mines(minesweeping_task_t *ms)
{
  int r, c;

  for (r = 0; r < ms->rows; r++)
    for (c = 0; c < ms->cols; c++)
      if (ms->mine[r][c])
        ms->state[r][c] = minesweeping_REVEALED;
}

static bool minesweeping_check_won(minesweeping_task_t *ms)
{
  int r, c;

  for (r = 0; r < ms->rows; r++)
    for (c = 0; c < ms->cols; c++)
      if (!ms->mine[r][c] && ms->state[r][c] != minesweeping_REVEALED)
        return false;

  return true;
}

static void minesweeping_reset(minesweeping_task_t *ms)
{
  ms->game    = 0;
  ms->flags   = 0;
  ms->elapsed = 0;
  memset(ms->mine,  0, sizeof(ms->mine));
  memset(ms->state, 0, sizeof(ms->state)); /* minesweeping_HIDDEN == 0 */
  fireball_reset(&ms->boom);
}

/* applies a grid size (rows/cols) and its mine count, scaled by the current
 * difficulty, and clears the board; does not touch the window, so it is also
 * used at creation before the window exists -- the wuss_EVENT_MENU_SELECT
 * handler resizes the window itself afterwards */
static void minesweeping_set_size(minesweeping_task_t *ms,
                                  minesweeping_size_t  size)
{
  ms->size  = size;
  ms->rows  = g_minesweeping_sizes[size].rows;
  ms->cols  = g_minesweeping_sizes[size].cols;
  ms->mines = g_minesweeping_sizes[size].mines *
              g_minesweeping_difficulties[ms->difficulty].percent / 100;
  ms->cur_r = MIN(ms->cur_r, ms->rows - 1);
  ms->cur_c = MIN(ms->cur_c, ms->cols - 1);
  minesweeping_reset(ms);
}

/* mines placed and the game not yet lost or won */
static bool minesweeping_in_play(const minesweeping_task_t *ms)
{
  return (ms->game & (minesweeping_GAME_PLACED | minesweeping_GAME_DEAD |
                      minesweeping_GAME_WON)) == minesweeping_GAME_PLACED;
}

/* seconds since the first reveal, frozen once the game has ended */
static void minesweeping_tick_clock(minesweeping_task_t *ms)
{
  if (!minesweeping_in_play(ms))
    return;
  ms->elapsed = (int) difftime(time(NULL), ms->start_time);
  ms->elapsed = MIN(ms->elapsed, 999); /* keep the HUD's 3 digits in range */
}

/* ----------------------------------------------------------------------- */

static result_t minesweeping_init(minesweeping_task_t *task)
{
  result_t     rc;
  wuss_t      *wuss;
  wuss_task_t *delegate;
  const char  *resources, *filename;

  wuss     = task->base.wuss;
  delegate = task->base.delegate;

  rng_seed(&task->rng, (uint32_t) rand());
  task->font = wuss_get_font_n(wuss, wuss_FONT_SLOT_BOLD);
  task->difficulty = minesweeping_DIFFICULTY_NORMAL;
  fireball_init(&task->boom);
  minesweeping_set_size(task, minesweeping_SIZE_12X12);
  minesweeping_prepare_colours(task);

  resources = wuss_get_resources(wuss);
  filename  = pathf("%s/resources/bmfonts/DPT-Digits/20/Bold.png", resources);
  rc = bmfontcache_acquire(wuss_get_font_cache(wuss), filename,
                           &task->hud_font);
  if (rc != result_OK)
    return rc;

  {
    bmfont_width_t field_width;

    bmfont_get_info(task->hud_font, NULL, &task->hud_font_h, NULL, NULL);
    bmfont_measure(task->hud_font, "999", 3, NULL, INT_MAX, NULL,
                   &field_width);
    task->hud_field_w = (int) field_width;
  }

  /* mine and flag live in the task's private pool, not the shared one */
  rc = wuss_task_iconpool_load_resource(delegate, resources);
  if (rc != result_OK)
    return rc;

  task->mine_bm = wuss_task_iconpool_find(delegate, "mine");
  task->flag_bm = wuss_task_iconpool_find(delegate, "flag");
  if (task->mine_bm == NULL || task->flag_bm == NULL)
    return result_NOT_FOUND;

  rc = task_window_create(delegate,
                          SIZE2D(MS_WIDTH(task),
                          MS_HEIGHT(task)),
                          "Minesweeping",
                          &task->base.window);
  if (rc != result_OK)
    return rc;

  {
    int i;

    for (i = 0; i < minesweeping_NSIZES; i++)
    {
      WUSS_MENU_ITEM(task->size_items, i, g_minesweeping_size_names[i],
                    wuss_MENU_ITEM_NONE);
    }
    WUSS_MENU_TITLE(task->size_menu, "Grid size", task->size_items,
                   NELEMS(task->size_items));

    for (i = 0; i < minesweeping_NDIFFICULTIES; i++)
    {
      WUSS_MENU_ITEM(task->difficulty_items, i,
                     g_minesweeping_difficulties[i].name, wuss_MENU_ITEM_NONE);
    }
    WUSS_MENU_TITLE(task->difficulty_menu, "Difficulty",
                   task->difficulty_items, NELEMS(task->difficulty_items));
  }

  WUSS_MENU_ITEM_SHORTCUT(task->menu_items, MINESWEEPING_MENU_NEW_GAME,
                          "New game", wuss_MENU_ITEM_NONE, "N");

  WUSS_MENU_ITEM(task->menu_items, MINESWEEPING_MENU_GIVE_UP,
                "Give up", wuss_MENU_ITEM_NONE);

  WUSS_MENU_ITEM_MENU(task->menu_items, MINESWEEPING_MENU_SIZE, "Grid size",
                      wuss_MENU_ITEM_DASHED, &task->size_menu);

  WUSS_MENU_ITEM_MENU(task->menu_items, MINESWEEPING_MENU_DIFFICULTY,
                      "Difficulty", wuss_MENU_ITEM_NONE,
                      &task->difficulty_menu);

  WUSS_MENU_TITLE(task->base.menu, "Minesweeping", task->menu_items,
                 NELEMS(task->menu_items));

  return result_OK;
}

static void minesweeping_draw_cell(minesweeping_task_t *ms,
                                   screen_t            *scr,
                                   int                  r,
                                   int                  c,
                                   int                  ox,
                                   int                  oy)
{
  minesweeping_cell_state_t state;
  int                       x, y, n;

  state = ms->state[r][c];
  x     = ox + c * MINESWEEPING_CELL;
  y     = oy + r * MINESWEEPING_CELL;

  screen_fill_rect(scr, x, y,
                   SIZE2D(MINESWEEPING_CELL, MINESWEEPING_CELL),
                   state == minesweeping_REVEALED ?
                     ms->colours.cell_revealed : ms->colours.cell_hidden);
  screen_draw_rect(scr, x, y,
                   SIZE2D(MINESWEEPING_CELL, MINESWEEPING_CELL),
                   ms->colours.cell_border);

  if (state == minesweeping_FLAGGED)
  {
    screen_copy_bitmap(scr, x, y, ms->flag_bm);
    return;
  }

  if (state != minesweeping_REVEALED)
    return;

  if (ms->mine[r][c])
  {
    screen_copy_bitmap(scr, x, y, ms->mine_bm);
    return;
  }

  n = minesweeping_count_neighbours(ms, r, c);
  if (n > 0)
  {
    char           buf[2];
    point_t        pos;
    bmfont_width_t width;
    int            fh, ascent;

    buf[0] = (char) ('0' + n);
    buf[1] = '\0';
    bmfont_measure(ms->font, buf, 1, NULL, INT_MAX, NULL, &width);
    bmfont_get_info(ms->font, NULL, &fh, &ascent, NULL);
    pos.x = x + (MINESWEEPING_CELL - width) / 2;
    pos.y = y + (MINESWEEPING_CELL - fh) / 2 + ascent;
    bmfont_draw(ms->font, scr, buf, 1, ms->colours.number[n],
               colour_rgba(0, 0, 0, 0), NULL, &pos, NULL);
  }
}

/* mines-remaining counter (left) and elapsed-seconds timer (right), drawn in
 * the HUD strip above the border */
static void minesweeping_draw_hud(minesweeping_task_t *ms,
                                  screen_t            *scr,
                                  const box_t         *bounds)
{
  char     buf[8];
  point_t  pos;
  colour_t bg;
  int      ascent;

  bg = ms->colours.hud_bg;
  bmfont_get_info(ms->hud_font, NULL, NULL, &ascent, NULL);

  snprintf(buf, sizeof(buf), "%03d", ms->mines - ms->flags);
  pos.x = bounds->x0 + MS_BORDER;
  pos.y = bounds->y0 + MS_BORDER + ascent;
  bmfont_draw(ms->hud_font, scr, buf, 3, ms->colours.mines_fg, bg, NULL, &pos,
              NULL);

  snprintf(buf, sizeof(buf), "%03d", ms->elapsed);
  pos.x = bounds->x0 + MS_TIMER_X0(ms);
  bmfont_draw(ms->hud_font, scr, buf, 3, ms->colours.timer_fg, bg, NULL, &pos,
              NULL);
}

/* draws a banner strip across the middle of the grid, no wider than it;
 * bmfont has no alpha blend here so the strip is drawn solid first */
static void minesweeping_draw_banner(minesweeping_task_t *ms,
                                     screen_t            *scr,
                                     const box_t         *bounds,
                                     const char          *text,
                                     colour_t             bg,
                                     colour_t             fg)
{
  bmfont_width_t width;
  point_t        pos;
  int            len, fh, ascent, strip_y;

  len = (int) strlen(text);
  bmfont_measure(ms->font, text, len, NULL, INT_MAX, NULL, &width);
  bmfont_get_info(ms->font, NULL, &fh, &ascent, NULL);

  strip_y = bounds->y0 + MS_HUD_H(ms) + MS_BORDER +
           (MS_GRID_H(ms) - fh) / 2 - 2;
  screen_fill_rect(scr, bounds->x0 + MS_BORDER, strip_y,
                   SIZE2D(MS_GRID_W(ms), fh + 4), bg);

  pos.x = bounds->x0 + (MS_WIDTH(ms) - width) / 2;
  pos.y = strip_y + 2 + ascent;
  bmfont_draw(ms->font, scr, text, len, fg, colour_rgba(0, 0, 0, 0), NULL,
             &pos, NULL);
}

static result_t minesweeping_redraw(const wuss_event_t *event,
                                    void               *task_data)
{
  minesweeping_task_t *ms;
  screen_t            *scr;
  box_t                origin;
  const box_t         *bounds;
  const box_t         *clip;
  int                  board_y0;
  int                  r0, c0, r1, c1;
  int                  r, c;
  bool                 dead;
  const char          *banner;

  ms  = task_data;
  scr = event->data.redraw.scr;

  /* everything below lays out from bounds' top-left, so shift it back by the
   * scroll offset: its x0,y0 are then the document origin, screen space */
  origin     = *event->data.redraw.bounds;
  origin.x0 -= event->data.redraw.scroll.x;
  origin.y0 -= event->data.redraw.scroll.y;
  bounds     = &origin;
  clip       = event->data.redraw.content;

  /* the HUD strip and the board below are repainted independently, each only
   * when the dirty region actually reaches it -- a flag toggle invalidates
   * one cell plus the mine counter, a timer tick just the timer field, so
   * either half alone is the common case and this keeps both cheap */
  board_y0 = bounds->y0 + MS_HUD_H(ms);

  minesweeping_tick_clock(ms);

  if (clip->y0 < board_y0)
  {
    /* the window owns every pixel (wuss_NO_BACKGROUND), so the HUD strip's
     * own backdrop is painted here before the counters go on top */
    screen_fill_rect(scr, bounds->x0, bounds->y0,
                     SIZE2D(MS_WIDTH(ms), MS_HUD_H(ms)),
                     ms->colours.fill);
    minesweeping_draw_hud(ms, scr, bounds);
  }

  if (clip->y1 <= board_y0)
    return result_OK;

  /* one-cell frame right round the grid; drawn under the cells, so only the
   * margin strip actually needs filling -- but that strip is thin and
   * irregular to clip precisely, and it changes only on a resize/new game,
   * which already invalidates the whole window, so no clipping is worth
   * doing here */
  screen_fill_rect(scr, bounds->x0, board_y0,
                   SIZE2D(MS_WIDTH(ms), MS_HEIGHT(ms) - MS_HUD_H(ms)),
                   ms->colours.fill);

  /* sunken 2px indent just outside the grid, in the gutter */
  {
    box_t indent;

    indent.x0 = bounds->x0 + MS_BORDER - 2;
    indent.y0 = board_y0 + MS_BORDER - 2;
    indent.x1 = bounds->x0 + MS_BORDER + MS_GRID_W(ms) + 2;
    indent.y1 = board_y0 + MS_BORDER + MS_GRID_H(ms) + 2;
    screen_draw_bevel_edge(scr, &indent, ms->colours.bevel_dark,
                           ms->colours.bevel_light);
  }

  /* only the cells overlapping the dirty rect need redrawing */
  r0 = MAX(0, (clip->y0 - board_y0 - MS_BORDER) / MINESWEEPING_CELL);
  c0 = MAX(0, (clip->x0 - bounds->x0 - MS_BORDER) / MINESWEEPING_CELL);
  r1 = MIN(ms->rows, (clip->y1 - board_y0 - MS_BORDER + MINESWEEPING_CELL - 1) /
                     MINESWEEPING_CELL);
  c1 = MIN(ms->cols, (clip->x1 - bounds->x0 - MS_BORDER + MINESWEEPING_CELL - 1) /
                     MINESWEEPING_CELL);

  for (r = r0; r < r1; r++)
    for (c = c0; c < c1; c++)
      minesweeping_draw_cell(ms, scr, r, c, bounds->x0 + MS_BORDER,
                            bounds->y0 + MS_HUD_H(ms) + MS_BORDER);

  /* keyboard cursor: an inset outline, shown only while focused */
  if (wuss_get_focus(ms->base.wuss) == ms->base.window)
    screen_draw_rect(scr,
                     bounds->x0 + MS_BORDER + ms->cur_c * MINESWEEPING_CELL + 1,
                     board_y0 + MS_BORDER + ms->cur_r * MINESWEEPING_CELL + 1,
                     SIZE2D(MINESWEEPING_CELL - 2, MINESWEEPING_CELL - 2),
                     ms->colours.cursor);

  if (fireball_active(&ms->boom))
    fireball_render(&ms->boom, scr, bounds->x0, bounds->y0);

  dead   = (ms->game & minesweeping_GAME_DEAD) != 0;
  banner = dead                                    ? "BOOM! Click to retry" :
           (ms->game & minesweeping_GAME_NEW_BEST) ? "New best! Click to retry" :
           (ms->game & minesweeping_GAME_WON)      ? "You win! Click to retry" :
           NULL;
  if (banner != NULL)
    minesweeping_draw_banner(ms, scr, bounds, banner,
                            dead ? ms->colours.dead_bg : ms->colours.won_bg,
                            ms->colours.banner_fg);

  return result_OK;
}

/* SELECT reveals cell (r,c), ADJUST toggles its flag; either restarts a
 * finished game wherever it lands. (r,c) may be off the board. */
static result_t minesweeping_act(minesweeping_task_t *ms,
                                 int                  r,
                                 int                  c,
                                 wuss_button_t        button)
{
  if (ms->game & (minesweeping_GAME_DEAD | minesweeping_GAME_WON))
  {
    /* any click on a finished board starts a fresh game */
    if (button & (wuss_BUTTON_SELECT | wuss_BUTTON_ADJUST))
    {
      minesweeping_reset(ms);
      wuss_window_invalidate_visible(ms->base.window);
    }
    return result_OK;
  }

  if (!minesweeping_in_bounds(ms, r, c))
    return result_OK;

  if (button & wuss_BUTTON_SELECT)
  {
    minesweeping_cellbox_t touched;
    box_t                  local;

    if (ms->state[r][c] == minesweeping_FLAGGED)
      return result_OK;

    if ((ms->game & minesweeping_GAME_PLACED) == 0)
    {
      minesweeping_place_mines(ms, r, c);
      ms->start_time = time(NULL);
    }

    touched.r0 = touched.r1 = r;
    touched.c0 = touched.c1 = c;
    if (ms->state[r][c] == minesweeping_REVEALED)
      minesweeping_chord(ms, r, c, &touched);
    else
      minesweeping_reveal(ms, r, c, &touched);

    if (ms->game & minesweeping_GAME_DEAD)
    {
      minesweeping_reveal_all_mines(ms);
      fireball_burst(&ms->boom,
                     MS_BORDER + c * MINESWEEPING_CELL + MINESWEEPING_CELL / 2,
                     MS_HUD_H(ms) + MS_BORDER + r * MINESWEEPING_CELL +
                     MINESWEEPING_CELL / 2,
                     MS_WIDTH(ms), MS_HEIGHT(ms), MS_BOOM_PARTICLES);
      wuss_window_invalidate_visible(ms->base.window); /* every mine, plus banner */
    }
    else
    {
      minesweeping_tick_clock(ms); /* before won freezes it */
      if (minesweeping_check_won(ms))
      {
        ms->game |= minesweeping_GAME_WON;
        minesweeping_record_time(ms);
        wuss_window_invalidate_visible(ms->base.window); /* banner covers the lot */
      }
      else
      {
        local = MS_CELLS_BOX(ms, touched.r0, touched.c0, touched.r1,
                             touched.c1);
        wuss_window_invalidate(ms->base.window, &local);
      }
    }
    minesweeping_tick_clock(ms);
  }
  else if (button & wuss_BUTTON_ADJUST)
  {
    box_t local = MS_CELLS_BOX(ms, r, c, r + 1, c + 1);

    if (ms->state[r][c] == minesweeping_HIDDEN)
    {
      ms->state[r][c] = minesweeping_FLAGGED;
      ms->flags++;
    }
    else if (ms->state[r][c] == minesweeping_FLAGGED)
    {
      ms->state[r][c] = minesweeping_HIDDEN;
      ms->flags--;
    }
    else
    {
      return result_OK;
    }

    /* the flag count in the HUD changed too */
    {
      box_t mines_box = MS_MINES_BOX(ms);

      wuss_window_invalidate(ms->base.window, &mines_box);
    }
    wuss_window_invalidate(ms->base.window, &local);
  }

  return result_OK;
}

static void minesweeping_invalidate_cursor(minesweeping_task_t *ms)
{
  box_t local;

  local = MS_CELLS_BOX(ms, ms->cur_r, ms->cur_c, ms->cur_r + 1, ms->cur_c + 1);
  wuss_window_invalidate(ms->base.window, &local);
}

/* Set every tick and shade from the game's state, for the next open and in
 * place on any level now open, as an ADJUST pick leaves the menu open. Give
 * up only makes sense while a game is in progress. */
static void minesweeping_menu_update(minesweeping_task_t *ms)
{
  wuss_menu_handle_t h;
  bool               disabled;

  h        = ms->base.menu_handle;
  disabled = !minesweeping_in_play(ms);
  wuss_menu_disable_item_live(h, &ms->base.menu, MINESWEEPING_MENU_GIVE_UP,
                              disabled);
  wuss_menu_tick_exclusive_live(h, &ms->size_menu, ms->size);
  wuss_menu_tick_exclusive_live(h, &ms->difficulty_menu, ms->difficulty);
}

/* Act on (r,c) from a key: a menu can be open, unlike for a click, so keep
 * its Give up shading right as the game starts or ends. */
static result_t minesweeping_key_act(minesweeping_task_t *ms,
                                     int                  r,
                                     int                  c,
                                     wuss_button_t        button)
{
  result_t rc;

  rc = minesweeping_act(ms, r, c, button);
  minesweeping_menu_update(ms);

  return rc;
}

/* arrows move the cursor (clamped at the edges), Return acts as SELECT and
 * Space as ADJUST on the cursor cell; everything else is passed back
 * unclaimed */
static result_t minesweeping_key(minesweeping_task_t *ms, int code)
{
  int r, c;

  r = ms->cur_r;
  c = ms->cur_c;

  switch (code)
  {
  case wuss_KEY_UP:    r--; break;
  case wuss_KEY_DOWN:  r++; break;
  case wuss_KEY_LEFT:  c--; break;
  case wuss_KEY_RIGHT: c++; break;
  case 13:             return minesweeping_key_act(ms, r, c, wuss_BUTTON_SELECT);
  case ' ':            return minesweeping_key_act(ms, r, c, wuss_BUTTON_ADJUST);
  default:             return result_WUSS_KEY_UNCLAIMED;
  }

  r = CLAMP(r, 0, ms->rows - 1);
  c = CLAMP(c, 0, ms->cols - 1);
  if (r == ms->cur_r && c == ms->cur_c)
    return result_OK;

  minesweeping_invalidate_cursor(ms);
  ms->cur_r = r;
  ms->cur_c = c;
  minesweeping_invalidate_cursor(ms);

  return result_OK;
}

static result_t minesweeping_mouse(minesweeping_task_t *ms,
                                   point_t              point,
                                   wuss_button_t        button)
{
  int r, c;

  if (button & wuss_BUTTON_MENU)
  {
    minesweeping_menu_update(ms);

    return wuss_menu_open_at_pointer(ms->base.delegate, &ms->base.menu,
                                     &ms->base.menu_handle);
  }

  c = (point.x - MS_BORDER) / MINESWEEPING_CELL;
  r = (point.y - MS_HUD_H(ms) - MS_BORDER) / MINESWEEPING_CELL;
  if (point.x < MS_BORDER || point.y < MS_HUD_H(ms) + MS_BORDER)
    r = c = -1; /* in the frame or HUD: division truncates towards zero */

  return minesweeping_act(ms, r, c, button);
}

static result_t minesweeping_handle(wuss_window_t      *window,
                                    const wuss_event_t *event,
                                    void               *task_data)
{
  minesweeping_task_t *ms;

  NOT_USED(window);

  ms = task_data;

  switch (event->kind)
  {
  case wuss_EVENT_REDRAW:
    return minesweeping_redraw(event, task_data);

  case wuss_EVENT_MOUSE:
    if (event->data.mouse.action != wuss_MOUSE_DOWN)
      return result_OK;
    return minesweeping_mouse(ms, event->data.mouse.point,
                             event->data.mouse.button);

  case wuss_EVENT_KEY:
  {
    result_t rc;

    if (!task_key_is_plain(ms->base.delegate, &ms->base.menu, event, &rc))
      return rc;

    return minesweeping_key(ms, event->data.key.code);
  }

  case wuss_EVENT_GAIN_FOCUS:
  case wuss_EVENT_LOSE_FOCUS:
    minesweeping_invalidate_cursor(ms); /* show or hide the cursor */
    return result_OK;

  case wuss_EVENT_IDLE:
    /* the shared proginfo singleton is a second window on this same
     * (autoclose) delegate while its dialogue is open, so closing the board
     * window alone doesn't necessarily empty task->windows immediately --
     * guard against the dangling window in the meantime */
    if (ms->base.window == NULL)
      return result_OK;
    if (fireball_active(&ms->boom))
    {
      fireball_step(&ms->boom);
      wuss_window_invalidate_visible(ms->base.window);
    }
    if (minesweeping_in_play(ms))
    {
      int was;

      was = ms->elapsed;
      minesweeping_tick_clock(ms);
      if (ms->elapsed != was)
      {
        box_t timer = MS_TIMER_BOX(ms);

        wuss_window_invalidate(ms->base.window, &timer);
      }
    }
    return result_OK;

  case wuss_EVENT_MENU_SELECT:
    if (event->data.menu_select.menu == &ms->size_menu)
    {
      minesweeping_set_size(ms, (minesweeping_size_t)
                           event->data.menu_select.index);
    }
    else if (event->data.menu_select.menu == &ms->difficulty_menu)
    {
      ms->difficulty = (minesweeping_difficulty_t)
                       event->data.menu_select.index;
      minesweeping_set_size(ms, ms->size); /* re-derive the mine count */
    }
    else if (event->data.menu_select.index == MINESWEEPING_MENU_GIVE_UP)
    {
      /* lose on the spot: freeze the clock, then show every mine */
      if (!minesweeping_in_play(ms))
        return result_OK;

      minesweeping_tick_clock(ms);
      ms->game |= minesweeping_GAME_DEAD;
      minesweeping_reveal_all_mines(ms);
      minesweeping_menu_update(ms);
      wuss_window_invalidate_visible(ms->base.window);
      return result_OK;
    }
    else if (event->data.menu_select.index == MINESWEEPING_MENU_NEW_GAME)
    {
      minesweeping_reset(ms);
    }
    else
    {
      return result_OK; /* submenu rows act through their own picks */
    }

    {
      size2d_t sz = SIZE2D(MS_WIDTH(ms), MS_HEIGHT(ms));

      wuss_window_resize(ms->base.window, sz);
      wuss_window_set_doc(ms->base.window, sz);
    }
    minesweeping_menu_update(ms);
    wuss_window_invalidate_visible(ms->base.window);
    return result_OK;

  case wuss_EVENT_PALETTE:
    minesweeping_prepare_colours(ms);
    wuss_window_invalidate_visible(ms->base.window);
    return result_OK;

  case wuss_EVENT_QUIT:
    bmfontcache_release(wuss_get_font_cache(ms->base.wuss), ms->hud_font);
    return result_OK;

  default:
    return result_OK;
  }
}

result_t minesweeping_app_create(wuss_t *wuss)
{
  static const taskapp_desc_t desc =
  {
    .name          = "Minesweeping",
    .purpose       = "Classic minesweeper",
    .instance_size = sizeof(minesweeping_task_t),
    .init          = (taskapp_init_fn_t) minesweeping_init,
    .handle        = minesweeping_handle
  };

  return taskapp_install(wuss, &desc);
}

#endif /* WUSS_APP */
