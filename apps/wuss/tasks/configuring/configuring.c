/* wuss/tasks/configuring/configuring.c -- startup settings task (mouse
 * button swap, reverse scroll, system font, backdrop swatches) */

#ifdef WUSS_APP

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef FORTIFY
#include "fortify/fortify.h"
#endif

#include "base/utils.h"
#include "framebuf/bmfontcache.h"
#include "framebuf/bmfontfamily.h"
#include "framebuf/pattern.h"
#include "geom/box.h"
#include "geom/point.h"
#include "geom/size.h"
#include "geom/stack.h"
#include "io/path.h"
#include "wuss/component/error.h"
#include "wuss/component/fontmenu.h"
#include "wuss/icon.h"
#include "wuss/icon-spec.h"
#include "wuss/toolsprites.h"

#include "../tasks.h" /* tasks_FLAG_SWAP_MOUSE_BUTTONS */
#include "../../choices.h"
#include "../../pointer.h" /* POINTER_NSIZES */
#include "../display/display.h" /* display_refresh */
#include "../palette/palette.h" /* palette_load_hex */

#include "configuring.h"
#include "../common/taskapp.h"
#include "../common/common.h"

/* ----------------------------------------------------------------------- */

/* Shown in the Timing frame's writable fields until the user edits and
 * applies; match wuss_config_t's documented "0 means default" values. */
#define CONFIGURING_DOUBLE_CLICK_MS_DEFAULT     400
#define CONFIGURING_DOUBLE_CLICK_PX_DEFAULT     4
#define CONFIGURING_DRAG_THRESHOLD_PX_DEFAULT   4

/* the system font slots a font pick replaces: regular, bold, italic and bold
 * italic. See configuring_font_slots */
#define CONFIGURING_FONT_SLOTS 4

/* Backdrop swatches: colour/pattern cells are 22px square, butted together
 * (no pitch) as in swatches.c; the result swatch is double that. */
#define CONFIGURING_CELL       22
#define CONFIGURING_RESULT     (CONFIGURING_CELL * 2)
#define CONFIGURING_NCOLOURS   wuss_SYSTEM_PALETTE_LENGTH
#define CONFIGURING_GRID_COLS  CONFIGURING_NCOLOURS /* patterns grid is no wider than
                                           * the colour rows, so all three
                                           * line up */

/* The named hatch patterns (stripes, diagonal, dots, grid, crosshatch, and
 * their inverses) come first, padded out with blank cells to the next row
 * boundary. The full Bayer run (screen_PATTERN_BAYER0..BAYER_LIMIT-1, which
 * includes the EMPTY and SOLID flat ends) follows in order, filling the
 * rows below that. */
#define CONFIGURING_NHATCH     (screen_PATTERN__LIMIT - screen_PATTERN_BAYER_LIMIT)
#define CONFIGURING_HATCH_ROWS DIVIDE_ROUNDING_UP(CONFIGURING_NHATCH, CONFIGURING_GRID_COLS)
#define CONFIGURING_NBAYER     (screen_PATTERN_BAYER_LIMIT - screen_PATTERN_BAYER0)
#define CONFIGURING_NPATTERNS  (CONFIGURING_NHATCH + CONFIGURING_NBAYER)
#define CONFIGURING_BAYER_ROWS DIVIDE_ROUNDING_UP(CONFIGURING_NBAYER, CONFIGURING_GRID_COLS)
#define CONFIGURING_GRID_ROWS  (CONFIGURING_HATCH_ROWS + CONFIGURING_BAYER_ROWS)

/* The Timing frame's test area: a sunken well holding an animated dog which
 * a double-click makes yap and a drag carries. DOG_INSET keeps the dog clear
 * of the well's border. Frame ranges of dog.gif: */
#define CONFIGURING_DOG_AREA_W   80
#define CONFIGURING_DOG_INSET    4
#define CONFIGURING_DOG_REST     0  /* still, at rest */
#define CONFIGURING_DOG_WAG0     0  /* tail wag, looped while carried */
#define CONFIGURING_DOG_WAG1     3
#define CONFIGURING_DOG_YAP0     4  /* yap, played once on a double-click */
#define CONFIGURING_DOG_YAP1     11

#define CONFIGURING_G_LABEL    1 /* size groups, see stack_item_t::group */
#define CONFIGURING_G_UNIT     2

/* Root layout: a "System" frame (the two option icons), a "Font" frame (the
 * system font's name and a "Choose" button opening the font menu), a
 * "Timing" frame
 * (three writable fields, each followed by its unit, plus an Apply button)
 * and a "Backdrop" frame (colour/pattern swatches). All three frames are
 * stack containers, their children descended from the stack tree and solved
 * by stack_solve, rather than being hand-placed inside a single leaf box. */
enum
{
  CONFIGURING_ST_ROOT,
  CONFIGURING_ST_SYSTEM,
  CONFIGURING_ST_SWAP,
  CONFIGURING_ST_REVERSE_SCROLL,
  CONFIGURING_ST_SOLID_DRAGS,
  CONFIGURING_ST_FONT,
  CONFIGURING_ST_FONT_HBOX,
  CONFIGURING_ST_FONT_LABEL,
  CONFIGURING_ST_FONT_NAME,
  CONFIGURING_ST_FONT_BUTTON,
  CONFIGURING_ST_TIMING,
  CONFIGURING_ST_TIMING_HBOX,
  CONFIGURING_ST_TIMING_ROWS,
  CONFIGURING_ST_DBL_MS_HBOX,
  CONFIGURING_ST_DBL_MS_LABEL,
  CONFIGURING_ST_DBL_MS_FIELD,
  CONFIGURING_ST_DBL_MS_UNIT,
  CONFIGURING_ST_DBL_PX_HBOX,
  CONFIGURING_ST_DBL_PX_LABEL,
  CONFIGURING_ST_DBL_PX_FIELD,
  CONFIGURING_ST_DBL_PX_UNIT,
  CONFIGURING_ST_DRAG_PX_HBOX,
  CONFIGURING_ST_DRAG_PX_LABEL,
  CONFIGURING_ST_DRAG_PX_FIELD,
  CONFIGURING_ST_DRAG_PX_UNIT,
  CONFIGURING_ST_TIMING_BUTTON_HBOX,
  CONFIGURING_ST_TIMING_BUTTON_SPACER,
  CONFIGURING_ST_TIMING_BUTTON,
  CONFIGURING_ST_DOG,
  CONFIGURING_ST_POINTER,
  CONFIGURING_ST_POINTER_HBOX,
  CONFIGURING_ST_POINTER_LABEL,
  CONFIGURING_ST_POINTER_SIZE,
  CONFIGURING_ST_BACKDROP,
  CONFIGURING_ST_FG_HBOX,
  CONFIGURING_ST_FG_LABEL,
  CONFIGURING_ST_FG_ROW,
  CONFIGURING_ST_BG_HBOX,
  CONFIGURING_ST_BG_LABEL,
  CONFIGURING_ST_BG_ROW,
  CONFIGURING_ST_GRID_HBOX,
  CONFIGURING_ST_GRID_LABEL,
  CONFIGURING_ST_GRID,
  CONFIGURING_ST_RESULT_HBOX,
  CONFIGURING_ST_RESULT_SPACER,
  CONFIGURING_ST_RESULT,
  CONFIGURING_ST_BUTTON_HBOX,
  CONFIGURING_ST_BUTTON_SPACER,
  CONFIGURING_ST_BUTTON,
  CONFIGURING_ST_THEME,
  CONFIGURING_ST_THEME_HBOX,
  CONFIGURING_ST_THEME_LABEL,
  CONFIGURING_ST_THEME_FIELD,
  CONFIGURING_ST_WINDOWING,
  CONFIGURING_ST_SNAP,
  CONFIGURING_ST_SNAP_SAFE,
  CONFIGURING_ST__LIMIT
};

#define CONFIGURING_GRID_H           (CONFIGURING_GRID_ROWS * CONFIGURING_CELL)

/* CONFIGURING_ST_SYSTEM is itself the container the two option icons stack
 * inside (a VBOX, not a leaf, so stack_solve descends into it): padded off
 * the frame's caption row on top and off the frame edges on the other three
 * sides, its children laid out at the font's row pitch. CONFIGURING_ST_BACKDROP is
 * likewise a VBOX -- its fg/bg swatch rows, pattern grid, result square and
 * "Set backdrop" button are each a leaf, hugging the frame's caption row on
 * top and its bottom edge below; none of them carry a retained icon (the
 * swatches/grid/result are redrawn from task state via wuss_icon_plot), but
 * their solved boxes still drive both the redraw and the click hit-test, so
 * the two can never drift apart. */
