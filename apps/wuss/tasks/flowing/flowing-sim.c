/* wuss/tasks/flowing/flowing-sim.c -- Flowing's particle fluid */

/* Smoothed-particle hydrodynamics, after Yusuke Endoh's "Most complex ASCII
 * fluid", winner of the 2012 IOCCC:
 * https://github.com/ioccc-src/winner/tree/master/2012/endoh1
 *
 * This is the same arithmetic as endoh1_color.alt.c, unpicked, with two
 * changes: bins find each particle's neighbours, where the original tries
 * every pair, and particles that stray far from the grid are dropped. */

#include <math.h>
#include <stdlib.h>
#include <string.h>

#ifdef FORTIFY
#include "fortify/fortify.h"
#endif

#include "base/utils.h"
#include "utils/array.h"

#include "flowing-sim.h"

#define FLOWING_TAB          8
#define FLOWING_WALL_DENSITY 9.0f
#define FLOWING_REST_DENSITY 3.0f  /* two particles this dense in total
                                    * neither push nor pull */
#define FLOWING_TIME_STEP    0.1f
#define FLOWING_MIN_PAIRS    4096  /* allocated at first; enough for a scene */

/* ----------------------------------------------------------------------- */

/* whether the text puts a wall particle at (x,y) */
static int flowing_is_wall(const flowing_sim_t *sim, int x, int y)
{
  return x >= 0 && x < FLOWING_TEXT_COLS &&
         y >= 0 && y < FLOWING_TEXT_ROWS * 2 &&
         sim->text[y / 2][x] == '#';
}

/* the density at the wall particle at (x,y) from it and the walls around it.
 * Walls sit on whole units, so only the nearest eight are in range */
static float flowing_wall_density(const flowing_sim_t *sim, int x, int y)
{
  float density;
  int   dx, dy;
  float w;

  density = FLOWING_WALL_DENSITY;
  for (dy = -1; dy <= 1; dy++)
    for (dx = -1; dx <= 1; dx++)
      if (flowing_is_wall(sim, x + dx, y + dy))
      {
        w        = sqrtf((float) (dx * dx + dy * dy)) * 0.5f - 1.0f;
        density += w * w;
      }

  return density;
}

