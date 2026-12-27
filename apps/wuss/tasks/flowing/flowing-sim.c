/* wuss/tasks/flowing/flowing-sim.c -- Flowing's particle fluid */

/* Smoothed-particle hydrodynamics, after Yusuke Endoh's "Most complex ASCII
 * fluid", winner of the 2012 IOCCC:
 * https://github.com/ioccc-src/winner/tree/master/2012/endoh1
 *
 * This is the same arithmetic as endoh1_color.alt.c, unpicked, with two
 * changes: bins find each particle's neighbours, where the original tries
 * every pair, and particles that stray far from the grid are dropped. */

#include <math.h>
#include <string.h>

#ifdef FORTIFY
#include "fortify/fortify.h"
#endif

#include "base/utils.h"

#include "flowing-sim.h"

#define FLOWING_TAB          8
#define FLOWING_WALL_DENSITY 9.0f
#define FLOWING_REST_DENSITY 3.0f  /* two particles this dense in total
                                    * neither push nor pull */
#define FLOWING_TIME_STEP    0.1f

/* ----------------------------------------------------------------------- */

static void flowing_add(flowing_sim_t *sim, int x, int y, int wall)
{
  flowing_particle_t *p;

  p = &sim->particles[sim->nparticles++];

  memset(p, 0, sizeof(*p));
  p->x    = (float) x;
  p->y    = (float) y;
  p->wall = wall;
}

/* total up the particles over each cell. A particle marks the four cells that
 * meet at its top left corner */
static void flowing_plot(flowing_sim_t *sim)
{
  static const struct
  {
    int           dx, dy;
    unsigned char corner;
  }
  touches[] =
  {
    { 0, 0, 8 }, { 1, 0, 4 }, { 0, 1, 2 }, { 1, 1, 1 }
  };

  const flowing_particle_t *p;
  int                       i, j;
  int                       x, y;
  flowing_cell_t           *cell;

  memset(sim->cells, 0, sizeof(sim->cells));

  for (i = 0; i < sim->nparticles; i++)
  {
    p = &sim->particles[i];
    x = (int) p->x;
    y = (int) (p->y / 2.0f);
    if (x < 0 || x >= FLOWING_COLS || y < 0 || y >= FLOWING_ROWS - 1)
      continue;

    for (j = 0; j < (int) NELEMS(touches); j++)
    {
      if (x + touches[j].dx >= FLOWING_COLS)
        continue;

      cell           = &sim->cells[y + touches[j].dy][x + touches[j].dx];
      cell->corners |= touches[j].corner;
      cell->density += (int) p->density;
    }
  }
}

void flowing_sim_restart(flowing_sim_t *sim)
{
  int  row, col;
  char c;

  sim->nparticles = 0;

  for (row = 0; row < FLOWING_TEXT_ROWS; row++)
    for (col = 0; col < FLOWING_TEXT_COLS; col++)
    {
      c = sim->text[row][col];
      if (c == ' ')
        continue;

      flowing_add(sim, col, row * 2,     c == '#');
      flowing_add(sim, col, row * 2 + 1, c == '#');
    }

  flowing_plot(sim);
}

void flowing_sim_load(flowing_sim_t *sim, const char *text, size_t len)
{
  size_t i;
  int    row, col;

  memset(sim->text, ' ', sizeof(sim->text));

  row = 0;
  col = 0;
  for (i = 0; i < len && row < FLOWING_TEXT_ROWS; i++)
  {
    if (text[i] == '\n')
    {
      row++;
      col = 0;
    }
    else if (col >= FLOWING_TEXT_COLS)
    {
      continue;
    }
    else if (text[i] == '\t')
    {
      col += FLOWING_TAB - col % FLOWING_TAB;
    }
    else
    {
      if ((unsigned char) text[i] > ' ')
        sim->text[row][col] = text[i];
      col++;
    }
  }

  flowing_sim_restart(sim);
}

/* ----------------------------------------------------------------------- */

static int flowing_bin_x(const flowing_particle_t *p)
{
  return (int) ((p->x + FLOWING_MARGIN) / 2.0f);
}

static int flowing_bin_y(const flowing_particle_t *p)
{
  return (int) ((p->y + FLOWING_MARGIN) / 2.0f);
}

/* put every particle in its bin. A bin's list runs in descending order */
static void flowing_bin(flowing_sim_t *sim)
{
  int    i;
  short *head;

  memset(sim->heads, -1, sizeof(sim->heads));

  for (i = 0; i < sim->nparticles; i++)
  {
    head = &sim->heads[flowing_bin_y(&sim->particles[i])]
                      [flowing_bin_x(&sim->particles[i])];
    sim->nexts[i] = *head;
    *head         = (short) i;
  }
}