static const stack_item_t g_configuring_stack[CONFIGURING_ST__LIMIT] =
{
  [CONFIGURING_ST_ROOT] =
  {
    .kind = stack_KIND_VBOX,
    .parent = -1,
    .gap = wuss_STD_GAP,
    .pad = wuss_STD_INSETS
  },

  [CONFIGURING_ST_SYSTEM] =
  {
    .kind      = stack_KIND_VBOX,
    .parent    = CONFIGURING_ST_ROOT,
    .axis_size = STACK_HUG,
    .gap       = 4,
    .align     = stack_ALIGN_FILL,
  },

  [CONFIGURING_ST_SWAP] = STACK_LEAF(CONFIGURING_ST_SYSTEM,
                                0,
                                0,
                                stack_ALIGN_FILL),

  [CONFIGURING_ST_REVERSE_SCROLL] = STACK_LEAF(CONFIGURING_ST_SYSTEM,
                                          0,
                                          0,
                                          stack_ALIGN_FILL),

  [CONFIGURING_ST_SOLID_DRAGS] = STACK_LEAF(CONFIGURING_ST_SYSTEM,
                                            0,
                                            0,
                                            stack_ALIGN_FILL),

  [CONFIGURING_ST_FONT] =
  {
    .kind      = stack_KIND_VBOX,
    .parent    = CONFIGURING_ST_ROOT,
    .axis_size = STACK_HUG,
    .gap       = 4,
    .align     = stack_ALIGN_FILL,
  },

  [CONFIGURING_ST_FONT_HBOX] =
  {
    .kind      = stack_KIND_HBOX,
    .parent    = CONFIGURING_ST_FONT,
    .gap       = 4,
    .align     = stack_ALIGN_FILL,
  },

  [CONFIGURING_ST_FONT_LABEL] = STACK_LEAF_GROUP(CONFIGURING_ST_FONT_HBOX,
                                                 0,
                                                 0,
                                                 stack_ALIGN_FILL,
                                                 CONFIGURING_G_LABEL),

  [CONFIGURING_ST_FONT_NAME] = STACK_LEAF(CONFIGURING_ST_FONT_HBOX,
                                          0,
                                          0,
                                          stack_ALIGN_FILL),

  [CONFIGURING_ST_FONT_BUTTON] = STACK_LEAF(CONFIGURING_ST_FONT_HBOX,
                                            0,
                                            0,
                                            stack_ALIGN_FILL),

  [CONFIGURING_ST_TIMING] =
  {
    .kind      = stack_KIND_VBOX,
    .parent    = CONFIGURING_ST_ROOT,
    .axis_size = STACK_HUG,
    .gap       = 4,
    .align     = stack_ALIGN_FILL,
  },

  /* the timing rows, and the dog's test area to their right; the
   * row's height is set by configuring_label_widths */
  [CONFIGURING_ST_TIMING_HBOX] =
  {
    .kind      = stack_KIND_HBOX,
    .parent    = CONFIGURING_ST_TIMING,
    .gap       = wuss_STD_GAP,
    .align     = stack_ALIGN_FILL,
  },

  [CONFIGURING_ST_TIMING_ROWS] =
  {
    .kind      = stack_KIND_VBOX,
    .parent    = CONFIGURING_ST_TIMING_HBOX,
    .flex      = 1,
    .gap       = 4,
    .align     = stack_ALIGN_FILL,
  },

  [CONFIGURING_ST_DBL_MS_HBOX] =
  {
    .kind      = stack_KIND_HBOX,
    .parent    = CONFIGURING_ST_TIMING_ROWS,
    .gap       = 4,
    .align     = stack_ALIGN_FILL,
  },

  [CONFIGURING_ST_DBL_MS_LABEL] = STACK_LEAF_GROUP(CONFIGURING_ST_DBL_MS_HBOX,
                                              0,
                                              0,
                                              stack_ALIGN_FILL,
                                              CONFIGURING_G_LABEL),

  [CONFIGURING_ST_DBL_MS_FIELD] = STACK_LEAF(CONFIGURING_ST_DBL_MS_HBOX,
                                        0,
                                        0,
                                        stack_ALIGN_FILL),

  [CONFIGURING_ST_DBL_MS_UNIT] = STACK_LEAF_GROUP(CONFIGURING_ST_DBL_MS_HBOX,
                                             0,
                                             0,
                                             stack_ALIGN_FILL,
                                             CONFIGURING_G_UNIT),

  [CONFIGURING_ST_DBL_PX_HBOX] =
  {
    .kind      = stack_KIND_HBOX,
    .parent    = CONFIGURING_ST_TIMING_ROWS,
    .gap       = 4,
    .align     = stack_ALIGN_FILL,
  },

  [CONFIGURING_ST_DBL_PX_LABEL] = STACK_LEAF_GROUP(CONFIGURING_ST_DBL_PX_HBOX,
                                              0,
                                              0,
                                              stack_ALIGN_FILL,
                                              CONFIGURING_G_LABEL),

  [CONFIGURING_ST_DBL_PX_FIELD] = STACK_LEAF(CONFIGURING_ST_DBL_PX_HBOX,
                                        0,
                                        0,
                                        stack_ALIGN_FILL),

  [CONFIGURING_ST_DBL_PX_UNIT] = STACK_LEAF_GROUP(CONFIGURING_ST_DBL_PX_HBOX,
                                             0,
                                             0,
                                             stack_ALIGN_FILL,
                                             CONFIGURING_G_UNIT),

  [CONFIGURING_ST_DRAG_PX_HBOX] =
  {
    .kind      = stack_KIND_HBOX,
    .parent    = CONFIGURING_ST_TIMING_ROWS,
    .gap       = 4,
    .align     = stack_ALIGN_FILL,
  },

  [CONFIGURING_ST_DRAG_PX_LABEL] = STACK_LEAF_GROUP(CONFIGURING_ST_DRAG_PX_HBOX,
                                               0,
                                               0,
                                               stack_ALIGN_FILL,
                                               CONFIGURING_G_LABEL),

  [CONFIGURING_ST_DRAG_PX_FIELD] = STACK_LEAF(CONFIGURING_ST_DRAG_PX_HBOX,
                                         0,
                                         0,
                                         stack_ALIGN_FILL),

  [CONFIGURING_ST_DRAG_PX_UNIT] = STACK_LEAF_GROUP(CONFIGURING_ST_DRAG_PX_HBOX,
                                              0,
                                              0,
                                              stack_ALIGN_FILL,
                                              CONFIGURING_G_UNIT),

  [CONFIGURING_ST_TIMING_BUTTON_HBOX] =
  {
    .kind      = stack_KIND_HBOX,
    .parent    = CONFIGURING_ST_TIMING_ROWS,
    .gap       = 4,
    .align     = stack_ALIGN_FILL,
  },

  [CONFIGURING_ST_TIMING_BUTTON_SPACER] = STACK_LEAF_GROUP(CONFIGURING_ST_TIMING_BUTTON_HBOX,
                                                       0,
                                                       0,
                                                       stack_ALIGN_FILL,
                                                       CONFIGURING_G_LABEL),

  [CONFIGURING_ST_TIMING_BUTTON] = STACK_LEAF(CONFIGURING_ST_TIMING_BUTTON_HBOX,
                                         0,
                                         0,
                                         stack_ALIGN_FILL),

  [CONFIGURING_ST_DOG] = STACK_LEAF(CONFIGURING_ST_TIMING_HBOX,
                                    CONFIGURING_DOG_AREA_W,
                                    0,
                                    stack_ALIGN_FILL),

  [CONFIGURING_ST_POINTER] =
  {
    .kind      = stack_KIND_VBOX,
    .parent    = CONFIGURING_ST_ROOT,
    .axis_size = STACK_HUG,
    .gap       = 4,
    .align     = stack_ALIGN_FILL,
  },

  [CONFIGURING_ST_POINTER_HBOX] =
  {
    .kind      = stack_KIND_HBOX,
    .parent    = CONFIGURING_ST_POINTER,
    .gap       = 4,
    .align     = stack_ALIGN_FILL,
  },

  [CONFIGURING_ST_POINTER_LABEL] = STACK_LEAF_GROUP(CONFIGURING_ST_POINTER_HBOX,
                                                    0,
                                                    0,
                                                    stack_ALIGN_FILL,
                                                    CONFIGURING_G_LABEL),

  [CONFIGURING_ST_POINTER_SIZE] = STACK_LEAF(CONFIGURING_ST_POINTER_HBOX,
                                             0,
                                             0,
                                             stack_ALIGN_FILL),

  [CONFIGURING_ST_BACKDROP] =
  {
    .kind      = stack_KIND_VBOX,
    .parent    = CONFIGURING_ST_ROOT,
    .axis_size = STACK_HUG,
    .gap       = wuss_STD_GAP,
    .align     = stack_ALIGN_FILL,
  },

  [CONFIGURING_ST_FG_HBOX] =
  {
    .kind      = stack_KIND_HBOX,
    .parent    = CONFIGURING_ST_BACKDROP,
    .axis_size = CONFIGURING_CELL,
    .gap       = 4,
    .align     = stack_ALIGN_FILL,
  },

  [CONFIGURING_ST_FG_LABEL] = STACK_LEAF_GROUP(CONFIGURING_ST_FG_HBOX,
                                          0,
                                          CONFIGURING_CELL,
                                          stack_ALIGN_FILL,
                                          CONFIGURING_G_LABEL),

  [CONFIGURING_ST_FG_ROW] = STACK_LEAF(CONFIGURING_ST_FG_HBOX,
                                  CONFIGURING_GRID_COLS * CONFIGURING_CELL,
                                  CONFIGURING_CELL,
                                  stack_ALIGN_FILL),

  [CONFIGURING_ST_BG_HBOX] =
  {
    .kind      = stack_KIND_HBOX,
    .parent    = CONFIGURING_ST_BACKDROP,
    .axis_size = CONFIGURING_CELL,
    .gap       = 4,
    .align     = stack_ALIGN_FILL,
  },

  [CONFIGURING_ST_BG_LABEL] = STACK_LEAF_GROUP(CONFIGURING_ST_BG_HBOX,
                                          0,
                                          CONFIGURING_CELL,
                                          stack_ALIGN_FILL,
                                          CONFIGURING_G_LABEL),

  [CONFIGURING_ST_BG_ROW] = STACK_LEAF(CONFIGURING_ST_BG_HBOX,
                                  CONFIGURING_GRID_COLS * CONFIGURING_CELL,
                                  CONFIGURING_CELL,
                                  stack_ALIGN_FILL),

  [CONFIGURING_ST_GRID_HBOX] =
  {
    .kind      = stack_KIND_HBOX,
    .parent    = CONFIGURING_ST_BACKDROP,
    .axis_size = CONFIGURING_GRID_H,
    .gap       = 4,
    .align     = stack_ALIGN_FILL,
  },

  [CONFIGURING_ST_GRID_LABEL] = STACK_LEAF_GROUP(CONFIGURING_ST_GRID_HBOX,
                                            0,
                                            CONFIGURING_CELL,
                                            stack_ALIGN_START,
                                            CONFIGURING_G_LABEL),

  [CONFIGURING_ST_GRID] = STACK_LEAF(CONFIGURING_ST_GRID_HBOX,
                                CONFIGURING_GRID_COLS * CONFIGURING_CELL,
                                CONFIGURING_GRID_H,
                                stack_ALIGN_FILL),

  [CONFIGURING_ST_RESULT_HBOX] =
  {
    .kind      = stack_KIND_HBOX,
    .parent    = CONFIGURING_ST_BACKDROP,
    .axis_size = CONFIGURING_RESULT,
    .gap       = 4,
    .align     = stack_ALIGN_FILL,
  },

  [CONFIGURING_ST_RESULT_SPACER] = STACK_LEAF_GROUP(CONFIGURING_ST_RESULT_HBOX,
                                               0,
                                               CONFIGURING_RESULT,
                                               stack_ALIGN_FILL,
                                               CONFIGURING_G_LABEL),

  [CONFIGURING_ST_RESULT] = STACK_LEAF(CONFIGURING_ST_RESULT_HBOX,
                                  CONFIGURING_GRID_COLS * CONFIGURING_CELL,
                                  CONFIGURING_RESULT,
                                  stack_ALIGN_FILL),

  [CONFIGURING_ST_BUTTON_HBOX] =
  {
    .kind      = stack_KIND_HBOX,
    .parent    = CONFIGURING_ST_BACKDROP,
    .gap       = 4,
    .align     = stack_ALIGN_FILL,
  },

  [CONFIGURING_ST_BUTTON_SPACER] = STACK_LEAF_GROUP(CONFIGURING_ST_BUTTON_HBOX,
                                               0,
                                               0,
                                               stack_ALIGN_FILL,
                                               CONFIGURING_G_LABEL),

  [CONFIGURING_ST_BUTTON] = STACK_LEAF(CONFIGURING_ST_BUTTON_HBOX,
                                  CONFIGURING_GRID_COLS * CONFIGURING_CELL,
                                  0,
                                  stack_ALIGN_FILL),

  [CONFIGURING_ST_THEME] =
  {
    .kind      = stack_KIND_VBOX,
    .parent    = CONFIGURING_ST_ROOT,
    .axis_size = STACK_HUG,
    .gap       = 4,
    .align     = stack_ALIGN_FILL,
  },

  [CONFIGURING_ST_THEME_HBOX] =
  {
    .kind      = stack_KIND_HBOX,
    .parent    = CONFIGURING_ST_THEME,
    .gap       = 4,
    .align     = stack_ALIGN_FILL,
  },

  [CONFIGURING_ST_THEME_LABEL] = STACK_LEAF_GROUP(CONFIGURING_ST_THEME_HBOX,
                                                  0,
                                                  0,
                                                  stack_ALIGN_FILL,
                                                  CONFIGURING_G_LABEL),

  [CONFIGURING_ST_THEME_FIELD] = STACK_LEAF(CONFIGURING_ST_THEME_HBOX,
                                            0,
                                            0,
                                            stack_ALIGN_FILL),

  [CONFIGURING_ST_WINDOWING] =
  {
    .kind      = stack_KIND_VBOX,
    .parent    = CONFIGURING_ST_ROOT,
    .axis_size = STACK_HUG,
    .gap       = 4,
    .align     = stack_ALIGN_FILL,
  },

  [CONFIGURING_ST_SNAP] = STACK_LEAF(CONFIGURING_ST_WINDOWING,
                                     0,
                                     0,
                                     stack_ALIGN_FILL),

  [CONFIGURING_ST_SNAP_SAFE] = STACK_LEAF(CONFIGURING_ST_WINDOWING,
                                          0,
                                          0,
                                          stack_ALIGN_FILL),
};

/* ----------------------------------------------------------------------- */

/* Icons made inside the "Backdrop" frame's box that aren't swatches: two
 * option-row labels' worth of static furniture (frame captions are drawn by
 * the frame icon itself, not a separate label) plus the row labels and the
 * "Set backdrop" button. Swatches (colour rows, pattern grid, result) have
 * no retained icons -- they're redrawn from task state via wuss_icon_plot,
 * the same approach as swatches.c's grid, and hit-tested by arithmetic in
 * configuring_click. */
