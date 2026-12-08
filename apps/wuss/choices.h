/* wuss/choices.h -- persistent user choices */

#ifndef WUSS_CHOICES_H
#define WUSS_CHOICES_H

#ifdef WUSS_APP

#include <stdbool.h>

#include "base/result.h"

/* The user's choices, as kept in the choices file (see
 * docs/windowing/choices.md). The file holds only the members that differ
 * from choices_defaults. A task that changes a setting sets its member and
 * calls choices_save. A command-line option changes the live setting only,
 * never these, so it is never written back. */
typedef struct choices
{
  /* Display */
  int  res_width;   /* windowed screen size in pixels */
  int  res_height;
  int  depth;       /* 1, 2, 4, 8, 15, 16, 32 or app_DEPTH_GREY256 */
  int  scale;       /* window zoom, 0 for the frontend's default */
  bool fullscreen;
  bool crt;
  bool pointer;     /* software pointer */

  /* Mousing */
  bool swap_buttons;
  bool reverse_scroll;
  int  double_click_ms;   /* 0 for wuss's default */
  int  double_click_px;   /* 0 for wuss's default */
  int  drag_threshold_px; /* 0 for wuss's default */
  int  pointer_size;      /* index into the software pointer's sizes */

  /* Windowing */
  bool solid_drags;
  bool snap_edges;
  bool snap_safe_area;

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

#endif /* WUSS_APP */

#endif /* WUSS_CHOICES_H */
