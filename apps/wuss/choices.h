/* wuss/choices.h -- persistent user choices */

#ifndef WUSS_CHOICES_H
#define WUSS_CHOICES_H

#ifdef WUSS_APP

#include <stdbool.h>

#include "base/result.h"

/* The user's choices, as kept in the choices file (see
 * docs/windowing/choices.md). The file holds only the members that differ
 * from choices_defaults. A task that changes a setting sets its member (or
 * flags bit) and calls choices_save. A command-line option changes the live setting only,
 * never these, so it is never written back. */

/* choices::flags bits */
enum
{
  /* Display */
  choices_FLAG_FULLSCREEN     = 1u << 0,
  choices_FLAG_CRT            = 1u << 1,
  choices_FLAG_POINTER        = 1u << 2, /* software pointer */

  /* Mousing */
  choices_FLAG_SWAP_BUTTONS   = 1u << 3,
  choices_FLAG_REVERSE_SCROLL = 1u << 4,

  /* Windowing */
  choices_FLAG_SOLID_DRAGS    = 1u << 5,
  choices_FLAG_SNAP_EDGES     = 1u << 6,
  choices_FLAG_SNAP_SAFE_AREA = 1u << 7,

  /* Tasks */
  choices_FLAG_JOTTINGS_WELCOMED = 1u << 8 /* welcome note seen and closed */
};

typedef struct choices
{
  unsigned int flags; /* choices_FLAG_* */

  /* Display */
  int  res_width;   /* windowed screen size in pixels */
  int  res_height;
  int  depth;       /* 1, 2, 4, 8, 15, 16, 32 or app_DEPTH_GREY256 */
  int  scale;       /* window zoom, 0 for the frontend's default */

  /* Mousing */
  int  double_click_ms;   /* 0 for wuss's default */
  int  double_click_px;   /* 0 for wuss's default */
  int  drag_threshold_px; /* 0 for wuss's default */
  int  pointer_size;      /* index into the software pointer's sizes */

  /* Desktop: "" for the theme's own */
  char theme[32];   /* theme name */
  char palette[64]; /* *.hex leafname of the desktop palette */
  char font[128];   /* system font face label, "Family Style" */
  int  backdrop_fg; /* backdrop pattern colours (system palette indices) and */
  int  backdrop_bg; /* pattern (screen_pattern_t); fg -1 for the theme's */
  int  backdrop_pattern;
}
choices_t;

/* The live choices. */
extern choices_t g_choices;

/* The built-in defaults. */
extern const choices_t choices_defaults;

/* Set g_choices to the defaults. With use_file, read the choices file over
 * them; a missing file is not an error, and a bad line or value is logged
 * and skipped. Without use_file, choices_save and choices_reset leave the
 * file alone for the rest of the session. */
void choices_load(bool use_file);

/* Write g_choices to the choices file. The first failure in a session shows
 * an error report; later ones are only logged. */
result_t choices_save(void);

/* Delete the choices file and set g_choices to the defaults. The caller
 * applies them. */
void choices_reset(void);

/* The path of the file leaf beside the choices file, for a task that keeps a
 * file of its own there. NULL if there is no config directory, or if
 * choices_load was told to leave the user's files alone. The next call
 * overwrites the string. */
const char *choices_file_path(const char *leaf);

#endif /* WUSS_APP */

#endif /* WUSS_CHOICES_H */