enum
{
  /* Mousing */
  CONFIGURING_ICON_SYSTEM_FRAME,
  CONFIGURING_ICON_SWAP,
  CONFIGURING_ICON_REVERSE_SCROLL,
  CONFIGURING_ICON_SOLID_DRAGS,
  CONFIGURING_ICON_TIMING_FRAME,
  CONFIGURING_ICON_DBL_MS_LABEL,
  CONFIGURING_ICON_DBL_MS_FIELD,
  CONFIGURING_ICON_DBL_MS_UNIT,
  CONFIGURING_ICON_DBL_PX_LABEL,
  CONFIGURING_ICON_DBL_PX_FIELD,
  CONFIGURING_ICON_DBL_PX_UNIT,
  CONFIGURING_ICON_DRAG_PX_LABEL,
  CONFIGURING_ICON_DRAG_PX_FIELD,
  CONFIGURING_ICON_DRAG_PX_UNIT,
  CONFIGURING_ICON_APPLY_TIMING,
  CONFIGURING_ICON_POINTER_FRAME,
  CONFIGURING_ICON_POINTER_LABEL,
  /* Fonts */
  CONFIGURING_ICON_FONT_FRAME,
  CONFIGURING_ICON_FONT_LABEL,
  CONFIGURING_ICON_FONT_NAME,
  CONFIGURING_ICON_FONT_CHOOSE,
  /* Backdrop */
  CONFIGURING_ICON_BACKDROP_FRAME,
  CONFIGURING_ICON_FG_LABEL,
  CONFIGURING_ICON_BG_LABEL,
  CONFIGURING_ICON_PATTERNS_LABEL,
  CONFIGURING_ICON_SET_BACKDROP,
  /* Theme */
  CONFIGURING_ICON_THEME_FRAME,
  CONFIGURING_ICON_THEME_LABEL,
  /* Windowing */
  CONFIGURING_ICON_WINDOWING_FRAME,
  CONFIGURING_ICON_SNAP,
  CONFIGURING_ICON_SNAP_SAFE,
  CONFIGURING_NICONS
};

/* Each section's window holds its frames (stack items whose parent is the
 * root) with everything inside them, and its run of icons. */
typedef struct
{
  const char *name;
  const char *glyph;      /* icon pool name */
  int         frames[3];  /* -1 for none */
  int         first_icon;
  int         last_icon;  /* exclusive */
}
configuring_section_t;

static const configuring_section_t g_configuring_sections[CONFIGURING_SECTION__LIMIT] =
{
  [CONFIGURING_SECTION_MOUSING] =
  {
    "Mousing", "mousing",
    { CONFIGURING_ST_SYSTEM, CONFIGURING_ST_TIMING, CONFIGURING_ST_POINTER },
    CONFIGURING_ICON_SYSTEM_FRAME, CONFIGURING_ICON_FONT_FRAME
  },
  [CONFIGURING_SECTION_FONTS] =
  {
    "Fonts", "fonts",
    { CONFIGURING_ST_FONT, -1, -1 },
    CONFIGURING_ICON_FONT_FRAME, CONFIGURING_ICON_BACKDROP_FRAME
  },
  [CONFIGURING_SECTION_BACKDROP] =
  {
    "Backdrop", "backdrop",
    { CONFIGURING_ST_BACKDROP, -1, -1 },
    CONFIGURING_ICON_BACKDROP_FRAME, CONFIGURING_ICON_THEME_FRAME
  },
  [CONFIGURING_SECTION_THEME] =
  {
    "Theming", "theme",
    { CONFIGURING_ST_THEME, -1, -1 },
    CONFIGURING_ICON_THEME_FRAME, CONFIGURING_ICON_WINDOWING_FRAME
  },
  [CONFIGURING_SECTION_WINDOWING] =
  {
    "Windowing", "windowing",
    { CONFIGURING_ST_WINDOWING, -1, -1 },
    CONFIGURING_ICON_WINDOWING_FRAME, CONFIGURING_NICONS
  },
};

#define CONFIGURING_LABEL_CHARS 12

/* the root window's items: the sections, then "Defaults" */
#define CONFIGURING_NITEMS (CONFIGURING_SECTION__LIMIT + 1)

#define CONFIGURING_ROWS 2 /* rows of items the root window opens with */

/* the pointer's sizes, by height of its design grid; borrowed by the
 * "Pointer" frame's string set */
static const char *const g_configuring_pointer_sizes[POINTER_NSIZES] =
{
  "11",
  "14",
  "17",
  "20",
  "23"
};

/* The system font faces this task has handed to wuss_set_font_n, and their
 * names: wuss borrows both, so they live here rather than in any one
 * window's task block. NULL until the first pick (the start-up faces are
 * main's to free). */
static struct
{
  bmfont_t *fonts[CONFIGURING_FONT_SLOTS];      /* in slot table order */
  char      names[CONFIGURING_FONT_SLOTS][128]; /* "Family Style" */
}
g;

/* the font slot of each entry of g's arrays: regular first */
static const int configuring_font_slots[CONFIGURING_FONT_SLOTS] =
{
  wuss_FONT_SLOT_REGULAR,
  wuss_FONT_SLOT_BOLD,
  wuss_FONT_SLOT_ITALIC,
  wuss_FONT_SLOT_BOLD_ITALIC
};

/* The pattern shown in grid cell i, 0 <= i < CONFIGURING_NPATTERNS: the named
 * hatches first, then the full Bayer run (EMPTY, dither levels 1..63,
 * SOLID) in order. */
static screen_pattern_t configuring_grid_pattern(int i)
{
  if (i < CONFIGURING_NHATCH)
    return (screen_pattern_t) (screen_PATTERN_BAYER_LIMIT + i);
  return (screen_pattern_t) (screen_PATTERN_BAYER0 + (i - CONFIGURING_NHATCH));
}

/* Cell (col,row) for grid pattern index i: the named hatches fill row 0
 * onward, padded to a row boundary; the Bayer run starts its own fresh row
 * after that padding, wrapping at CONFIGURING_GRID_COLS. */
static void configuring_grid_cell(int i, int *col, int *row)
{
  if (i < CONFIGURING_NHATCH)
  {
    *col = i % CONFIGURING_GRID_COLS;
    *row = i / CONFIGURING_GRID_COLS;
    return;
  }

  i    -= CONFIGURING_NHATCH;
  *col  = i % CONFIGURING_GRID_COLS;
  *row  = CONFIGURING_HATCH_ROWS + i / CONFIGURING_GRID_COLS;
}

/* ----------------------------------------------------------------------- */

/* The "gright" pop-up arrow bitmap, or NULL if the icon set lacks it. */
static const bitmap_t *configuring_arrow_bitmap(const wuss_t *wuss)
{
  int idx;

  idx = wuss_iconpool_lookup(wuss, "gright");

  return (idx >= 0) ? wuss_iconpool_bitmap(wuss, idx) : NULL;
}

/* Width of a menu-opening button: the "gright" arrow, else a ">" button. */
static int configuring_arrow_width(const wuss_t *wuss)
{
  const bitmap_t *bm;

  bm = configuring_arrow_bitmap(wuss);

  return (bm != NULL)
         ? bm->size.w
         : task_button_width(wuss, ">", wuss_STD_SECONDARY_BUTTON_BORDER);
}

/* Fill "spec" as a button in "box" that opens a menu: the "gright" arrow
 * centred in the box, else a ">" action button. */
static void configuring_arrow_spec(const wuss_t     *wuss,
                                   box_t             box,
                                   wuss_icon_spec_t *spec)
{
  const bitmap_t *bm;
  int             w, h;

  bm = configuring_arrow_bitmap(wuss);
  if (bm == NULL)
  {
    wuss_icon_spec_action(spec, box, ">", 0);
    return;
  }

  w = bm->size.w;
  h = bm->size.h;
  memset(spec, 0, sizeof(*spec));
  spec->bbox  = (box_t) BOX_POS_SIZE(box.x0,
                                     box.y0 + (box.y1 - box.y0 - h) / 2,
                                     w, h);
  spec->type  = wuss_ICON_TYPE_BITMAP;
  spec->flags = wuss_ICON_FLAGS_INTERACTIVE;
  spec->u.bitmap.name         = "gright";
  spec->u.bitmap.pressed_name = "gright-p";
}

/* g_configuring_stack sized for the current font: frame insets, row and
 * button heights, and each label at its natural width (the size group
 * widens the rest to match) */
static void configuring_label_widths(const wuss_t *wuss, stack_item_t *items)
{
  inset_t       insets;
  int           row_h;
  int           button_h;
  int           i;
  stack_item_t *it;
  int           field_w;
  int           choose_w;
  int           name_w;
  const char   *font_name;

  memcpy(items, g_configuring_stack, sizeof(g_configuring_stack));

  /* rows fit a field or an option glyph, whichever is taller; a zero size
   * in the table is a row's height */
  insets   = wuss_std_frame_insets(wuss);
  row_h    = MAX(wuss_std_height(wuss, wuss_STD_FIELD), wuss_STD_GLYPH_SIZE);
  button_h = wuss_std_height(wuss, wuss_STD_SECONDARY_BUTTON);
  for (i = CONFIGURING_ST_ROOT + 1; i < CONFIGURING_ST__LIMIT; i++)
  {
    it = &items[i];
    if (it->parent == CONFIGURING_ST_ROOT)
      it->pad = insets;
    else if (it->kind == stack_KIND_HBOX ||
             items[it->parent].kind == stack_KIND_VBOX)
      it->axis_size = (it->axis_size == 0) ? row_h : it->axis_size;
    else if (it->cross_size == 0)
      it->cross_size = row_h;
  }
  items[CONFIGURING_ST_TIMING_HBOX].axis_size           = 3 * row_h +
    button_h + 3 * items[CONFIGURING_ST_TIMING_ROWS].gap;
  items[CONFIGURING_ST_TIMING_BUTTON_HBOX].axis_size    = button_h;
  items[CONFIGURING_ST_TIMING_BUTTON_SPACER].cross_size = button_h;
  items[CONFIGURING_ST_TIMING_BUTTON].cross_size        = button_h;
  items[CONFIGURING_ST_BUTTON_HBOX].axis_size           = button_h;
  items[CONFIGURING_ST_BUTTON_SPACER].cross_size        = button_h;
  items[CONFIGURING_ST_BUTTON].cross_size               = button_h;

  /* fields fit "65535"; a name display lines up with the swatch rows
   * unless its name needs more */
  field_w  = task_field_width(wuss, "99999");
  choose_w = configuring_arrow_width(wuss);
  name_w   = CONFIGURING_GRID_COLS * CONFIGURING_CELL - choose_w - 4;
  font_name = wuss_get_font_name_n(wuss, wuss_FONT_SLOT_REGULAR);
  items[CONFIGURING_ST_DBL_MS_FIELD].axis_size  = field_w;
  items[CONFIGURING_ST_DBL_PX_FIELD].axis_size  = field_w;
  items[CONFIGURING_ST_DRAG_PX_FIELD].axis_size = field_w;
  items[CONFIGURING_ST_TIMING_BUTTON].axis_size =
    task_button_width(wuss, "Apply", wuss_STD_SECONDARY_BUTTON_BORDER);
  items[CONFIGURING_ST_FONT_BUTTON].axis_size   = choose_w;
  items[CONFIGURING_ST_FONT_NAME].axis_size =
    MAX(name_w, task_field_width(wuss, font_name ? font_name : ""));
  items[CONFIGURING_ST_THEME_FIELD].axis_size =
    MAX(name_w, task_field_width(wuss, theme_current())) + choose_w +
    2 * wuss_STD_GAP;

  items[CONFIGURING_ST_SWAP].cross_size = wuss_STD_GLYPH_SIZE + wuss_STD_GAP +
    task_text_width(wuss, "Swap right/middle mouse buttons");
  items[CONFIGURING_ST_REVERSE_SCROLL].cross_size = wuss_STD_GLYPH_SIZE +
    wuss_STD_GAP + task_text_width(wuss, "Reverse mouse scroll direction");
  items[CONFIGURING_ST_SOLID_DRAGS].cross_size = wuss_STD_GLYPH_SIZE +
    wuss_STD_GAP + task_text_width(wuss, "Solid drags");
  items[CONFIGURING_ST_SNAP].cross_size = wuss_STD_GLYPH_SIZE +
    wuss_STD_GAP + task_text_width(wuss, "Snap to screen edges");
  items[CONFIGURING_ST_SNAP_SAFE].cross_size = wuss_STD_GLYPH_SIZE +
    wuss_STD_GAP + task_text_width(wuss, "Snap to safe area");
  items[CONFIGURING_ST_FG_LABEL].axis_size =
    task_text_width(wuss, "Foreground");
  items[CONFIGURING_ST_BG_LABEL].axis_size =
    task_text_width(wuss, "Background");
  items[CONFIGURING_ST_GRID_LABEL].axis_size =
    task_text_width(wuss, "Patterns");
  items[CONFIGURING_ST_FONT_LABEL].axis_size =
    task_text_width(wuss, "System font");
  items[CONFIGURING_ST_THEME_LABEL].axis_size =
    task_text_width(wuss, "Theme");
  items[CONFIGURING_ST_DBL_MS_LABEL].axis_size =
    task_text_width(wuss, "Double-click");
  items[CONFIGURING_ST_DBL_PX_LABEL].axis_size =
    task_text_width(wuss, "Double-click");
  items[CONFIGURING_ST_DRAG_PX_LABEL].axis_size =
    task_text_width(wuss, "Drag threshold");
  items[CONFIGURING_ST_POINTER_LABEL].axis_size =
    task_text_width(wuss, "Size");
  items[CONFIGURING_ST_POINTER_SIZE].axis_size = task_field_width(wuss, "23") +
    wuss_STD_GAP + row_h + wuss_STD_GAP + task_text_width(wuss, "pixels") +
    2 * task_text_width(wuss, " ");
  items[CONFIGURING_ST_DBL_MS_UNIT].axis_size  = task_text_width(wuss, "ms");
  items[CONFIGURING_ST_DBL_PX_UNIT].axis_size  = task_text_width(wuss, "px");
  items[CONFIGURING_ST_DRAG_PX_UNIT].axis_size = task_text_width(wuss, "px");
}

