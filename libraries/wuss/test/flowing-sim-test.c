/* wuss/test/flowing-sim-test.c -- Flowing's fluid tests */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef FORTIFY
#include "fortify/fortify.h"
#endif

#include "base/result.h"
#include "base/utils.h"

#include "../../../apps/wuss/tasks/flowing/flowing-sim.h"

#include "wuss/test/all-tests.h"

/* ----------------------------------------------------------------------- */

#define CHECK(cond) \
  do \
  { \
    if (!(cond)) \
    { \
      printf("flowingsim: line %d: %s\n", __LINE__, #cond); \
      flowing_sim_discard(sim); \
      free(sim); \
      return result_TEST_FAILED; \
    } \
  } \
  while (0)

/* The picture endoh1_color.alt.c gives for this layout after ten steps. Its
 * terminal colours are 16 + 36r + 6g + b */
#define ROWS 5
#define COLS 14

static const char layout[] =
  "#            #\n"
  "#oooo        #\n"
  "#oooo        #\n"
  "##############\n";

static const char glyphs[ROWS][COLS + 1] =
{
  ",.    ,.,__.,_",
  "||    `'`\\#|`\\",
  "||       `-' |",
  "|\\___________/",
  "`-------------"
};

static const int colours[ROWS][COLS] =
{
  {  21,  21,  16,  16,  16,  16,  19,  19,  17,  19,  21,  20,  17,  27 },
  {  46,  46,  16,  16,  16,  16,  19,  19,  17,  20,  21,  21,  17,  82 },
  {  46,  46,  16,  16,  16,  16,  16,  16,  16,  17,  19,  17,  16,  46 },
  {  46, 196,  82,  46,  46,  46,  46,  46,  46,  46,  46,  46,  82, 196 },
  {  21,  82,  82,  46,  46,  46,  46,  46,  46,  46,  46,  46,  82,  82 }
};

result_t flowingsim_test(const char *resources)
{
  static const flowing_config_t normal = FLOWING_CONFIG_DEFAULT;
  static const flowing_config_t wild   = { 5, -5, 10, 20 };

  static flowing_field_t field;

  flowing_sim_t         *sim;
  int                    i;
  int                    row, col;
  int                    levels[3];

  NOT_USED(resources);

  sim = calloc(1, sizeof(*sim));
  if (sim == NULL)
    return result_OOM;

  /* two particles per character; tabs move on to the next multiple of 8 */
  flowing_sim_load(sim, "a\t#\r\n o", 7);
  CHECK(sim->nparticles == 6);
  CHECK(sim->particles[2].x == 8.0f && sim->particles[2].wall);
  CHECK(sim->particles[4].x == 1.0f && sim->particles[4].y == 2.0f);

  /* the same picture as the original */
  flowing_sim_load(sim, layout, strlen(layout));
  for (i = 0; i < 10; i++)
    CHECK(flowing_sim_step(sim, &normal) == result_OK);
  for (row = 0; row < ROWS; row++)
    for (col = 0; col < COLS; col++)
    {
      CHECK(flowing_cell_glyph(&sim->cells[row][col]) == glyphs[row][col]);
      flowing_cell_levels(&sim->cells[row][col], levels);
      CHECK(16 + 36 * levels[0] + 6 * levels[1] + levels[2] ==
            colours[row][col]);
    }

  /* with nothing under it, fluid falls out of the margin and is dropped */
  flowing_sim_load(sim, "o", 1);
  for (i = 0; i < 100; i++)
    CHECK(flowing_sim_step(sim, &normal) == result_OK);
  CHECK(sim->nparticles == 0);

  /* as much text as is kept, all fluid, at the fiercest settings */
  memset(sim->text, 'o', sizeof(sim->text));
  flowing_sim_restart(sim);
  CHECK(sim->nparticles == FLOWING_MAX_PARTICLES);
  for (i = 0; i < 20; i++)
    CHECK(flowing_sim_step(sim, &wild) == result_OK);
  flowing_sim_sample(sim, field);

  /* walls are solid blocks; the fluid's two particles add up beside one */
  flowing_sim_load(sim, " #o", 3);
  flowing_sim_sample(sim, field);
  CHECK(field[4][4]  == 0); /* just out of the fluid's reach */
  CHECK(field[4][5]  != FLOWING_FIELD_WALL);
  CHECK(field[4][6]  == FLOWING_FIELD_WALL);
  CHECK(field[11][9] == FLOWING_FIELD_WALL);
  CHECK(field[12][9] != FLOWING_FIELD_WALL);
  CHECK(field[6][12] == FLOWING_FIELD_ONE + FLOWING_FIELD_ONE / 4);

  flowing_sim_discard(sim);
  free(sim);

  return result_TEST_PASSED;
}
