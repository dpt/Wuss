/* wuss/tasks/flowing/flowing-sim.h -- Flowing's particle fluid */

#ifndef TASKS_FLOWING_SIM_H
#define TASKS_FLOWING_SIM_H

#include <stddef.h>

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
  float density;
  int   wall; /* never moves */
}
flowing_particle_t;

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
  flowing_cell_t     cells[FLOWING_ROWS][FLOWING_COLS];
}
flowing_sim_t;

/* Take len bytes of text as the starting layout and restart from it: '#' is
 * wall, a space or control character is empty and anything else is fluid. */
void flowing_sim_load(flowing_sim_t *sim, const char *text, size_t len);

/* Start again from the text last loaded. */
void flowing_sim_restart(flowing_sim_t *sim);

/* Advance by one step and bring cells up to date. */
void flowing_sim_step(flowing_sim_t *sim, const flowing_config_t *config);

/* The character that draws a cell, by its corners. */
char flowing_cell_glyph(const flowing_cell_t *cell);

/* The colour that draws a cell, by its density: levels of 0..5 for each of
 * red, green and blue. */
void flowing_cell_levels(const flowing_cell_t *cell, int levels[3]);

#endif /* TASKS_FLOWING_SIM_H */