/* Copy into out the root of items and the section's frames with everything
 * inside them, reparented to match; map[j] is the index in items of out[j].
 * Parents still come before children. Returns how many were copied. */
static int configuring_section_items(const stack_item_t *items,
                                     int                 section,
                                     stack_item_t       *out,
                                     int                *map)
{
  const configuring_section_t *sec;
  int                          index[CONFIGURING_ST__LIMIT];
  int                          n;
  int                          i;
  int                          keep;

  sec = &g_configuring_sections[section];
  n   = 0;
  for (i = 0; i < CONFIGURING_ST__LIMIT; i++)
  {
    if (i == CONFIGURING_ST_ROOT)
      keep = 1;
    else if (items[i].parent == CONFIGURING_ST_ROOT)
      keep = i == sec->frames[0] || i == sec->frames[1] ||
             i == sec->frames[2];
    else
      keep = index[items[i].parent] >= 0;

    index[i] = -1;
    if (!keep)
      continue;

    out[n] = items[i];
    if (i != CONFIGURING_ST_ROOT)
      out[n].parent = index[items[i].parent];
    map[n]   = i;
    index[i] = n++;
  }

  return n;
}

/* Fill the specs of section's icons from boxes (indexed as
 * g_configuring_stack), and the task state they and redraw read */
static void configuring_section_specs(configuring_task_t *task,
                                      int                 section,
                                      const box_t        *boxes,
                                      wuss_icon_spec_t   *specs)
{
  const char *font_name;

  if (section == CONFIGURING_SECTION_WINDOWING)
  {
    wuss_icon_spec_frame(&specs[CONFIGURING_ICON_WINDOWING_FRAME],
                         boxes[CONFIGURING_ST_WINDOWING], "Windows");

    wuss_icon_spec_option(&specs[CONFIGURING_ICON_SNAP],
                          boxes[CONFIGURING_ST_SNAP], "Snap to screen edges");

    wuss_icon_spec_option(&specs[CONFIGURING_ICON_SNAP_SAFE],
                          boxes[CONFIGURING_ST_SNAP_SAFE], "Snap to safe area");
    return;
  }

  if (section == CONFIGURING_SECTION_THEME)
  {
    wuss_icon_spec_frame(&specs[CONFIGURING_ICON_THEME_FRAME],
                         boxes[CONFIGURING_ST_THEME], "Theme");

    wuss_icon_spec_label(&specs[CONFIGURING_ICON_THEME_LABEL],
                         boxes[CONFIGURING_ST_THEME_LABEL],
                         "Theme", wuss_ICON_FLAGS_JUSTIFY_RIGHT);

    task->theme_box = boxes[CONFIGURING_ST_THEME_FIELD];
    return;
  }

  if (section == CONFIGURING_SECTION_FONTS)
  {
    wuss_icon_spec_frame(&specs[CONFIGURING_ICON_FONT_FRAME],
                         boxes[CONFIGURING_ST_FONT], "Font");

    wuss_icon_spec_label(&specs[CONFIGURING_ICON_FONT_LABEL],
                         boxes[CONFIGURING_ST_FONT_LABEL],
                         "System font", wuss_ICON_FLAGS_JUSTIFY_RIGHT);

    font_name = wuss_get_font_name_n(task->base.wuss, wuss_FONT_SLOT_REGULAR);
    wuss_icon_spec_display(&specs[CONFIGURING_ICON_FONT_NAME],
                           boxes[CONFIGURING_ST_FONT_NAME],
                           (font_name != NULL) ? font_name : "", 0);

    configuring_arrow_spec(task->base.wuss,
                           boxes[CONFIGURING_ST_FONT_BUTTON],
                           &specs[CONFIGURING_ICON_FONT_CHOOSE]);
    return;
  }

  if (section == CONFIGURING_SECTION_BACKDROP)
  {
    task->swatch_x = boxes[CONFIGURING_ST_FG_ROW].x0;
    task->fg_y     = boxes[CONFIGURING_ST_FG_ROW].y0;
    task->bg_y     = boxes[CONFIGURING_ST_BG_ROW].y0;
    task->grid_y   = boxes[CONFIGURING_ST_GRID].y0;
    task->result_y = boxes[CONFIGURING_ST_RESULT].y0;

    wuss_icon_spec_frame(&specs[CONFIGURING_ICON_BACKDROP_FRAME],
                         boxes[CONFIGURING_ST_BACKDROP], "Backdrop");

    wuss_icon_spec_label(&specs[CONFIGURING_ICON_FG_LABEL],
                         boxes[CONFIGURING_ST_FG_LABEL],
                         "Foreground", wuss_ICON_FLAGS_JUSTIFY_RIGHT);

    wuss_icon_spec_label(&specs[CONFIGURING_ICON_BG_LABEL],
                         boxes[CONFIGURING_ST_BG_LABEL],
                         "Background", wuss_ICON_FLAGS_JUSTIFY_RIGHT);

    wuss_icon_spec_label(&specs[CONFIGURING_ICON_PATTERNS_LABEL],
                         boxes[CONFIGURING_ST_GRID_LABEL],
                         "Patterns", wuss_ICON_FLAGS_JUSTIFY_RIGHT);

    wuss_icon_spec_action(&specs[CONFIGURING_ICON_SET_BACKDROP],
                          boxes[CONFIGURING_ST_BUTTON],
                          "Set backdrop", 0);
    return;
  }

  wuss_icon_spec_frame(&specs[CONFIGURING_ICON_SYSTEM_FRAME],
                       boxes[CONFIGURING_ST_SYSTEM], "Buttons");

  wuss_icon_spec_option(&specs[CONFIGURING_ICON_SWAP], boxes[CONFIGURING_ST_SWAP],
                        "Swap right/middle mouse buttons");

  wuss_icon_spec_option(&specs[CONFIGURING_ICON_REVERSE_SCROLL],
                        boxes[CONFIGURING_ST_REVERSE_SCROLL],
                        "Reverse mouse scroll direction");

  wuss_icon_spec_option(&specs[CONFIGURING_ICON_SOLID_DRAGS],
                        boxes[CONFIGURING_ST_SOLID_DRAGS], "Solid drags");

  wuss_icon_spec_frame(&specs[CONFIGURING_ICON_TIMING_FRAME],
                       boxes[CONFIGURING_ST_TIMING], "Timing");

  wuss_icon_spec_label(&specs[CONFIGURING_ICON_DBL_MS_LABEL],
                       boxes[CONFIGURING_ST_DBL_MS_LABEL],
                       "Double-click", wuss_ICON_FLAGS_JUSTIFY_RIGHT);

  wuss_icon_spec_writable(&specs[CONFIGURING_ICON_DBL_MS_FIELD],
                          boxes[CONFIGURING_ST_DBL_MS_FIELD],
                          task->double_click_ms_text,
                          sizeof(task->double_click_ms_text), 0);
  specs[CONFIGURING_ICON_DBL_MS_FIELD].validation = wuss_VALIDATION_UNSIGNED;

  wuss_icon_spec_label(&specs[CONFIGURING_ICON_DBL_MS_UNIT],
                       boxes[CONFIGURING_ST_DBL_MS_UNIT], "ms", 0);

  wuss_icon_spec_label(&specs[CONFIGURING_ICON_DBL_PX_LABEL],
                       boxes[CONFIGURING_ST_DBL_PX_LABEL],
                       "Double-click", wuss_ICON_FLAGS_JUSTIFY_RIGHT);

  wuss_icon_spec_writable(&specs[CONFIGURING_ICON_DBL_PX_FIELD],
                          boxes[CONFIGURING_ST_DBL_PX_FIELD],
                          task->double_click_px_text,
                          sizeof(task->double_click_px_text), 0);
  specs[CONFIGURING_ICON_DBL_PX_FIELD].validation = wuss_VALIDATION_UNSIGNED;

  wuss_icon_spec_label(&specs[CONFIGURING_ICON_DBL_PX_UNIT],
                       boxes[CONFIGURING_ST_DBL_PX_UNIT], "px", 0);

  wuss_icon_spec_label(&specs[CONFIGURING_ICON_DRAG_PX_LABEL],
                       boxes[CONFIGURING_ST_DRAG_PX_LABEL],
                       "Drag threshold", wuss_ICON_FLAGS_JUSTIFY_RIGHT);

  wuss_icon_spec_writable(&specs[CONFIGURING_ICON_DRAG_PX_FIELD],
                          boxes[CONFIGURING_ST_DRAG_PX_FIELD],
                          task->drag_threshold_px_text,
                          sizeof(task->drag_threshold_px_text), 0);
  specs[CONFIGURING_ICON_DRAG_PX_FIELD].validation = wuss_VALIDATION_UNSIGNED;

  wuss_icon_spec_label(&specs[CONFIGURING_ICON_DRAG_PX_UNIT],
                       boxes[CONFIGURING_ST_DRAG_PX_UNIT], "px", 0);

  wuss_icon_spec_action(&specs[CONFIGURING_ICON_APPLY_TIMING],
                        boxes[CONFIGURING_ST_TIMING_BUTTON],
                        "Apply", 0);

  wuss_icon_spec_frame(&specs[CONFIGURING_ICON_POINTER_FRAME],
                       boxes[CONFIGURING_ST_POINTER], "Pointer");

  wuss_icon_spec_label(&specs[CONFIGURING_ICON_POINTER_LABEL],
                       boxes[CONFIGURING_ST_POINTER_LABEL],
                       "Size", wuss_ICON_FLAGS_JUSTIFY_RIGHT);

  task->pointer_size_box = boxes[CONFIGURING_ST_POINTER_SIZE];
  task->dog_area         = boxes[CONFIGURING_ST_DOG];
}

/* Point section's icon fields at icons (indexed by CONFIGURING_ICON_*), or
 * clear them when icons is NULL, its window having closed */
static void configuring_section_bind(configuring_task_t *task,
                                     int                 section,
                                     wuss_icon_t *const *icons)
{
#define CONFIGURING_BIND(i) (icons != NULL ? icons[i] : NULL)

  switch (section)
  {
  case CONFIGURING_SECTION_MOUSING:
    task->swap_icon              = CONFIGURING_BIND(CONFIGURING_ICON_SWAP);
    task->reverse_scroll_icon    = CONFIGURING_BIND(CONFIGURING_ICON_REVERSE_SCROLL);
    task->solid_drags_icon       = CONFIGURING_BIND(CONFIGURING_ICON_SOLID_DRAGS);
    task->double_click_ms_icon   = CONFIGURING_BIND(CONFIGURING_ICON_DBL_MS_FIELD);
    task->double_click_px_icon   = CONFIGURING_BIND(CONFIGURING_ICON_DBL_PX_FIELD);
    task->drag_threshold_px_icon = CONFIGURING_BIND(CONFIGURING_ICON_DRAG_PX_FIELD);
    task->apply_timing_icon      = CONFIGURING_BIND(CONFIGURING_ICON_APPLY_TIMING);
    break;

  case CONFIGURING_SECTION_FONTS:
    task->font_name_icon   = CONFIGURING_BIND(CONFIGURING_ICON_FONT_NAME);
    task->choose_font_icon = CONFIGURING_BIND(CONFIGURING_ICON_FONT_CHOOSE);
    break;

  case CONFIGURING_SECTION_BACKDROP:
    task->set_backdrop_icon = CONFIGURING_BIND(CONFIGURING_ICON_SET_BACKDROP);
    break;

  case CONFIGURING_SECTION_THEME:
    break;

  case CONFIGURING_SECTION_WINDOWING:
    task->snap_icon      =CONFIGURING_BIND(CONFIGURING_ICON_SNAP);
    task->snap_safe_icon = CONFIGURING_BIND(CONFIGURING_ICON_SNAP_SAFE);
    break;
  }

#undef CONFIGURING_BIND
}