typedef void (flowing_pair_fn_t)(flowing_particle_t     *p,
                                 flowing_particle_t     *q,
                                 float                   dx,
                                 float                   dy,
                                 float                   w,
                                 const flowing_config_t *config);

/* call fn once for each two particles within two units of each other. w runs
 * from -1 when they coincide to 0 at the full range */
static void flowing_each_pair(flowing_sim_t          *sim,
                              const flowing_config_t *config,
                              flowing_pair_fn_t      *fn)
{
  int                 i, j;
  flowing_particle_t *p, *q;
  int                 bx, by;
  int                 x, y;
  float               dx, dy;
  float               d2;

  for (i = 0; i < sim->nparticles; i++)
  {
    p  = &sim->particles[i];
    bx = flowing_bin_x(p);
    by = flowing_bin_y(p);

    for (y = MAX(by - 1, 0); y <= MIN(by + 1, FLOWING_BINS_H - 1); y++)
      for (x = MAX(bx - 1, 0); x <= MIN(bx + 1, FLOWING_BINS_W - 1); x++)
        for (j = sim->heads[y][x]; j > i; j = sim->nexts[j])
        {
          q  = &sim->particles[j];
          dx = p->x - q->x;
          dy = p->y - q->y;
          d2 = dx * dx + dy * dy;
          if (d2 <= 4.0f)
            fn(p, q, dx, dy, sqrtf(d2) * 0.5f - 1.0f, config);
        }
  }
}

static void flowing_pair_density(flowing_particle_t     *p,
                                 flowing_particle_t     *q,
                                 float                   dx,
                                 float                   dy,
                                 float                   w,
                                 const flowing_config_t *config)
{
  NOT_USED(dx);
  NOT_USED(dy);
  NOT_USED(config);

  p->density += w * w;
  q->density += w * w;
}

static void flowing_pair_force(flowing_particle_t     *p,
                               flowing_particle_t     *q,
                               float                   dx,
                               float                   dy,
                               float                   w,
                               const flowing_config_t *config)
{
  float push;
  float fx, fy;

  push = (FLOWING_REST_DENSITY - p->density - q->density) * config->pressure;
  fx   = w * (dx * push + (p->vx - q->vx) * config->viscosity);
  fy   = w * (dy * push + (p->vy - q->vy) * config->viscosity);

  p->fx += fx / p->density;
  p->fy += fy / p->density;
  q->fx -= fx / q->density;
  q->fy -= fy / q->density;
}

/* move the fluid, dropping what leaves the margin */
static void flowing_move(flowing_sim_t *sim)
{
  int                 i;
  int                 n;
  flowing_particle_t *p;

  n = 0;
  for (i = 0; i < sim->nparticles; i++)
  {
    p = &sim->particles[i];

    if (!p->wall)
    {
      p->vx += p->fx * FLOWING_TIME_STEP;
      p->vy += p->fy * FLOWING_TIME_STEP;
      p->x  += p->vx;
      p->y  += p->vy;
    }

    /* written so that a NaN fails too */
    if (p->x >= -FLOWING_MARGIN && p->x < FLOWING_TEXT_COLS &&
        p->y >= -FLOWING_MARGIN && p->y < FLOWING_TEXT_ROWS * 2)
      sim->particles[n++] = *p;
  }

  sim->nparticles = n;
}

void flowing_sim_step(flowing_sim_t *sim, const flowing_config_t *config)
{
  int                 i;
  flowing_particle_t *p;

  for (i = 0; i < sim->nparticles; i++)
  {
    p          = &sim->particles[i];
    p->density = 1.0f + (p->wall ? FLOWING_WALL_DENSITY : 0.0f); /* itself */
    p->fx      = (float) config->sideways;
    p->fy      = (float) config->gravity;
  }

  flowing_bin(sim);
  flowing_each_pair(sim, NULL, flowing_pair_density);
  flowing_each_pair(sim, config, flowing_pair_force);
  flowing_move(sim);
  flowing_plot(sim);
}

/* ----------------------------------------------------------------------- */

char flowing_cell_glyph(const flowing_cell_t *cell)
{
  static const char glyphs[] = " '`-.|//,||\\_\\/#";

  return glyphs[cell->corners];
}

void flowing_cell_levels(const flowing_cell_t *cell, int levels[3])
{
  /* the original's (int) (tanh(9 - n / 2) * 3 + 3) for n = 17, 18 and 19: it
   * is 5 below that and 0 above */
  static const int edge[] = { 4, 3, 1 };

  int i;
  int n;

  /* each channel lights up around its own density: 60, 40, 20 */
  for (i = 0; i < 3; i++)
  {
    n         = cell->density - (60 - i * 20);
    n         = MAX(n, -n);
    levels[i] = (n < 17) ? 5 : (n < 20) ? edge[n - 17] : 0;
  }
}
