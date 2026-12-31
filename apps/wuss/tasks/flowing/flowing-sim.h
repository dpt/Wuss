/* wuss/tasks/flowing/flowing-sim.h -- Flowing's particle fluid */

#ifndef TASKS_FLOWING_SIM_H
#define TASKS_FLOWING_SIM_H

#include <stddef.h>

#include "base/result.h"

/* The visible grid, in characters. A character is one unit wide and two
 * units tall */
#define FLOWING_COLS 79
#define FLOWING_ROWS 24

/* Particles live on for this many units outside the grid, so that what has
 * splashed out can fall back in. Must be even */
#define FLOWING_MARGIN 32

/* The text kept: anything further right or down starts outside the margin */
#define FLOWING_TEXT_COLS (FLOWING_COLS + FLOWING_MARGIN)
#define FLOWING_TEXT_ROWS (FLOWING_ROWS + FLOWING_MARGIN / 2)

/* each character makes two particles, one above the other */
#define FLOWING_MAX_PARTICLES (FLOWING_TEXT_COLS * FLOWING_TEXT_ROWS * 2)

/* square bins, two units on a side, covering the grid and its margin */
#define FLOWING_BINS_W ((FLOWING_COLS + 1) / 2 + FLOWING_MARGIN)
#define FLOWING_BINS_H (FLOWING_ROWS + FLOWING_MARGIN)

/* the factors a user can change */
typedef struct flowing_config
{
  int gravity;   /* downward pull */
  int sideways;  /* rightward pull */
  int pressure;
  int viscosity;
}
flowing_config_t;

#define FLOWING_CONFIG_DEFAULT { 1, 0, 4, 8 }

typedef struct flowing_particle
{
  float x, y;
  float vx, vy;
  float fx, fy;
  float still;   /* the part of density that never changes: the particle itself
                  * and, for a wall, the walls around it */
  float density;
  float recip;   /* 1 / density */
  int   wall;    /* never moves */
}
flowing_particle_t;

/* two particles close enough to affect each other, not both wall */
typedef struct flowing_pair
{
  short p, q;   /* indices of the particles */
  float dx, dy; /* from q to p */
  float w;      /* from -1 when they coincide to 0 at the full range */
}
flowing_pair_t;

/* one character of the picture */
typedef struct flowing_cell
{
  int           density; /* summed over the particles touching the cell */
  unsigned char corners; /* which corners have particles: 8 top left, 4 top
                          * right, 2 bottom left, 1 bottom right */
}
flowing_cell_t;

typedef struct flowing_sim
{
  char               text[FLOWING_TEXT_ROWS][FLOWING_TEXT_COLS];
  int                nparticles;
  flowing_particle_t particles[FLOWING_MAX_PARTICLES];
  short              heads[FLOWING_BINS_H][FLOWING_BINS_W]; /* -1 if empty */
  short              nexts[FLOWING_MAX_PARTICLES];
  flowing_pair_t    *pairs;    /* found by the latest step */
  int                npairs;
  int                maxpairs; /* allocated */
  flowing_cell_t     cells[FLOWING_ROWS][FLOWING_COLS];
}
flowing_sim_t; /* zero it before the first load */

/* Take len bytes of text as the starting layout and restart from it: '#' is
 * wall, a space or control character is empty and anything else is fluid. */
void flowing_sim_load(flowing_sim_t *sim, const char *text, size_t len);

/* Start again from the text last loaded. */
void flowing_sim_restart(flowing_sim_t *sim);

/* Advance by one step and bring cells up to date. Returns result_OOM, with
 * nothing moved, if there is no room for the pairs. */
result_t flowing_sim_step(flowing_sim_t          *sim,
                          const flowing_config_t *config);

/* Free what the steps allocated, but not sim itself. */
void flowing_sim_discard(flowing_sim_t *sim);

/* The character that draws a cell, by its corners. */
char flowing_cell_glyph(const flowing_cell_t *cell);

/* The colour that draws a cell, by its density: levels of 0..5 for each of
 * red, green and blue. */
void flowing_cell_levels(const flowing_cell_t *cell, int levels[3]);

/* ----- the finer picture ----- */

/* The grid again, in samples: this many to a unit, both ways */
#define FLOWING_SAMPLES 4
#define FLOWING_FIELD_W (FLOWING_COLS * FLOWING_SAMPLES)
#define FLOWING_FIELD_H (FLOWING_ROWS * 2 * FLOWING_SAMPLES)

#define FLOWING_FIELD_ONE  256    /* at the centre of a lone particle */
#define FLOWING_FIELD_WALL 0xFFFF /* more than any fluid gives */

/* how much fluid is around each sample, or FLOWING_FIELD_WALL */
typedef unsigned short flowing_field_t[FLOWING_FIELD_H][FLOWING_FIELD_W];

/* Fill in field from the particles. It lines up with cells. */
void flowing_sim_sample(const flowing_sim_t *sim, flowing_field_t field);

#endif /* TASKS_FLOWING_SIM_H */