/* Every open section's icons, indexed by CONFIGURING_ICON_*: moved on
 * wuss_EVENT_RELAYOUT. The task is a singleton and sections' runs of icons
 * are disjoint, so one array serves. */
static wuss_icon_t *g_configuring_icons[CONFIGURING_NICONS];

/* Solve section's layout for the current font: its size in *doc and the
 * specs of its icons (indexed by CONFIGURING_ICON_*) */
static result_t configuring_section_solve(configuring_task_t *task,
                                          int                 section,
                                          size2d_t           *doc,
                                          wuss_icon_spec_t   *specs)
{
  result_t     rc;
  stack_item_t all[CONFIGURING_ST__LIMIT];
  stack_item_t items[CONFIGURING_ST__LIMIT];
  int          map[CONFIGURING_ST__LIMIT];
  int          n;
  box_t        root;
  box_t        solved[CONFIGURING_ST__LIMIT];
  box_t        boxes[CONFIGURING_ST__LIMIT];
  int          i;

  configuring_label_widths(task->base.wuss, all);
  n = configuring_section_items(all, section, items, map);

  rc = stack_smallest(items, n, doc);
  if (rc != result_OK)
    return rc;

  root = (box_t) BOX_POS_SIZE(0, 0, doc->w, doc->h);
  rc = stack_solve(items, n, &root, solved);
  if (rc != result_OK)
    return rc;

  memset(boxes, 0, sizeof(boxes));
  for (i = 0; i < n; i++)
    boxes[map[i]] = solved[i];

  memset(specs, 0, CONFIGURING_NICONS * sizeof(*specs));
  configuring_section_specs(task, section, boxes, specs);

  return result_OK;
}

/* Re-solve the section shown in window for a new font and move its icons */
static result_t configuring_section_relayout(configuring_task_t *task,
                                             wuss_window_t      *window)
{
  result_t                     rc;
  int                          section;
  const configuring_section_t *sec;
  size2d_t                     doc;
  wuss_icon_spec_t             specs[CONFIGURING_NICONS];
  int                          i;

  for (section = 0; section < CONFIGURING_SECTION__LIMIT; section++)
    if (window == task->windows[section])
      break;
  if (section == CONFIGURING_SECTION__LIMIT)
    return result_OK;

  sec = &g_configuring_sections[section];

  rc = configuring_section_solve(task, section, &doc, specs);
  if (rc != result_OK)
    return rc;

  rc = task_refit_window(window, doc);
  if (rc != result_OK)
    return rc;

  for (i = sec->first_icon; i < sec->last_icon; i++)
    wuss_icon_set_bbox(window, g_configuring_icons[i], &specs[i].bbox);
  if (section == CONFIGURING_SECTION_MOUSING)
    wuss_stringset_set_bbox(task->pointer_size, &task->pointer_size_box);
  if (section == CONFIGURING_SECTION_THEME)
    wuss_stringset_set_bbox(task->theme_set, &task->theme_box);

  /* the swatches have no icons but may have moved */
  wuss_window_invalidate_extent(window);

  return result_OK;
}

/* A pick from the "Pointer" frame's string set takes effect at once */
static result_t configuring_pointer_size_changed(wuss_stringset_t *stringset,
                                                 int               index,
                                                 void             *opaque)
{
  NOT_USED(stringset);
  NOT_USED(opaque);

  g_tasks.pointer_size   = index;
  g_choices.pointer_size = index;
  return choices_save();
}

static result_t configuring_theme_changed(wuss_stringset_t *stringset,
                                          int               index,
                                          void             *opaque);

/* Open section's window, or bring it to the front if open */
static result_t configuring_section_open(configuring_task_t *task,
                                         int                 section)
{
  result_t                     rc;
  const configuring_section_t *sec;
  size2d_t                     doc;
  wuss_icon_spec_t             specs[CONFIGURING_NICONS];
  wuss_place_t                 place;
  wuss_window_t               *window;
  wuss_icon_t                **icons;
  int                          i;
  int                          current;

  current = 0;

  if (task->windows[section] != NULL)
  {
    wuss_window_restack(task->windows[section], wuss_ZORDER_FRONT);
    return wuss_set_focus(task->base.wuss, task->windows[section]);
  }

  sec = &g_configuring_sections[section];

  rc = configuring_section_solve(task, section, &doc, specs);
  if (rc != result_OK)
    return rc;

  place = task_place_after(task->base.window);
  rc = wuss_window_create_at(task->base.delegate,
                             &place,
                             doc,
                             sec->name,
                             (wuss_WINDOW_DEFAULT & ~wuss_WINDOW_HSCROLL) |
                             wuss_WINDOW_FOCUSABLE,
                             wuss_BACKDROP_COLOUR(wuss_COLOUR_WINDOW),
                             doc,
                             SIZE2D(0, 0),
                             &window);
  if (rc != result_OK)
    return rc;

  icons = g_configuring_icons;
  rc = wuss_icon_create_array(window, &specs[sec->first_icon],
                              sec->last_icon - sec->first_icon,
                              &icons[sec->first_icon]);
  if (rc != result_OK)
    goto failure;

  task->windows[section] = window;
  configuring_section_bind(task, section, icons);

  if (section == CONFIGURING_SECTION_MOUSING)
  {
    wuss_config_t config;

    wuss_icon_set_selected(window, task->swap_icon,
                           g_tasks.flags & tasks_FLAG_SWAP_MOUSE_BUTTONS);
    wuss_icon_set_selected(window, task->reverse_scroll_icon,
                           g_tasks.flags & tasks_FLAG_REVERSE_SCROLL);
    wuss_get_config(task->base.wuss, &config);
    wuss_icon_set_selected(window, task->solid_drags_icon,
                           !config.mouse.outline_drags);

    rc = wuss_stringset_create(window, task->pointer_size_box, "Pointer size",
                               -1, g_configuring_pointer_sizes,
                               NELEMS(g_configuring_pointer_sizes),
                               configuring_pointer_size_changed, NULL,
                               &task->pointer_size);
    if (rc != result_OK)
      return rc; /* the window is bound, so it stays open */
    rc = wuss_stringset_set_suffix(task->pointer_size, "pixels");
    if (rc != result_OK)
      return rc;
    (void) wuss_stringset_set_index(task->pointer_size, g_tasks.pointer_size);
  }
  else if (section == CONFIGURING_SECTION_THEME)
  {
    rc = theme_list(wuss_get_resources(task->base.wuss), task->theme_names,
                    &task->ntheme_names);
    if (rc != result_OK)
      return rc;

    for (i = 0; i < task->ntheme_names; i++)
    {
      task->theme_strings[i] = task->theme_names[i];
      if (strcmp(task->theme_names[i], theme_current()) == 0)
        current = i;
    }

    rc = wuss_stringset_create(window, task->theme_box, "Theme", -1,
                               task->theme_strings, task->ntheme_names,
                               configuring_theme_changed, task,
                               &task->theme_set);
    if (rc != result_OK)
      return rc;
    (void) wuss_stringset_set_index(task->theme_set, current);
  }
  else if (section == CONFIGURING_SECTION_WINDOWING)
  {
    wuss_config_t config;

    wuss_get_config(task->base.wuss, &config);
    wuss_icon_set_selected(window, task->snap_icon,
                           !config.mouse.no_window_snap);
    wuss_icon_set_selected(window, task->snap_safe_icon,
                           !config.mouse.no_safe_area_snap);
  }

  return wuss_set_focus(task->base.wuss, window);

failure:
  wuss_window_destroy(window);
  return rc;
}

/* ----------------------------------------------------------------------- */

/* Write a timing field's value (0 for wuss's default, fallback) into its
 * buffer, and into its icon if the Mousing window is open. */
static void configuring_set_field(configuring_task_t *task,
                                  wuss_icon_t        *icon,
                                  char               *buf,
                                  size_t              cap,
                                  int                 value,
                                  int                 fallback)
{
  snprintf(buf, cap, "%d", (value > 0) ? value : fallback);
  if (task->windows[CONFIGURING_SECTION_MOUSING] != NULL)
    (void) wuss_icon_set_text(task->windows[CONFIGURING_SECTION_MOUSING],
                              icon, buf);
}

static void configuring_item(wuss_gridview_t      *gridview,
                             int                   index,
                             wuss_gridview_item_t *out,
                             void                 *opaque)
{
  configuring_task_t *task;

  NOT_USED(gridview);

  task = opaque;

  /* after the sections: "Defaults", which resets every choice */
  if (index == CONFIGURING_SECTION__LIMIT)
  {
    out->label = "Defaults";
    out->glyph = task->defaults_glyph;
    return;
  }

  out->label = g_configuring_sections[index].name;
  out->glyph = task->glyphs[index];
}

static result_t configuring_init(configuring_task_t *task)
{
  result_t     rc;
  wuss_task_t *delegate;
  int          i;

  delegate = task->base.delegate;

  task->fg      = wuss_COLOUR_BLACK;
  task->bg      = wuss_COLOUR_WHITE;
  task->pattern = screen_PATTERN_SOLID;
  if (g_choices.backdrop_fg >= 0)
  {
    task->fg      = (wuss_colour_t) g_choices.backdrop_fg;
    task->bg      = (wuss_colour_t) g_choices.backdrop_bg;
    task->pattern = (screen_pattern_t) g_choices.backdrop_pattern;
  }

  /* no section window is open yet, so this fills the buffers only */
  configuring_set_field(task, NULL, task->double_click_ms_text,
                        sizeof(task->double_click_ms_text),
                        g_choices.double_click_ms,
                        CONFIGURING_DOUBLE_CLICK_MS_DEFAULT);
  configuring_set_field(task, NULL, task->double_click_px_text,
                        sizeof(task->double_click_px_text),
                        g_choices.double_click_px,
                        CONFIGURING_DOUBLE_CLICK_PX_DEFAULT);
  configuring_set_field(task, NULL, task->drag_threshold_px_text,
                        sizeof(task->drag_threshold_px_text),
                        g_choices.drag_threshold_px,
                        CONFIGURING_DRAG_THRESHOLD_PX_DEFAULT);

  /* the section glyphs live in the task's private pool */
  rc = wuss_task_iconpool_load_resource(delegate,
                                        wuss_get_resources(task->base.wuss));
  if (rc != result_OK)
    return rc;

  for (i = 0; i < CONFIGURING_SECTION__LIMIT; i++)
    task->glyphs[i] = wuss_task_iconpool_find(delegate,
                                              g_configuring_sections[i].glyph);
  task->defaults_glyph = wuss_task_iconpool_find(delegate, "reset");

  /* no dog is no failure: a failed load leaves nframes 0 and the test area
   * empty */
  (void) bitmap_anim_load_gif(NULL, &task->dog,
                              pathf("%s/resources/wuss-tasks/configuring/dog.gif",
                                    wuss_get_resources(task->base.wuss)));

  rc = wuss_gridview_window_create(delegate, &task_place, "Configuring",
                                   CONFIGURING_NITEMS,
                                   configuring_item, CONFIGURING_LABEL_CHARS,
                                   NULL, task, 0, &task->gridview,
                                   &task->base.window);
  if (rc != result_OK)
    return rc;

  /* a click opens a section, so there is no selection to show */
  wuss_gridview_set_draw(task->gridview, NULL, 0);
  wuss_gridview_fit_window(task->gridview,
                           DIVIDE_ROUNDING_UP(CONFIGURING_NITEMS,
                                              CONFIGURING_ROWS),
                           CONFIGURING_ROWS,
                           &task_place);

  return result_OK;
}

/* Plot one CONFIGURING_CELL-square colour swatch, solid-filled in colour; a
 * selected swatch first gets an oversized black square underneath, giving
 * it a 2px black surround. */