static void flowing_add(flowing_sim_t *sim, int x, int y)
{
  flowing_particle_t *p;

  p = &sim->particles[sim->nparticles++];

  memset(p, 0, sizeof(*p));
  p->x     = (float) x;
  p->y     = (float) y;
  p->wall  = flowing_is_wall(sim, x, y);
  p->still = p->wall ? flowing_wall_density(sim, x, y) : 1.0f;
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
  int row, col;

  sim->nparticles = 0;

  for (row = 0; row < FLOWING_TEXT_ROWS; row++)
    for (col = 0; col < FLOWING_TEXT_COLS; col++)
    {
      if (sim->text[row][col] == ' ')
        continue;

      flowing_add(sim, col, row * 2);
      flowing_add(sim, col, row * 2 + 1);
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

/* list every two particles within two units of each other, once each. Two walls
 * are left out: their density is in still and they do not move */
static result_t flowing_find_pairs(flowing_sim_t *sim)
{
  int                       i, j;
  const flowing_particle_t *p, *q;
  int                       bx, by;
  int                       x, y;
  float                     dx, dy;
  float                     d2;
  flowing_pair_t           *pair;

  sim->npairs = 0;

  for (i = 0; i < sim->nparticles; i++)
  {
    p  = &sim->particles[i];
    bx = flowing_bin_x(p);
    by = flowing_bin_y(p);

    for (y = MAX(by - 1, 0); y <= MIN(by + 1, FLOWING_BINS_H - 1); y++)
      for (x = MAX(bx - 1, 0); x <= MIN(bx + 1, FLOWING_BINS_W - 1); x++)
        for (j = sim->heads[y][x]; j > i; j = sim->nexts[j])
        {
          q = &sim->particles[j];
          if (p->wall && q->wall)
            continue;

          dx = p->x - q->x;
          dy = p->y - q->y;
          d2 = dx * dx + dy * dy;
          if (d2 >= 4.0f)
            continue;

          if (sim->npairs == sim->maxpairs &&
              array_grow((void **) &sim->pairs, sizeof(*sim->pairs),
                         sim->npairs, &sim->maxpairs, 1, FLOWING_MIN_PAIRS))
            return result_OOM;

          pair     = &sim->pairs[sim->npairs++];
          pair->p  = (short) i;
          pair->q  = (short) j;
          pair->dx = dx;
          pair->dy = dy;
          pair->w  = sqrtf(d2) * 0.5f - 1.0f;
        }
  }

  return result_OK;
}

static void flowing_densities(flowing_sim_t *sim)
{
  int                   i;
  const flowing_pair_t *pair;
  float                 w2;

  for (i = 0; i < sim->nparticles; i++)
    sim->particles[i].density = sim->particles[i].still;

  for (i = 0; i < sim->npairs; i++)
  {
    pair = &sim->pairs[i];
    w2   = pair->w * pair->w;

    sim->particles[pair->p].density += w2;
    sim->particles[pair->q].density += w2;
  }

  for (i = 0; i < sim->nparticles; i++)
    sim->particles[i].recip = 1.0f / sim->particles[i].density;
}

static void flowing_forces(flowing_sim_t          *sim,
                           const flowing_config_t *config)
{
  float                 pressure, viscosity;
  int                   i;
  const flowing_pair_t *pair;
  flowing_particle_t   *p, *q;
  float                 push;
  float                 fx, fy;

  pressure  = (float) config->pressure;
  viscosity = (float) config->viscosity;

  for (i = 0; i < sim->nparticles; i++)
  {
    sim->particles[i].fx = (float) config->sideways;
    sim->particles[i].fy = (float) config->gravity;
  }

  for (i = 0; i < sim->npairs; i++)
  {
    pair = &sim->pairs[i];
    p    = &sim->particles[pair->p];
    q    = &sim->particles[pair->q];

    push = (FLOWING_REST_DENSITY - p->density - q->density) * pressure;
    fx   = pair->w * (pair->dx * push + (p->vx - q->vx) * viscosity);
    fy   = pair->w * (pair->dy * push + (p->vy - q->vy) * viscosity);

    p->fx += fx * p->recip;
    p->fy += fy * p->recip;
    q->fx -= fx * q->recip;
    q->fy -= fy * q->recip;
  }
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

result_t flowing_sim_step(flowing_sim_t *sim, const flowing_config_t *config)
{
  result_t rc;

  flowing_bin(sim);
  rc = flowing_find_pairs(sim);
  if (rc != result_OK)
    return rc;

  flowing_densities(sim);
  flowing_forces(sim, config);
  flowing_move(sim);
  flowing_plot(sim);

  return result_OK;
}

void flowing_sim_discard(flowing_sim_t *sim)
{
  free(sim->pairs);
  sim->pairs    = NULL;
  sim->npairs   = 0;
  sim->maxpairs = 0;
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

/* ----------------------------------------------------------------------- */

/* a particle's reach of two units, in samples. It gives nothing at the end */
#define FLOWING_REACH (2 * FLOWING_SAMPLES)

void flowing_sim_sample(const flowing_sim_t *sim, flowing_field_t field)
{
  int                       x, y;
  float                     w;
  int                       kernel[FLOWING_REACH][FLOWING_REACH];
  int                       i;
  const flowing_particle_t *p;
  int                       cx, cy;
  int                       value;

  /* the same falloff as the simulation's density. One quadrant */
  for (y = 0; y < FLOWING_REACH; y++)
    for (x = 0; x < FLOWING_REACH; x++)
    {
      w = 1.0f - sqrtf((float) (x * x + y * y)) / FLOWING_REACH;
      kernel[y][x] = (w > 0.0f) ? (int) (w * w * FLOWING_FIELD_ONE) : 0;
    }

  memset(field, 0, sizeof(flowing_field_t));

  for (i = 0; i < sim->nparticles; i++)
  {
    p = &sim->particles[i];

    /* a character's two particles are drawn over the cells to its right and
     * below, so the middle of a particle is off by this much */
    cx = (int) ((p->x + 1.0f) * FLOWING_SAMPLES);
    cy = (int) ((p->y + 1.5f) * FLOWING_SAMPLES);

    if (p->wall)
    {
      /* one unit square */
      for (y = MAX(cy - FLOWING_SAMPLES / 2, 0);
           y < MIN(cy + FLOWING_SAMPLES / 2, FLOWING_FIELD_H);
           y++)
        for (x = MAX(cx - FLOWING_SAMPLES / 2, 0);
             x < MIN(cx + FLOWING_SAMPLES / 2, FLOWING_FIELD_W);
             x++)
          field[y][x] = FLOWING_FIELD_WALL;
      continue;
    }

    for (y = MAX(cy - FLOWING_REACH + 1, 0);
         y < MIN(cy + FLOWING_REACH, FLOWING_FIELD_H);
         y++)
      for (x = MAX(cx - FLOWING_REACH + 1, 0);
           x < MIN(cx + FLOWING_REACH, FLOWING_FIELD_W);
           x++)
      {
        if (field[y][x] == FLOWING_FIELD_WALL)
          continue;

        value       = field[y][x] + kernel[abs(y - cy)][abs(x - cx)];
        field[y][x] = (unsigned short) MIN(value, FLOWING_FIELD_WALL - 1);
      }
  }
}