static result_t configuring_plot_swatch(wuss_window_t *window,
                                        int            x,
                                        int            y,
                                        wuss_colour_t  colour,
                                        int            selected,
                                        const box_t   *bounds,
                                        point_t        scroll)
{
  wuss_icon_spec_t spec;
  result_t         rc;

  memset(&spec, 0, sizeof(spec));
  spec.type           = wuss_ICON_TYPE_PATTERN;
  spec.u.pattern.tile = screen_PATTERN_SOLID;

  if (selected)
  {
    spec.bbox = (box_t) BOX_POS_SIZE(x, y, CONFIGURING_CELL, CONFIGURING_CELL);
    spec.fg = spec.bg = wuss_COLOUR_BLACK;
    rc = wuss_icon_plot(window, &spec, bounds, scroll);
    if (rc != result_OK)
      return rc;

    x += 2;
    y += 2;
  }

  spec.bbox = (box_t) BOX_POS_SIZE(x, y, CONFIGURING_CELL - (selected ? 4 : 0),
                                   CONFIGURING_CELL - (selected ? 4 : 0));
  spec.fg = spec.bg = colour;
  return wuss_icon_plot(window, &spec, bounds, scroll);
}

/* ----- dog ------------------------------------------------------------- */

/* The bottom-left of the dog at home: the bottom centre of the test area. */
static point_t configuring_dog_home(const configuring_task_t *task)
{
  return POINT((task->dog_area.x0 + task->dog_area.x1 -
                task->dog.canvas.size.w) / 2,
               task->dog_area.y1 - CONFIGURING_DOG_INSET);
}

/* The dog's canvas, placed dog_offset from home and clamped inside the
 * area's sunken border. Empty if the dog is missing. */
static box_t configuring_dog_box(const configuring_task_t *task)
{
  const bitmap_t *canvas;
  box_t           area;
  point_t         home;
  int             x, y;

  if (task->dog.nframes == 0)
    return (box_t) BOX_INIT;

  canvas = &task->dog.canvas;
  area   = task->dog_area;
  home   = configuring_dog_home(task);
  x      = home.x + task->dog_offset.x;
  y      = home.y + task->dog_offset.y;
  x      = CLAMP(x, area.x0 + CONFIGURING_DOG_INSET,
                 area.x1 - CONFIGURING_DOG_INSET - canvas->size.w);
  y      = CLAMP(y, area.y0 + CONFIGURING_DOG_INSET + canvas->size.h,
                 area.y1 - CONFIGURING_DOG_INSET);

  return (box_t) BOX_POS_SIZE(x, y - canvas->size.h, canvas->size.w,
                              canvas->size.h);
}

/* Store the clamped dog's position back into dog_offset, so a drag past an
 * edge doesn't bank distance the pointer must win back. */
static void configuring_dog_settle(configuring_task_t *task)
{
  box_t   box;
  point_t home;

  if (task->dog.nframes == 0)
    return;

  box              = configuring_dog_box(task);
  home             = configuring_dog_home(task);
  task->dog_offset = POINT(box.x0 - home.x, box.y1 - home.y);
}

/* Play the dog's frames first to last, looped or once. */
static void configuring_dog_play(configuring_task_t *task,
                                 int                 first,
                                 int                 last,
                                 int                 loop)
{
  wuss_window_t *window;

  if (task->dog.nframes <= last)
    return;

  bitmap_anim_play(&task->dog, first, last, loop,
                   wuss_get_time(task->base.wuss));
  window = task->windows[CONFIGURING_SECTION_MOUSING];
  if (window != NULL)
    wuss_window_invalidate(window, &task->dog_area);
}

/* Step the dog on once its frame's delay is up; a yap that is done goes
 * back to rest. */
static void configuring_dog_idle(configuring_task_t *task)
{
  wuss_window_t *window;
  int            changed;

  window = task->windows[CONFIGURING_SECTION_MOUSING];
  if (task->dog.nframes == 0 || window == NULL)
    return;

  changed = bitmap_anim_tick(&task->dog, wuss_get_time(task->base.wuss));
  if (!task->dog.playing && task->dog.current != CONFIGURING_DOG_REST)
  {
    bitmap_anim_seek(&task->dog, CONFIGURING_DOG_REST);
    changed = 1;
  }

  if (changed)
    wuss_window_invalidate(window, &task->dog_area);
}

/* Redraw the test area: a sunken well holding the dog. */
static result_t configuring_dog_redraw(configuring_task_t *task,
                                       const wuss_event_t *event)
{
  result_t         rc;
  wuss_window_t   *window;
  const box_t     *bounds;
  point_t          scroll;
  wuss_icon_spec_t spec;

  window = task->windows[CONFIGURING_SECTION_MOUSING];
  bounds = event->data.redraw.bounds;
  scroll = event->data.redraw.scroll;

  wuss_icon_spec_display(&spec, task->dog_area, "", 0);
  rc = wuss_icon_plot(window, &spec, bounds, scroll);
  if (rc != result_OK || task->dog.nframes == 0)
    return rc;

  memset(&spec, 0, sizeof(spec));
  spec.type           = wuss_ICON_TYPE_BITMAP;
  spec.bbox           = configuring_dog_box(task);
  spec.u.bitmap.image = &task->dog.canvas;
  return wuss_icon_plot(window, &spec, bounds, scroll);
}

/* SELECT in the test area: a double-click makes the dog yap; a press on the
 * dog, once the pointer moves past the drag threshold, carries it, wagging.
 * Both use the settings wuss holds, so they test what was last applied. */
static result_t configuring_dog_mouse(configuring_task_t *task,
                                      const wuss_event_t *event)
{
  wuss_window_t *window;
  point_t        pt;
  box_t          hit;

  window = task->windows[CONFIGURING_SECTION_MOUSING];
  pt     = event->data.mouse.point;

  switch (event->data.mouse.action)
  {
  case wuss_MOUSE_DOWN:
    if (!(event->data.mouse.button & wuss_BUTTON_SELECT) ||
        !box_contains_point(&task->dog_area, pt.x, pt.y))
      return result_OK;

    if (event->data.mouse.button & wuss_BUTTON_DOUBLE)
    {
      task->dog_pressed = 0;
      configuring_dog_play(task, CONFIGURING_DOG_YAP0, CONFIGURING_DOG_YAP1,
                           0);
      return result_OK;
    }

    hit                = configuring_dog_box(task);
    task->dog_pressed  = box_contains_point(&hit, pt.x, pt.y);
    task->dog_dragging = 0;
    task->dog_press    = pt;
    configuring_dog_settle(task);
    task->dog_press_offset = task->dog_offset;
    return result_OK;

  case wuss_MOUSE_MOVE:
    if (!task->dog_pressed)
      return result_OK;

    if (!task->dog_dragging)
    {
      if (!wuss_drag_past_threshold(task->base.wuss, task->dog_press, pt))
        return result_OK;

      task->dog_dragging = 1;
      configuring_dog_play(task, CONFIGURING_DOG_WAG0, CONFIGURING_DOG_WAG1,
                           1);
    }

    task->dog_offset = POINT(task->dog_press_offset.x + pt.x -
                             task->dog_press.x,
                             task->dog_press_offset.y + pt.y -
                             task->dog_press.y);
    configuring_dog_settle(task);
    wuss_window_invalidate(window, &task->dog_area);
    return result_OK;

  case wuss_MOUSE_UP:
    if (task->dog_dragging)
      task->dog.playing = 0; /* the next idle puts it back at rest */
    task->dog_pressed  = 0;
    task->dog_dragging = 0;
    return result_OK;

  default:
    return result_OK;
  }
}

/* ----------------------------------------------------------------------- */

/* Redraw: the two swatch rows (fg/bg -- CONFIGURING_NCOLOURS palette entries each,
 * every cell a solid block of its own colour; the selected cell gets a 2px
 * black surround), the pattern grid, and the result square mixing
 * task->fg/task->pattern/task->bg. No icons are retained for any of this;
 * wuss_icon_plot resolves the palette live, so a palette change just
 * redraws. */
static result_t configuring_redraw(configuring_task_t *task,
                                   const wuss_event_t *event)
{
  result_t         rc;
  wuss_window_t   *window;
  wuss_icon_spec_t spec;
  const box_t     *bounds;
  point_t          scroll;
  int              col, i;

  window = task->windows[CONFIGURING_SECTION_BACKDROP];
  bounds = event->data.redraw.bounds;
  scroll = event->data.redraw.scroll;

  memset(&spec, 0, sizeof(spec));
  spec.type = wuss_ICON_TYPE_PATTERN;

  for (col = 0; col < CONFIGURING_NCOLOURS; col++)
  {
    rc = configuring_plot_swatch(window,
                            task->swatch_x + col * CONFIGURING_CELL,
                            task->fg_y,
                            (wuss_colour_t) col, col == task->fg,
                            bounds,
                            scroll);
    if (rc != result_OK)
      return rc;

    rc = configuring_plot_swatch(window,
                            task->swatch_x + col * CONFIGURING_CELL,
                            task->bg_y,
                            (wuss_colour_t) col, col == task->bg,
                            bounds,
                            scroll);
    if (rc != result_OK)
      return rc;
  }

  spec.fg = task->fg;
  spec.bg = task->bg;

  for (i = 0; i < CONFIGURING_NPATTERNS; i++)
  {
    int row, gcol;

    configuring_grid_cell(i, &gcol, &row);
    spec.bbox = (box_t) BOX_POS_SIZE(task->swatch_x + gcol * CONFIGURING_CELL,
                                     task->grid_y   + row  * CONFIGURING_CELL,
                                     CONFIGURING_CELL, CONFIGURING_CELL);
    spec.u.pattern.tile = configuring_grid_pattern(i);

    rc = wuss_icon_plot(window, &spec, bounds, scroll);
    if (rc != result_OK)
      return rc;
  }

  spec.bbox = (box_t) BOX_POS_SIZE(task->swatch_x, task->result_y,
                                   CONFIGURING_RESULT, CONFIGURING_RESULT);
  spec.u.pattern.tile = task->pattern;
  rc = wuss_icon_plot(window, &spec, bounds, scroll);
  if (rc != result_OK)
    return rc;

  return result_OK;
}

/* task->base.wuss's shared font menu, retargeted at its bmfonts dir */
static const wuss_menu_t *configuring_fontmenu(configuring_task_t *task)
{
  const char *resources;

  resources = wuss_get_resources(task->base.wuss);
  return wuss_fontmenu_menu(task->base.wuss,
                            pathf("%s/resources/bmfonts", resources), "Font",
                            wuss_FONTMENU_NESTED);
}

/* Tick the system font in the font menu, redrawing it if open. */
static void configuring_tick_font(configuring_task_t *task)
{
  const char *current;
  int         n;
  int         ticked;
  int         i;

  current = wuss_get_font_name_n(task->base.wuss, wuss_FONT_SLOT_REGULAR);
  n       = current != NULL ? wuss_fontmenu_count(task->base.wuss) : 0;
  ticked  = -1;
  for (i = 0; i < n; i++)
    if (strcmp(wuss_fontmenu_name(task->base.wuss, i), current) == 0)
      ticked = i;

  wuss_fontmenu_set_ticked_live(task->base.wuss, task->base.menu_handle,
                                ticked);
}

/* Open the font menu beside the arrow button, as a string set does, with the
 * system font's row ticked. */
static result_t configuring_open_fontmenu(configuring_task_t *task)
{
  const wuss_menu_t *menu;
  wuss_window_t     *window;
  box_t              content;
  box_t              bbox;
  point_t            scroll;

  menu = configuring_fontmenu(task);
  if (menu == NULL)
    return result_OOM;

  window = task->windows[CONFIGURING_SECTION_FONTS];
  wuss_window_get_content_bounds(window, &content);
  wuss_window_get_scroll(window, &scroll);
  wuss_icon_get_bbox(task->choose_font_icon, &bbox);

  configuring_tick_font(task);
  return wuss_menu_open(task->base.delegate, menu,
                        POINT(content.x0 - scroll.x + bbox.x1,
                              content.y0 - scroll.y + bbox.y0),
                        &task->base.menu_handle);
}

/* Make the face labelled name ("Family Style") the system font, the next
 * heavier face of its family the bold one, its italic the italic one and the
 * bold's italic the bold italic one, as main does at start-up. */
static result_t configuring_set_font(configuring_task_t *task,
                                     const char         *name)
{
  result_t            rc;
  const char         *style;
  char                family_name[128];
  const char         *resources;
  bmfontfamily_t     *family;
  const bmfontface_t *faces[CONFIGURING_FONT_SLOTS];
  int                 i;
  bmfontcache_t      *cache;
  bmfont_t           *fonts[CONFIGURING_FONT_SLOTS];
  wuss_font_desc_t    desc;

  rc = bmfontfamily_split_label(name, family_name, sizeof(family_name),
                                &style);
  if (rc != result_OK)
    return rc;

  resources = wuss_get_resources(task->base.wuss);
  rc = bmfontfamily_scan(NULL,
                         pathf("%s/resources/bmfonts/%s", resources,
                               family_name),
                         &family);
  if (rc != result_OK)
    return rc;

  /* in configuring_font_slots order: regular, bold, italic, bold italic */
  faces[0] = NULL;
  for (i = 0; i < bmfontfamily_count(family); i++)
    if (strcmp(bmfontfamily_face(family, i)->style, style) == 0)
      faces[0] = bmfontfamily_face(family, i);

  if (faces[0] == NULL)
  {
    bmfontfamily_destroy(family);
    return result_NOT_FOUND;
  }

  faces[1] = bmfontfamily_heavier(family, faces[0]);
  faces[2] = bmfontfamily_find(family, faces[0]->weight,
                               bmfontfamily_SLANT_ITALIC);
  if (faces[2] == NULL)
    faces[2] = faces[0];
  faces[3] = bmfontfamily_find(family, faces[1]->weight,
                               bmfontfamily_SLANT_ITALIC);
  if (faces[3] == NULL)
    faces[3] = faces[2];

  cache = wuss_get_font_cache(task->base.wuss);
  for (i = 0; i < CONFIGURING_FONT_SLOTS; i++)
  {
    rc = bmfontcache_acquire(cache, faces[i]->path, &fonts[i]);
    if (rc != result_OK)
    {
      while (--i >= 0)
        bmfontcache_release(cache, fonts[i]);
      bmfontfamily_destroy(family);
      return rc;
    }
  }

  for (i = 0; i < CONFIGURING_FONT_SLOTS; i++)
  {
    result_t frc;

    snprintf(g.names[i], sizeof(g.names[i]),
             "%s %s", family_name, faces[i]->style);

    desc.font       = fonts[i];
    desc.font_class = wuss_FONT_CLASS_NONE;
    desc.name       = g.names[i];

    /* the slot is replaced even when a task's relayout handler fails */
    frc = wuss_set_font_n(task->base.wuss, configuring_font_slots[i], &desc);
    if (frc != result_OK && rc == result_OK)
      rc = frc;

    if (g.fonts[i] != NULL)
      bmfontcache_release(cache, g.fonts[i]);
    g.fonts[i] = fonts[i];
  }

  bmfontfamily_destroy(family);

  if (task->font_name_icon != NULL)
  {
    result_t trc;

    trc = wuss_icon_set_text(task->windows[CONFIGURING_SECTION_FONTS],
                             task->font_name_icon,
                             g.names[0]);
    if (trc != result_OK && rc == result_OK)
      rc = trc;
  }

  return rc;
}

/* Apply theme "name": its palette, chrome colours, titlebar height and
 * font. The mouse settings and backdrop image are kept.
 * ponytail: the icon pool is only swapped at start-up (--theme), as icons
 * borrow its bitmaps; reload it here once they look entries up by name. */
static result_t configuring_set_theme(configuring_task_t *task,
                                      const char         *name)
{
  result_t            rc;
  const char         *resources;
  theme_t             theme;
  colour_t            palette[wuss_SYSTEM_PALETTE_LENGTH];
  bmfontfamily_t     *family;
  const bmfontface_t *regular;
  char                label[128];
  wuss_config_t       old;
  wuss_config_t       config;

  resources = wuss_get_resources(task->base.wuss);

  rc = theme_load(resources, name, &theme);
  if (rc != result_OK)
    return rc;

  rc = palette_load_hex(resources, theme.palette, palette);
  if (rc != result_OK)
    return rc;

  /* find the font before changing anything, so a missing one leaves the
   * old theme whole */
  rc = bmfontfamily_scan(NULL,
                         pathf("%s/resources/bmfonts/%s", resources,
                               theme.font),
                         &family);
  if (rc != result_OK)
    return rc;

  regular = bmfontfamily_find(family, bmfontfamily_WEIGHT_REGULAR,
                              bmfontfamily_SLANT_UPRIGHT);
  if (regular != NULL)
    snprintf(label, sizeof(label), "%s %s", theme.font, regular->style);
  bmfontfamily_destroy(family);
  if (regular == NULL)
    return result_NOT_FOUND;

  /* the sprites can fail to load, so before the palette; and before the
   * config, which takes its titlebar height from the sprites */
  rc = wuss_set_toolsprites(task->base.wuss,
                            (theme.toolsprites[0] != '\0')
                            ? pathf("%s/resources/%s", resources,
                                    theme.toolsprites)
                            : NULL);
  if (rc != result_OK)
    return rc;

  rc = wuss_set_palette(task->base.wuss, palette, wuss_SYSTEM_PALETTE_LENGTH);
  if (rc != result_OK)
    return rc;

  /* a paletted screen still holds the old theme's colours, and would dither
   * the new ones */
  rc = tasks_reset_screen_palette();
  if (rc != result_OK)
    return rc;

  wuss_get_config(task->base.wuss, &old);
  theme_fill_config(&theme, &config);
  config.mouse            = old.mouse;
  config.backdrop.image   = old.backdrop.image;
  config.body.window_tile = theme_load_tile(resources, &theme);
  rc = wuss_set_config(task->base.wuss, &config);
  if (rc != result_OK)
  {
    bitmap_destroy(NULL, (bitmap_t *) config.body.window_tile);
    return rc;
  }

  /* wuss no longer uses the old theme's tile */
  bitmap_destroy(NULL, (bitmap_t *) old.body.window_tile);

  rc = configuring_set_font(task, label);
  if (rc != result_OK)
    return rc;

  theme_set_current(theme.name);

  return result_OK;
}

/* A pick from the Theming window's string set applies that theme. If it
 * fails the field goes back to the theme still in force. */
static result_t configuring_theme_changed(wuss_stringset_t *stringset,
                                          int               index,
                                          void             *opaque)
{
  result_t            rc;
  configuring_task_t *task;
  int                 i;

  task = opaque;

  rc = configuring_set_theme(task, task->theme_names[index]);
  if (rc != result_OK)
  {
    for (i = 0; i < task->ntheme_names; i++)
      if (strcmp(task->theme_names[i], theme_current()) == 0)
        (void) wuss_stringset_set_index(stringset, i);
    return rc;
  }

  /* the theme brings its own palette, font and backdrop */
  snprintf(g_choices.theme, sizeof(g_choices.theme), "%s",
           task->theme_names[index]);
  g_choices.palette[0]  = '\0';
  g_choices.font[0]     = '\0';
  g_choices.backdrop_fg = choices_defaults.backdrop_fg;
  return choices_save();
}

/* Store the Timing frame's three fields in the config, from Apply or Return */
static result_t configuring_apply_timing(configuring_task_t *cc)
{
  result_t      rc;
  wuss_config_t config;

  /* Round-trip the rest of the config unchanged: wuss_set_config replaces
   * every field, there is no partial update. */
  wuss_get_config(cc->base.wuss, &config);
  config.mouse.double_click_ms   = atoi(wuss_icon_get_text(cc->double_click_ms_icon));
  config.mouse.double_click_px   = atoi(wuss_icon_get_text(cc->double_click_px_icon));
  config.mouse.drag_threshold_px = atoi(wuss_icon_get_text(cc->drag_threshold_px_icon));

  if (config.mouse.double_click_ms < 0 || config.mouse.double_click_px < 0 ||
      config.mouse.drag_threshold_px < 0)
    return result_BAD_ARG;

  rc = wuss_set_config(cc->base.wuss, &config);
  if (rc != result_OK)
    return rc;

  g_choices.double_click_ms   = config.mouse.double_click_ms;
  g_choices.double_click_px   = config.mouse.double_click_px;
  g_choices.drag_threshold_px = config.mouse.drag_threshold_px;
  return choices_save();
}

/* Apply the Windowing and Mousing options held in wuss_config_t from
 * g_choices, keeping the rest of the config, then save the choices. */
static result_t configuring_apply_mouse(configuring_task_t *cc)
{
  result_t      rc;
  wuss_config_t config;

  wuss_get_config(cc->base.wuss, &config);
  config.mouse.outline_drags     =
    (g_choices.flags & choices_FLAG_SOLID_DRAGS) == 0;
  config.mouse.no_window_snap    =
    (g_choices.flags & choices_FLAG_SNAP_EDGES) == 0;
  config.mouse.no_safe_area_snap =
    (g_choices.flags & choices_FLAG_SNAP_SAFE_AREA) == 0;
  rc = wuss_set_config(cc->base.wuss, &config);
  if (rc != result_OK)
    return rc;

  return choices_save();
}

/* ----------------------------------------------------------------------- */

/* The task whose "Defaults" prompt is open, NULL if none. */
static configuring_task_t *g_configuring_resetting;

/* Show the settings in force in the open section windows. */
static void configuring_sync(configuring_task_t *task)
{
  wuss_window_t *window;
  int            i;

  window = task->windows[CONFIGURING_SECTION_MOUSING];
  if (window != NULL)
  {
    wuss_icon_set_selected(window, task->swap_icon,
                           g_tasks.flags & tasks_FLAG_SWAP_MOUSE_BUTTONS);
    wuss_icon_set_selected(window, task->reverse_scroll_icon,
                           g_tasks.flags & tasks_FLAG_REVERSE_SCROLL);
    wuss_icon_set_selected(window, task->solid_drags_icon,
                           g_choices.flags & choices_FLAG_SOLID_DRAGS);
    (void) wuss_stringset_set_index(task->pointer_size, g_tasks.pointer_size);
  }
  configuring_set_field(task, task->double_click_ms_icon,
                        task->double_click_ms_text,
                        sizeof(task->double_click_ms_text),
                        g_choices.double_click_ms,
                        CONFIGURING_DOUBLE_CLICK_MS_DEFAULT);
  configuring_set_field(task, task->double_click_px_icon,
                        task->double_click_px_text,
                        sizeof(task->double_click_px_text),
                        g_choices.double_click_px,
                        CONFIGURING_DOUBLE_CLICK_PX_DEFAULT);
  configuring_set_field(task, task->drag_threshold_px_icon,
                        task->drag_threshold_px_text,
                        sizeof(task->drag_threshold_px_text),
                        g_choices.drag_threshold_px,
                        CONFIGURING_DRAG_THRESHOLD_PX_DEFAULT);

  window = task->windows[CONFIGURING_SECTION_WINDOWING];
  if (window != NULL)
  {
    wuss_icon_set_selected(window, task->snap_icon,
                           g_choices.flags & choices_FLAG_SNAP_EDGES);
    wuss_icon_set_selected(window, task->snap_safe_icon,
                           g_choices.flags & choices_FLAG_SNAP_SAFE_AREA);
  }

  if (task->theme_set != NULL)
    for (i = 0; i < task->ntheme_names; i++)
      if (strcmp(task->theme_names[i], theme_current()) == 0)
        (void) wuss_stringset_set_index(task->theme_set, i);

  display_refresh();
}

/* wuss_error_choice_fn_t: OK on the "Defaults" prompt deletes the choices
 * file and puts every setting back to its default, live. The zoom stays
 * until the next start, when the frontend picks its own. */
static result_t configuring_reset_chosen(wuss_error_choice_t choice,
                                         void               *opaque)
{
  result_t            rc;
  configuring_task_t *task;
  wuss_config_t       config;

  NOT_USED(opaque);

  task                    = g_configuring_resetting;
  g_configuring_resetting = NULL;
  if (task == NULL || choice != wuss_ERROR_OK)
    return result_OK;

  choices_reset();

  g_tasks.flags &= ~(tasks_FLAG_SWAP_MOUSE_BUTTONS |
                     tasks_FLAG_REVERSE_SCROLL);
  if (g_choices.flags & choices_FLAG_SWAP_BUTTONS)
    g_tasks.flags |= tasks_FLAG_SWAP_MOUSE_BUTTONS;
  if (g_choices.flags & choices_FLAG_REVERSE_SCROLL)
    g_tasks.flags |= tasks_FLAG_REVERSE_SCROLL;
  g_tasks.pointer_size = g_choices.pointer_size;
  if (((g_tasks.flags & tasks_FLAG_CRT) != 0) !=
      ((g_choices.flags & choices_FLAG_CRT) != 0))
  {
    tasks_set_crt((g_choices.flags & choices_FLAG_CRT) != 0);
    g_tasks.flags |= tasks_FLAG_DEBUG_REDRAW_ALL;
  }
  if (((g_tasks.flags & tasks_FLAG_POINTER) != 0) !=
      ((g_choices.flags & choices_FLAG_POINTER) != 0))
    tasks_set_pointer((g_choices.flags & choices_FLAG_POINTER) != 0);
  wuss_frontend_set_fullscreen(g_tasks.frontend,
                               g_choices.flags & choices_FLAG_FULLSCREEN);

  /* the theme brings its palette, font and backdrop */
  rc = configuring_set_theme(task, "Default");
  if (rc != result_OK)
    goto failure;

  wuss_get_config(task->base.wuss, &config);
  config.mouse.double_click_ms   = g_choices.double_click_ms;
  config.mouse.double_click_px   = g_choices.double_click_px;
  config.mouse.drag_threshold_px = g_choices.drag_threshold_px;
  config.mouse.outline_drags     =
    (g_choices.flags & choices_FLAG_SOLID_DRAGS) == 0;
  config.mouse.no_window_snap    =
    (g_choices.flags & choices_FLAG_SNAP_EDGES) == 0;
  config.mouse.no_safe_area_snap =
    (g_choices.flags & choices_FLAG_SNAP_SAFE_AREA) == 0;
  rc = wuss_set_config(task->base.wuss, &config);
  if (rc != result_OK)
    goto failure;

  rc = app_set_mode(SIZE2D(g_choices.res_width, g_choices.res_height),
                    g_choices.depth);

failure:
  configuring_sync(task);
  return rc;
}

/* Ask before putting every setting back to its default. */
static result_t configuring_reset_ask(configuring_task_t *task)
{
  result_t rc;

  if (g_configuring_resetting != NULL)
    return result_OK; /* one prompt at a time */

  g_configuring_resetting = task;
  rc = wuss_error_confirm(task->base.wuss, "app_configuring", "Configuring",
                          "Put every setting back to its default?", "Reset",
                          configuring_reset_chosen, NULL);
  if (rc != result_OK)
    g_configuring_resetting = NULL;

  return rc;
}

static result_t configuring_icon(const wuss_event_t *event, void *task_data)
{
  configuring_task_t *cc;
  wuss_icon_t        *icon;

  cc   = task_data;
  icon = event->data.icon.icon;

  /* the font menu opens on the press, like every menu */
  if (event->data.icon.action == wuss_MOUSE_DOWN &&
      icon == cc->choose_font_icon)
    return configuring_open_fontmenu(cc);

  if (event->data.icon.action != wuss_MOUSE_UP)
    return result_OK;

  if (icon == cc->swap_icon)
  {
    if (wuss_icon_get_selected(icon))
    {
      g_tasks.flags   |= tasks_FLAG_SWAP_MOUSE_BUTTONS;
      g_choices.flags |= choices_FLAG_SWAP_BUTTONS;
    }
    else
    {
      g_tasks.flags   &= ~tasks_FLAG_SWAP_MOUSE_BUTTONS;
      g_choices.flags &= ~choices_FLAG_SWAP_BUTTONS;
    }
    return choices_save();
  }
  else if (icon == cc->reverse_scroll_icon)
  {
    if (wuss_icon_get_selected(icon))
    {
      g_tasks.flags   |= tasks_FLAG_REVERSE_SCROLL;
      g_choices.flags |= choices_FLAG_REVERSE_SCROLL;
    }
    else
    {
      g_tasks.flags   &= ~tasks_FLAG_REVERSE_SCROLL;
      g_choices.flags &= ~choices_FLAG_REVERSE_SCROLL;
    }
    return choices_save();
  }
  else if (icon == cc->solid_drags_icon)
  {
    if (wuss_icon_get_selected(icon))
      g_choices.flags |= choices_FLAG_SOLID_DRAGS;
    else
      g_choices.flags &= ~choices_FLAG_SOLID_DRAGS;
    return configuring_apply_mouse(cc);
  }
  else if (icon == cc->snap_icon)
  {
    if (wuss_icon_get_selected(icon))
      g_choices.flags |= choices_FLAG_SNAP_EDGES;
    else
      g_choices.flags &= ~choices_FLAG_SNAP_EDGES;
    return configuring_apply_mouse(cc);
  }
  else if (icon == cc->snap_safe_icon)
  {
    if (wuss_icon_get_selected(icon))
      g_choices.flags |= choices_FLAG_SNAP_SAFE_AREA;
    else
      g_choices.flags &= ~choices_FLAG_SNAP_SAFE_AREA;
    return configuring_apply_mouse(cc);
  }
  else if (icon == cc->set_backdrop_icon)
  {
    result_t        rc;
    wuss_backdrop_t backdrop;

    backdrop = wuss_BACKDROP_PATTERN(cc->fg, cc->pattern, cc->bg);
    rc       = wuss_set_backdrop(cc->base.wuss, &backdrop);
    if (rc != result_OK)
      return rc;

    g_choices.backdrop_fg      = cc->fg;
    g_choices.backdrop_bg      = cc->bg;
    g_choices.backdrop_pattern = cc->pattern;
    return choices_save();
  }
  else if (icon == cc->apply_timing_icon)
  {
    return configuring_apply_timing(cc);
  }

  return result_OK;
}

/* A click on a swatch (fg row, bg row or pattern grid) updates the matching
 * task field and redraws every swatch (the selection highlight on the fg/bg
 * rows and the result both depend on all three fields together). Clicks
 * outside every swatch fall through untouched. */
static result_t configuring_click(configuring_task_t *task,
                                  const wuss_event_t *event)
{
  point_t pt;
  int     col, row;

  pt  = event->data.mouse.point;
  col = (pt.x - task->swatch_x) / CONFIGURING_CELL;

  if (pt.x < task->swatch_x || col >= CONFIGURING_NCOLOURS)
    return result_OK;

  if (pt.y >= task->fg_y && pt.y < task->fg_y + CONFIGURING_CELL)
  {
    task->fg = (wuss_colour_t) col;
  }
  else if (pt.y >= task->bg_y && pt.y < task->bg_y + CONFIGURING_CELL)
  {
    task->bg = (wuss_colour_t) col;
  }
  else if (pt.y >= task->grid_y && pt.y < task->grid_y + CONFIGURING_GRID_H)
  {
    int i;

    row = (pt.y - task->grid_y) / CONFIGURING_CELL;
    for (i = 0; i < CONFIGURING_NPATTERNS; i++)
    {
      int gcol, grow;

      configuring_grid_cell(i, &gcol, &grow);
      if (gcol == col && grow == row)
      {
        task->pattern = configuring_grid_pattern(i);
        break;
      }
    }
  }
  else
  {
    return result_OK;
  }

  wuss_window_invalidate_extent(task->windows[CONFIGURING_SECTION_BACKDROP]);
  return result_OK;
}

static result_t configuring_handle(wuss_window_t      *window,
                                   const wuss_event_t *event,
                                   void               *task_data)
{
  configuring_task_t *cc;
  int                 i;
  wuss_stringset_t   *sets[2];

  cc = task_data;

  if (window != NULL && window == cc->base.window)
  {
    result_t rc;

    if (event->kind == wuss_EVENT_CLOSE)
    {
      wuss_gridview_destroy(cc->gridview);
      cc->gridview = NULL;
      return result_OK;
    }

    /* no activate callback, so nothing to fail */
    (void) wuss_gridview_handle_event(cc->gridview, event, &rc);

    /* as RISC OS Configure: one click opens a section */
    if (event->kind == wuss_EVENT_MOUSE &&
        event->data.mouse.action == wuss_MOUSE_DOWN &&
        (event->data.mouse.button & (wuss_BUTTON_SELECT | wuss_BUTTON_ADJUST)))
    {
      i = wuss_gridview_hit_test(cc->gridview, event->data.mouse.point);
      if (i == CONFIGURING_SECTION__LIMIT)
        return configuring_reset_ask(cc);
      if (i >= 0)
        return configuring_section_open(cc, i);
    }

    if (event->kind == wuss_EVENT_KEY)
      return result_WUSS_KEY_UNCLAIMED;

    return result_OK;
  }

  sets[0] = cc->pointer_size;
  sets[1] = cc->theme_set;
  for (i = 0; i < NELEMS(sets); i++)
  {
    result_t rc;

    if (sets[i] == NULL)
      continue;

    if (event->kind == wuss_EVENT_MENU_CLOSED)
      (void) wuss_stringset_handle_event(sets[i], event, &rc);
    else if (wuss_stringset_handle_event(sets[i], event, &rc))
      return rc;
  }

  switch (event->kind)
  {
  case wuss_EVENT_REDRAW:
    if (window == cc->windows[CONFIGURING_SECTION_MOUSING])
      return configuring_dog_redraw(cc, event);
    if (window != cc->windows[CONFIGURING_SECTION_BACKDROP])
      return result_OK;

    return configuring_redraw(cc, event);

  case wuss_EVENT_ICON:
    return configuring_icon(event, task_data);

  case wuss_EVENT_MOUSE:
    if (window == cc->windows[CONFIGURING_SECTION_MOUSING])
      return configuring_dog_mouse(cc, event);

    if (window == cc->windows[CONFIGURING_SECTION_BACKDROP] &&
        event->data.mouse.action == wuss_MOUSE_DOWN &&
        (event->data.mouse.button & wuss_BUTTON_SELECT))
      return configuring_click(cc, event);

    return result_OK;

  case wuss_EVENT_MENU_SELECT:
    {
      result_t    rc;
      const char *name;

      name = wuss_fontmenu_selected(cc->base.wuss, event);
      if (name == NULL)
        return result_OK;

      rc = configuring_set_font(cc, name);
      configuring_tick_font(cc); /* an ADJUST pick leaves the menu open */
      if (rc != result_OK)
        return rc;

      snprintf(g_choices.font, sizeof(g_choices.font), "%s", name);
      return choices_save();
    }

  case wuss_EVENT_CLOSE:
    for (i = 0; i < CONFIGURING_SECTION__LIMIT; i++)
    {
      if (window == cc->windows[i])
      {
        cc->windows[i] = NULL;
        configuring_section_bind(cc, i, NULL);
      }
    }
    if (cc->windows[CONFIGURING_SECTION_MOUSING] == NULL)
    {
      wuss_stringset_destroy(cc->pointer_size);
      cc->pointer_size = NULL;
    }
    if (cc->windows[CONFIGURING_SECTION_THEME] == NULL)
    {
      wuss_stringset_destroy(cc->theme_set);
      cc->theme_set = NULL;
    }
    return result_OK;

  case wuss_EVENT_IDLE:
    configuring_dog_idle(cc);
    return result_OK;

  case wuss_EVENT_QUIT:
    if (g_configuring_resetting == cc)
      g_configuring_resetting = NULL;
    wuss_stringset_destroy(cc->pointer_size);
    wuss_stringset_destroy(cc->theme_set);
    wuss_gridview_destroy(cc->gridview);
    bitmap_anim_destroy(NULL, &cc->dog);
    return result_OK;

  case wuss_EVENT_KEY:
    if (window == cc->windows[CONFIGURING_SECTION_MOUSING] &&
        event->data.key.code == wuss_KEY_RETURN)
      return configuring_apply_timing(cc);
    return result_WUSS_KEY_UNCLAIMED;

  case wuss_EVENT_RELAYOUT:
    return configuring_section_relayout(cc, window);

  default:
    return result_OK;
  }
}

static const taskapp_desc_t configuring_desc =
{
  .name          = "Configuring",
  .purpose       = "System settings",
  .flags         = taskapp_desc_FLAG_SINGLETON |
                   taskapp_desc_FLAG_ALL_WINDOWS, /* the section windows take
                                                   * clicks too */
  .instance_size = sizeof(configuring_task_t),
  .init          = (taskapp_init_fn_t) configuring_init,
  .handle        = configuring_handle
};

result_t configuring_app_create(wuss_t *wuss)
{
  return taskapp_install(wuss, &configuring_desc);
}

static result_t configuring__spawn(wuss_t *wuss, void *param, void **out)
{
  NOT_USED(param);

  return taskapp_instance_create(wuss, &configuring_desc, out);
}

result_t configuring_open(wuss_t *wuss)
{
  void *task;

  return taskapp_spawn(wuss, &configuring_desc, configuring__spawn, NULL, &task);
}

#endif /* WUSS_APP */
