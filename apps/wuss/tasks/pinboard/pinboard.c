/* wuss/tasks/pinboard/pinboard.c -- backdrop window of pinned files */

#ifdef WUSS_APP

#include <ctype.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef FORTIFY
#include "fortify/fortify.h"
#endif

#include "base/debug.h"
#include "base/utils.h"
#include "framebuf/bitmap.h"
#include "framebuf/bmfont.h"
#include "framebuf/screen.h"
#include "io/filetype.h"
#include "io/keyval.h"
#include "io/path.h"
#include "utils/array.h"
#include "wuss/component/colourmenu.h"
#include "wuss/component/error.h"
#include "wuss/gadget/rubberband.h"
#include "wuss/menu.h"
#include "wuss/message.h"

#include "../../choices.h"
#include "../apps.h"
#include "../common/common.h"
#include "../common/displaymenu.h"
#ifdef WUSS_ICONBAR
#include "../filing/filing.h"
#endif
#include "../tasks.h"

#define PINBOARD_CELL_W 96
/* the glyph, its pads and the label lozenge's border, then a line of text */
#define PINBOARD_CELL_H(wuss) (54 + wuss_std_height((wuss), wuss_STD_LABEL))
#define PINBOARD_PAD     4 /* above the glyph and below the label */
#define PINBOARD_MARGIN  8 /* screen edge to the first cell */

/* ponytail: the icon bar's height, hard-coded so pins stay clear of it; ask
 * wuss for it if the bar ever changes size */
#define PINBOARD_ICONBAR 68

#define PINBOARD_ELLIPSIS "..."

#define PINBOARD_FILE    "Pins" /* leaf of the saved pins, by the choices */
#define PINBOARD_MAX_POS 999    /* highest column or row believed in it */

typedef struct pin
{
  char       path[DPTLIB_MAXPATH];
  char       key[24]; /* its cell, "column,row", as saved */
  point_t    pos; /* top-left of its cell, screen space */
  int        is_dir;
  filetype_t type;
  int        selected;
}
pin_t;

/* ponytail: a fixed table of actors, slots freed in place so a pending press
 * or drag keeps its index; raise it if more tasks want actors at once */
#define PINBOARD_MAX_ACTORS 24

/* a bitmap another task shows on the backdrop; see wuss_pinboard_actor_t */
typedef struct actor
{
  const wuss_task_t *owner; /* NULL for a free slot */
  int                id;
  const bitmap_t    *bitmap; /* borrowed from the owner */
  point_t            pos;
  int                depth;
}
actor_t;

enum
{
  PINBOARD_IMAGE_NONE,
  PINBOARD_IMAGE_CENTRE,
  PINBOARD_IMAGE_TILE,
  PINBOARD_IMAGE_SCALE,
  PINBOARD_IMAGE__LIMIT
};

enum
{
  PINBOARD_BD_COLOUR,
  PINBOARD_BD_PATTERN,
  PINBOARD_BD_IMAGE,
  PINBOARD_BD_CLEAR,
  PINBOARD_BD__LIMIT
};

enum
{
  PINBOARD_SEL_OPEN_WITH,
  PINBOARD_SEL_REVEAL,
  PINBOARD_SEL_REMOVE,
  PINBOARD_SEL__LIMIT
};

enum
{
  PINBOARD_MENU_SELECT_ALL,
  PINBOARD_MENU_CLEAR_SELECTION,
  PINBOARD_MENU_DISPLAY,
  PINBOARD_MENU_BACKDROP,
  PINBOARD_MENU_SELECTION,
  PINBOARD_MENU_TIDY,
  PINBOARD_MENU__LIMIT
};

/* the Pattern submenu's rows */
static const struct
{
  const char      *name;
  screen_pattern_t pattern;
}
pinboard_patterns[] =
{
  { "Solid",      screen_PATTERN_SOLID      },
  { "Grey",       screen_PATTERN_GREY50     },
  { "Diagonal",   screen_PATTERN_DIAGONAL   },
  { "Dots",       screen_PATTERN_DOTS       },
  { "Grid",       screen_PATTERN_GRID       },
  { "Crosshatch", screen_PATTERN_CROSSHATCH }
};

typedef struct pinboard
{
  wuss_t            *wuss;
  wuss_task_t       *task;
  wuss_window_t     *window;

  pin_t             *pins;
  int                npins;
  int                allocated;

  /* a SELECT or ADJUST press: on a pin (press >= 0) it may become a drag;
   * on bare backdrop it draws a rubber band */
  int                press;
  point_t            press_point;
  wuss_rubberband_t  band;
  int                drag;    /* pin being dragged, or -1 */
  point_t            hotspot; /* the press point, relative to its cell */
  unsigned int       open_retry; /* my_ref of a DataOpen re-sent after
                                  * starting the app for its type */

  actor_t            actors[PINBOARD_MAX_ACTORS];
  int                actor_press; /* actor under a SELECT press, or -1 */
  int                actor_drag;  /* actor being dragged, hidden, or -1 */

  wuss_backdrop_t    initial; /* as configured at start-up, for Clear */
  wuss_backdrop_t    backdrop;
  int                have_image;
  bitmap_t           image;
  bitmap_t          *scaled; /* image at screen size, made on demand */
  int                image_mode;
  screen_dither_t    dithering; /* how the image is drawn on paletted screens */

  wuss_colour_t      label_fg;
  wuss_colour_t      label_bg;
  wuss_colour_t      label_accent; /* a selected label's text */

  const bitmap_t    *glyph_dir;

  displaymenu_t       display; /* "Display" submenu */
  wuss_menu_item_t   pattern_items[NELEMS(pinboard_patterns)];
  wuss_menu_t        pattern_menu;
  wuss_menu_item_t   image_items[PINBOARD_IMAGE__LIMIT];
  wuss_menu_t        image_menu;
  wuss_menu_item_t   bd_items[PINBOARD_BD__LIMIT];
  wuss_menu_t        bd_menu;
#ifdef WUSS_ICONBAR
  /* the submenu on PINBOARD_SEL_OPEN_WITH: one row per app that can open
   * every selected file, rebuilt by pinboard_menu_update */
  wuss_menu_item_t   open_with_items[FILING_OPEN_WITH_MAX];
  wuss_menu_t        open_with_menu;
#endif
  wuss_menu_item_t   sel_items[PINBOARD_SEL__LIMIT];
  wuss_menu_t        sel_menu;
  char               sel_text[64]; /* PINBOARD_MENU_SELECTION's label */
  wuss_menu_item_t   menu_items[PINBOARD_MENU__LIMIT];
  wuss_menu_t        menu;
  wuss_menu_handle_t menu_handle;
}
pinboard_t;

static pinboard_t *g_pinboard;

/* ----------------------------------------------------------------------- */

/* cells run down columns from the top-left, clear of the icon bar */
static int pinboard_rows(const pinboard_t *pb)
{
  size2d_t screen;

  wuss_get_screen_size(pb->wuss, &screen);

  return MAX((screen.h - PINBOARD_ICONBAR - PINBOARD_MARGIN) /
             PINBOARD_CELL_H(pb->wuss), 1);
}

static int pinboard_columns(const pinboard_t *pb)
{
  size2d_t screen;

  wuss_get_screen_size(pb->wuss, &screen);

  return MAX((screen.w - 2 * PINBOARD_MARGIN) / PINBOARD_CELL_W, 1);
}

static point_t pinboard_grid_pos(const pinboard_t *pb, int col, int row)
{
  return POINT(PINBOARD_MARGIN + col * PINBOARD_CELL_W,
               PINBOARD_MARGIN + row * PINBOARD_CELL_H(pb->wuss));
}

static point_t pinboard_cell_pos(const pinboard_t *pb, int cell)
{
  int rows;

  rows = pinboard_rows(pb);

  return pinboard_grid_pos(pb, cell / rows, cell % rows);
}

/* the cell under screen point p, clamped to the grid */
static int pinboard_cell_at(const pinboard_t *pb, point_t p)
{
  int col, row;

  col = CLAMP((p.x - PINBOARD_MARGIN) / PINBOARD_CELL_W, 0,
              pinboard_columns(pb) - 1);
  row = CLAMP((p.y - PINBOARD_MARGIN) / PINBOARD_CELL_H(pb->wuss), 0,
              pinboard_rows(pb) - 1);

  return col * pinboard_rows(pb) + row;
}

/* the first cell from 'from' on, wrapping, that holds no pin but 'except';
 * 'from' itself if every cell is taken */
static int pinboard_free_cell(const pinboard_t *pb, int from, int except)
{
  int     ncells, n, i, cell;
  point_t pos;

  ncells = pinboard_rows(pb) * pinboard_columns(pb);
  for (n = 0; n < ncells; n++)
  {
    cell = (from + n) % ncells;
    pos  = pinboard_cell_pos(pb, cell);
    for (i = 0; i < pb->npins; i++)
      if (i != except && pb->pins[i].pos.x == pos.x &&
          pb->pins[i].pos.y == pos.y)
        break;
    if (i == pb->npins)
      return cell;
  }

  return from;
}

static box_t pinboard_pin_box(const pinboard_t *pb, const pin_t *pin)
{
  box_t box = BOX_POS_SIZE(pin->pos.x, pin->pos.y, PINBOARD_CELL_W,
                           PINBOARD_CELL_H(pb->wuss));

  return box;
}

static void pinboard_invalidate_pin(pinboard_t *pb, int i)
{
  box_t box;

  box = pinboard_pin_box(pb, &pb->pins[i]);
  wuss_window_invalidate(pb->window, &box);
}

/* the pin under screen point p, or -1 */
static int pinboard_hit(const pinboard_t *pb, point_t p)
{
  int   i;
  box_t box;

  for (i = pb->npins - 1; i >= 0; i--)
  {
    box = pinboard_pin_box(pb, &pb->pins[i]);
    if (box_contains_point(&box, p.x, p.y))
      return i;
  }

  return -1;
}

static int pinboard_nselected(const pinboard_t *pb)
{
  int i, n;

  n = 0;
  for (i = 0; i < pb->npins; i++)
    n += pb->pins[i].selected != 0;

  return n;
}

static void pinboard_select(pinboard_t *pb, int i, int selected)
{
  if ((pb->pins[i].selected != 0) == (selected != 0))
    return;

  pb->pins[i].selected = selected;
  pinboard_invalidate_pin(pb, i);
}

static void pinboard_select_all(pinboard_t *pb, int selected)
{
  int i;

  for (i = 0; i < pb->npins; i++)
    pinboard_select(pb, i, selected);
}

/* ----------------------------------------------------------------------- */

/* put pin i in a column and row, on the screen or not */
static void pinboard_place(pinboard_t *pb, int i, int col, int row)
{
  pin_t *pin;

  pin = &pb->pins[i];
  pinboard_invalidate_pin(pb, i);
  pin->pos = pinboard_grid_pos(pb, col, row);
  snprintf(pin->key, sizeof(pin->key), "%d,%d", col, row);
  pinboard_invalidate_pin(pb, i);
}

static void pinboard_place_cell(pinboard_t *pb, int i, int cell)
{
  int rows;

  rows = pinboard_rows(pb);
  pinboard_place(pb, i, cell / rows, cell % rows);
}

/* add a pin for path, to be placed by the caller */
static result_t pinboard_add(pinboard_t *pb, const char *path)
{
  pin_t *pin;

  if (array_grow((void **) &pb->pins, sizeof(*pb->pins), pb->npins,
                 &pb->allocated, 1, 8))
    return result_OOM;

  pin = &pb->pins[pb->npins++];
  memset(pin, 0, sizeof(*pin));
  snprintf(pin->path, sizeof(pin->path), "%s", path);

  /* a file that cannot be read now is pinned as a plain file */
  pin->is_dir = path_is_dir(path);
  pin->type   = pin->is_dir ? filetype_DATA : filetype_from_path(path);

  return result_OK;
}

/* the index of the pin for path, or npins if there is none */
static int pinboard_find(const pinboard_t *pb, const char *path)
{
  int i;

  for (i = 0; i < pb->npins; i++)
    if (strcmp(pb->pins[i].path, path) == 0)
      break;

  return i;
}

/* ----------------------------------------------------------------------- */

/* whether path survives a trip through the pins file, whose lines are
 * trimmed: no line breaks, and no space at the end */
static int pinboard_can_save(const char *path)
{
  size_t len;

  len = strlen(path);

  return len > 0 && !isspace((unsigned char) path[len - 1]) &&
         strpbrk(path, "\r\n") == NULL;
}

/* Write the pins to the pins file, in pinning order. Called after every
 * change to them. The first failure in a session shows an error report. */
static void pinboard_save(pinboard_t *pb)
{
  static int     reported;

  result_t       rc;
  const char    *path;
  keyval_pair_t *pairs;
  int            npairs;
  int            i;

  path = choices_file_path(PINBOARD_FILE);
  if (path == NULL)
    return;

  pairs = malloc((size_t) MAX(pb->npins, 1) * sizeof(*pairs));
  if (pairs == NULL)
  {
    rc = result_OOM;
    goto failure;
  }

  npairs = 0;
  for (i = 0; i < pb->npins; i++)
  {
    if (!pinboard_can_save(pb->pins[i].path))
    {
      logf_warning("pinboard: cannot save pin \"%s\"", pb->pins[i].path);
      continue;
    }

    pairs[npairs].key     = pb->pins[i].key;
    pairs[npairs].value   = pb->pins[i].path;
    pairs[npairs].comment = NULL;
    npairs++;
  }

  rc = keyval_write(path, "Wuss pinned files: column,row = path", pairs,
                    npairs);
  free(pairs);
  if (rc == result_OK)
    return;

failure:
  logf_error("pinboard: cannot save \"%s\" (%s)", path,
             wuss_result_string(rc));
  if (!reported)
  {
    reported = 1;
    (void) wuss_error_report(pb->wuss, NULL, "Pinboard",
                             "Cannot save the pinned files",
                             wuss_ERROR_KIND_ERROR, wuss_ERROR_BUTTONS_OK,
                             NULL, NULL);
  }
}

/* keyval_fn: opaque is the pinboard_t */
static result_t pinboard_load_pair(const char *key,
                                   const char *value,
                                   int         line,
                                   void       *opaque)
{
  result_t    rc;
  pinboard_t *pb;
  int         col, row;
  char        end;

  pb = opaque;

  if (sscanf(key, "%d,%d%c", &col, &row, &end) != 2 ||
      col < 0 || col > PINBOARD_MAX_POS ||
      row < 0 || row > PINBOARD_MAX_POS ||
      value[0] == '\0' || strlen(value) >= DPTLIB_MAXPATH ||
      pinboard_find(pb, value) < pb->npins)
  {
    logf_warning("pinboard: line %d: bad pin \"%s\"", line, key);
    return result_OK;
  }

  rc = pinboard_add(pb, value);
  if (rc != result_OK)
    return rc;

  /* not moved onto the screen: a full screen start is still small now, and
   * grows later */
  pinboard_place(pb, pb->npins - 1, col, row);

  return result_OK;
}

static void pinboard_load_bad(int line, void *opaque)
{
  NOT_USED(opaque);

  logf_warning("pinboard: line %d: not a pin", line);
}

/* restore the pins saved by an earlier session */
static void pinboard_load(pinboard_t *pb)
{
  const char *path;

  path = choices_file_path(PINBOARD_FILE);
  if (path != NULL)
    (void) keyval_read(path, pinboard_load_pair, pinboard_load_bad, pb);
}

/* ----------------------------------------------------------------------- */

/* Pin path in cell, or the first free cell for -1. A path already pinned
 * moves there instead of being pinned twice. */
static result_t pinboard_pin(pinboard_t *pb, const char *path, int cell)
{
  result_t rc;
  int      i;

  i = pinboard_find(pb, path);
  if (i == pb->npins)
  {
    rc = pinboard_add(pb, path);
    if (rc != result_OK)
      return rc;
  }

  pinboard_place_cell(pb, i, pinboard_free_cell(pb, MAX(cell, 0), i));
  pinboard_save(pb);

  return result_OK;
}

/* unpin the selected pins; their files are left alone */
static void pinboard_remove_selection(pinboard_t *pb)
{
  int i, j;

  j = 0;
  for (i = 0; i < pb->npins; i++)
  {
    if (pb->pins[i].selected)
      pinboard_invalidate_pin(pb, i);
    else
      pb->pins[j++] = pb->pins[i];
  }
  pb->npins = j;
  pinboard_save(pb);
}

/* move every pin, in pinning order, into the first cells */
static void pinboard_tidy(pinboard_t *pb)
{
  int i;

  for (i = 0; i < pb->npins; i++)
    pinboard_place_cell(pb, i, i);
  pinboard_save(pb);
}

/* as Filing does: a directory goes to the Filer, a file to whichever app
 * claims its DataOpen */
static void pinboard_open(pinboard_t *pb, int i)
{
  const pin_t     *pin;
  wuss_data_open_t open;

  pin = &pb->pins[i];
  if (pin->is_dir)
  {
    (void) wuss_send(pb->task, NULL, wuss_MESSAGE_FILER_OPEN_DIR,
                     pin->path, strlen(pin->path) + 1, 0);
    return;
  }

  open.filetype = pin->type;
  snprintf(open.path, sizeof(open.path), "%s", pin->path);
  (void) wuss_send_recorded(pb->task, NULL, wuss_MESSAGE_DATA_OPEN,
                            &open, sizeof(open), 0, NULL);
}

/* as Filing does: a DataOpen no running app claimed starts the app for its
 * type and is sent once more; if there is none, or the second send bounced
 * too, nothing opens the file */
static void pinboard_open_bounced(pinboard_t *pb, const wuss_message_t *msg)
{
  if (msg->action != wuss_MESSAGE_DATA_OPEN)
    return;

  if (msg->my_ref != pb->open_retry &&
      tasks_run_type(((const wuss_data_open_t *) msg->data)->filetype) ==
        result_OK)
  {
    (void) wuss_send_recorded(pb->task, NULL,
                              wuss_MESSAGE_DATA_OPEN, msg->data, msg->size,
                              0, &pb->open_retry);
    return;
  }

  pb->open_retry = 0;
  (void) wuss_error_report(pb->wuss, "file_unk", "Pinboard",
                           "No application to open this file",
                           wuss_ERROR_KIND_ERROR, wuss_ERROR_BUTTONS_OK,
                           NULL, NULL);
}

#ifdef WUSS_ICONBAR
/* as Filing does: fill the Open with submenu with a row for each app that
 * can open every selected file, directories skipped. Returns the number of
 * rows. */
static int pinboard_open_with_fill(pinboard_t *pb)
{
  filetype_t types[FILING_OPEN_WITH_TYPES];
  int        ntypes;
  int        i;

  ntypes = 0;
  for (i = 0; i < pb->npins; i++)
    if (pb->pins[i].selected && !pb->pins[i].is_dir &&
        !filing_open_with_add_type(types, &ntypes, pb->pins[i].type))
    {
      ntypes = 0; /* too many */
      break;
    }

  return filing_open_with_fill(types, ntypes, pb->open_with_items,
                               &pb->open_with_menu);
}

/* open every selected file in the app on Open with's row */
static void pinboard_open_with(pinboard_t *pb, int row)
{
  const char *name;
  int         i;

  if (row < 0 || row >= pb->open_with_menu.nitems)
    return;

  name = pb->open_with_items[row].text;
  for (i = 0; i < pb->npins; i++)
    if (pb->pins[i].selected && !pb->pins[i].is_dir)
      (void) tasks_open_with(name, pb->pins[i].path);
}
#endif

/* open a Filer window on the directory holding each selected pin. A root pin
 * has no such directory, so is skipped. */
static void pinboard_reveal_selection(pinboard_t *pb)
{
  int  i;
  char dir[DPTLIB_MAXPATH];

  for (i = 0; i < pb->npins; i++)
    if (pb->pins[i].selected && path_parent(pb->pins[i].path, dir, sizeof(dir)))
      (void) wuss_send(pb->task, NULL, wuss_MESSAGE_FILER_OPEN_DIR,
                       dir, strlen(dir) + 1, 0);
}

/* ----------------------------------------------------------------------- */

static void pinboard_drop_scaled(pinboard_t *pb)
{
  bitmap_destroy(NULL, pb->scaled);
  pb->scaled = NULL;
}

/* hand wuss the backdrop paint. wuss's own centred image is not dithered, so
 * pinboard_redraw draws the image in every mode, over the fill. */
static void pinboard_apply(pinboard_t *pb)
{
  wuss_backdrop_t backdrop;

  pinboard_drop_scaled(pb);

  backdrop       = pb->backdrop;
  backdrop.image = NULL;
  (void) wuss_set_backdrop(pb->wuss, &backdrop);
  wuss_window_invalidate_visible(pb->window);
}

static void pinboard_drop_image(pinboard_t *pb)
{
  if (!pb->have_image)
    return;

  free(pb->image.base);
  pb->have_image = 0;
  pb->image_mode = PINBOARD_IMAGE_NONE;
}

static result_t pinboard_set_image(pinboard_t *pb, const char *path)
{
  result_t rc;
  bitmap_t image;

  rc = bitmap_load_deep(NULL, &image, path, pixelfmt_rgba8888);
  if (rc != result_OK)
    return rc;

  pinboard_drop_image(pb);

  pb->image      = image;
  pb->have_image = 1;
  pb->image_mode = PINBOARD_IMAGE_CENTRE;
  pinboard_apply(pb);

  return result_OK;
}

/* ----------------------------------------------------------------------- */

static const bitmap_t *pinboard_glyph(const pinboard_t *pb, const pin_t *pin)
{
  if (pin->is_dir)
    return pb->glyph_dir;

  return task_file_glyph(pb->task, pin->type.riscos);
}

/* the glyph centred at the top of the cell, the leafname below it in a
 * lozenge drawn as a Grid view's selected label is, always present so that it
 * reads against the backdrop; a name too wide for the cell ends in an
 * ellipsis. All clipped to the cell. */
static void pinboard_draw_pin(pinboard_t  *pb,
                              screen_t    *scr,
                              const pin_t *pin)
{
  box_t           cell, clip, saved;
  const bitmap_t *glyph;
  bmfont_t       *font;
  const colour_t *palette;
  colour_t        fg, bg;
  const char     *leaf;
  int             len, height, ascent, end_w, avail, truncated, capsule_w, x, y;
  bmfont_width_t  w, ellipsis_w;
  point_t         pos, end;

  cell = pinboard_pin_box(pb, pin);
  if (box_intersection(&scr->clip, &cell, &clip))
    return;

  saved     = scr->clip;
  scr->clip = clip;

  glyph = pinboard_glyph(pb, pin);
  if (glyph != NULL)
    screen_copy_bitmap(scr, cell.x0 + (PINBOARD_CELL_W - glyph->size.w) / 2,
                       cell.y0 + PINBOARD_PAD, glyph);

  font = wuss_get_font(pb->wuss);
  if (font != NULL)
  {
    palette = wuss_get_palette(pb->wuss, NULL);
    fg      = palette[pin->selected ? pb->label_accent : pb->label_fg];
    bg      = palette[pin->selected ? pb->label_fg : pb->label_bg];

    leaf = path_leaf(pin->path);
    len  = (int) strlen(leaf);
    bmfont_get_info(font, NULL, &height, &ascent, NULL);
    end_w = height / 2;
    avail = PINBOARD_CELL_W - 2 * PINBOARD_PAD - 2 * end_w;

    (void) wuss_text_measure(pb->wuss, wuss_FONT_SLOT_REGULAR, leaf, len,
                             INT_MAX, NULL, &w);
    truncated = (int) w > avail;
    if (truncated)
    {
      (void) wuss_text_measure(pb->wuss, wuss_FONT_SLOT_REGULAR,
                               PINBOARD_ELLIPSIS,
                               (int) strlen(PINBOARD_ELLIPSIS), INT_MAX, NULL,
                               &ellipsis_w);
      (void) wuss_text_measure(pb->wuss, wuss_FONT_SLOT_REGULAR, leaf, len,
                               (bmfont_width_t) MAX(avail - (int) ellipsis_w,
                                                    0),
                               &len, &w);
      w += ellipsis_w;
    }

    capsule_w = (int) w + 2 * end_w;
    x         = cell.x0 + (PINBOARD_CELL_W - capsule_w) / 2;
    y         = cell.y1 - PINBOARD_PAD - height;
    screen_fill_rounded_rect(scr, x - 2, y - 2,
                             SIZE2D(capsule_w + 4, height + 4), end_w - 1, bg);

    pos.x = x + end_w;
    pos.y = y + ascent;
    (void) wuss_text_draw(pb->wuss, wuss_FONT_SLOT_REGULAR, scr, leaf, len, fg,
                          bg, &pos, &end);
    if (truncated)
      (void) wuss_text_draw(pb->wuss, wuss_FONT_SLOT_REGULAR, scr,
                            PINBOARD_ELLIPSIS,
                            (int) strlen(PINBOARD_ELLIPSIS), fg, bg, &end,
                            NULL);
  }

  scr->clip = saved;
}

/* nonzero if actor a draws over actor b: a deeper layer, or the same one
 * and lower down the screen */
static int pinboard_actor_over(const actor_t *a, const actor_t *b)
{
  if (a->depth != b->depth)
    return a->depth > b->depth;

  return a->pos.y + a->bitmap->size.h > b->pos.y + b->bitmap->size.h;
}

/* Fill order with the shown actors' slots, furthest first, and return how
 * many. Insertion sort: there are few actors and they move little between
 * frames. Equals keep slot order. */
static int pinboard_actor_order(const pinboard_t *pb,
                                int               order[PINBOARD_MAX_ACTORS])
{
  int n;
  int i, j;

  n = 0;
  for (i = 0; i < PINBOARD_MAX_ACTORS; i++)
  {
    if (pb->actors[i].owner == NULL || i == pb->actor_drag)
      continue;
    for (j = n; j > 0 &&
         pinboard_actor_over(&pb->actors[order[j - 1]], &pb->actors[i]); j--)
      order[j] = order[j - 1];
    order[j] = i;
    n++;
  }

  return n;
}

static void pinboard_redraw(pinboard_t *pb, const wuss_event_t *event)
{
  screen_t       *scr;
  size2d_t        screen;
  int             i;
  int             order[PINBOARD_MAX_ACTORS];
  int             n;
  const colour_t *palette;

  scr = event->data.redraw.scr;
  wuss_get_screen_size(pb->wuss, &screen);

  if (pb->have_image && pb->image_mode == PINBOARD_IMAGE_CENTRE)
    (void) screen_copy_bitmap_dithered(scr,
                                       (screen.w - pb->image.size.w) / 2,
                                       (screen.h - pb->image.size.h) / 2,
                                       &pb->image, pb->dithering);

  if (pb->have_image && pb->image_mode == PINBOARD_IMAGE_TILE)
    (void) screen_copy_bitmap_tiled_dithered(scr, event->data.redraw.content,
                                             &pb->image, POINT(0, 0),
                                             pb->dithering);

  if (pb->have_image && pb->image_mode == PINBOARD_IMAGE_SCALE)
  {
    if (pb->scaled == NULL)
      (void) bitmap_resize(NULL, &pb->image, screen, bitmap_resample_BILINEAR,
                           0, &pb->scaled);
    if (pb->scaled != NULL)
      (void) screen_copy_bitmap_dithered(scr, 0, 0, pb->scaled,
                                         pb->dithering);
  }

  for (i = 0; i < pb->npins; i++)
    pinboard_draw_pin(pb, scr, &pb->pins[i]);

  n = pinboard_actor_order(pb, order);
  for (i = 0; i < n; i++)
    (void) screen_copy_bitmap(scr, pb->actors[order[i]].pos.x,
                              pb->actors[order[i]].pos.y,
                              pb->actors[order[i]].bitmap);

  palette = wuss_get_palette(pb->wuss, NULL);
  wuss_rubberband_draw(&pb->band, event, palette[pb->label_fg]);
}

/* ----------------------------------------------------------------------- */

/* the band is released: select every pin it touches */
static void pinboard_band_end(pinboard_t *pb)
{
  int   i;
  box_t box, clipped;

  wuss_rubberband_end(&pb->band, pb->window);

  for (i = 0; i < pb->npins; i++)
  {
    box = pinboard_pin_box(pb, &pb->pins[i]);
    if (!box_intersection(&pb->band.box, &box, &clipped))
      pinboard_select(pb, i, 1);
  }
}

static void pinboard_drag_maybe(pinboard_t *pb, point_t p)
{
  result_t        rc;
  const pin_t    *pin;
  const bitmap_t *glyph;
  point_t         at;

  if (!wuss_drag_past_threshold(pb->wuss, pb->press_point, p))
    return;

  pin         = &pb->pins[pb->press];
  pb->hotspot = POINT(pb->press_point.x - pin->pos.x,
                      pb->press_point.y - pin->pos.y);

  glyph = pinboard_glyph(pb, pin);
  if (glyph != NULL)
  {
    at = POINT(pb->hotspot.x - (PINBOARD_CELL_W - glyph->size.w) / 2,
               pb->hotspot.y - PINBOARD_PAD);
    rc = wuss_drag_start_bitmap(pb->window, glyph, at);
  }
  else
  {
    rc = wuss_drag_start(pb->window,
                         SIZE2D(PINBOARD_CELL_W, PINBOARD_CELL_H(pb->wuss)),
                         pb->hotspot);
  }

  /* an ADJUST press may have deselected the pin, but a drag takes the whole
   * selection */
  if (rc == result_OK)
    pinboard_select(pb, pb->press, 1);

  pb->drag  = rc == result_OK ? pb->press : -1;
  pb->press = -1;
}

/* Describe the selected pins for a wuss_MESSAGE_FILER_SELECTION, as Filing
 * describes its selection: their screen box and grid range, and in count
 * the pins, each of which is offered. */
static void pinboard_describe_selection(const pinboard_t       *pb,
                                        wuss_filer_selection_t *sel)
{
  int   rows;
  int   i;
  box_t box;
  int   cell;

  rows = pinboard_rows(pb);

  memset(sel, 0, sizeof(*sel));
  box_reset(&sel->box);
  sel->item = SIZE2D(PINBOARD_CELL_W, PINBOARD_CELL_H(pb->wuss));
  sel->col0 = INT_MAX;
  sel->row0 = INT_MAX;
  sel->col1 = -1;
  sel->row1 = -1;

  for (i = 0; i < pb->npins; i++)
  {
    if (!pb->pins[i].selected)
      continue;

    box  = pinboard_pin_box(pb, &pb->pins[i]);
    cell = pinboard_cell_at(pb, pb->pins[i].pos);
    box_union(&sel->box, &box, &sel->box);
    sel->col0 = MIN(sel->col0, cell / rows);
    sel->row0 = MIN(sel->row0, cell % rows);
    sel->col1 = MAX(sel->col1, cell / rows);
    sel->row1 = MAX(sel->row1, cell % rows);
    sel->count++;
  }
}

int pinboard_is_window(const wuss_window_t *window)
{
  return g_pinboard != NULL && g_pinboard->window == window;
}

/* Once a frame: show what a drop here would do to the dragged pin.
 * ponytail: the dragged pin speaks for the rest of the selection, as in
 * Filing */
static void pinboard_drag_tick(pinboard_t *pb)
{
  const wuss_window_t *over;
  const pin_t         *pin;
  wuss_pointer_shape_t shape;

  if (pb->drag < 0 || pb->drag >= pb->npins || !wuss_is_dragging(pb->wuss))
    return;

  over = wuss_get_pointer_window(pb->wuss);
  pin  = &pb->pins[pb->drag];
  if (over == NULL)
    shape = wuss_POINTER_SHAPE_NO_ENTRY;
  else if (over == pb->window)
    shape = wuss_POINTER_SHAPE_ARROW; /* moves the pin: the drag's own grab */
#ifdef WUSS_ICONBAR
  else if (filing_takes_drop(over))
    shape = filing_load_shape(over, pin->path);
#endif
  else
    shape = taskapp_drop_shape(over, pin->type, pin->is_dir);

  wuss_window_set_pointer(pb->window, shape);
}

/* a pin dragged onto the backdrop moves to the cell it was dropped on; onto
 * any other window it is offered to that window as a DataLoad, as a file
 * dragged from Filing is. A Filer window copies the file in, as the Filer's
 * icon bar icon does into the root, and the pin stays. A selected pin takes
 * the rest of the selection with it, after a wuss_MESSAGE_FILER_SELECTION. */
static void pinboard_drag_end(pinboard_t *pb, const wuss_event_t *event)
{
  int                    i;
  point_t                p;
  wuss_msg_target_t      target;
  wuss_filer_selection_t sel;
  int                    j;

  i        = pb->drag;
  pb->drag = -1;
  if (i < 0 || i >= pb->npins || event->data.drag_end.cancelled ||
      event->data.drag_end.drop == NULL)
    return;

  if (event->data.drag_end.drop == pb->window)
  {
    wuss_get_pointer(pb->wuss, &p);
    p = POINT(p.x - pb->hotspot.x + PINBOARD_CELL_W / 2,
              p.y - pb->hotspot.y + PINBOARD_CELL_H(pb->wuss) / 2);
    pinboard_place_cell(pb, i,
                        pinboard_free_cell(pb, pinboard_cell_at(pb, p), i));
    pinboard_save(pb);
    return;
  }

  target.window = event->data.drag_end.drop;
  target.icon   = event->data.drag_end.drop_icon;

  if (!pb->pins[i].selected)
  {
    (void) wuss_send_to(pb->task, &target, wuss_MESSAGE_DATA_LOAD,
                        pb->pins[i].path, strlen(pb->pins[i].path) + 1, 0);
    return;
  }

  pinboard_describe_selection(pb, &sel);
  (void) wuss_send_to(pb->task, &target, wuss_MESSAGE_FILER_SELECTION, &sel,
                      sizeof(sel), 0);

  for (j = 0; j < pb->npins; j++)
    if (pb->pins[j].selected)
      (void) wuss_send_to(pb->task, &target, wuss_MESSAGE_DATA_LOAD,
                          pb->pins[j].path, strlen(pb->pins[j].path) + 1, 0);
}

/* ----------------------------------------------------------------------- */

static box_t pinboard_actor_box(const actor_t *a)
{
  box_t box = BOX_POS_SIZE(a->pos.x, a->pos.y, a->bitmap->size.w,
                           a->bitmap->size.h);

  return box;
}

static void pinboard_invalidate_actor(pinboard_t *pb, int i)
{
  box_t box;

  box = pinboard_actor_box(&pb->actors[i]);
  wuss_window_invalidate(pb->window, &box);
}

/* the slot holding owner's actor id, or -1 */
static int pinboard_actor_find(const pinboard_t  *pb,
                               const wuss_task_t *owner,
                               int                id)
{
  int i;

  for (i = 0; i < PINBOARD_MAX_ACTORS; i++)
    if (pb->actors[i].owner == owner && pb->actors[i].id == id)
      return i;

  return -1;
}

/* the topmost shown actor under screen point p, or -1
 * ponytail: hits the bitmap's box, transparent corners included; test the
 * pixel's alpha if actors get odd shapes */
static int pinboard_actor_hit(const pinboard_t *pb, point_t p)
{
  int   order[PINBOARD_MAX_ACTORS];
  int   i;
  box_t box;

  for (i = pinboard_actor_order(pb, order) - 1; i >= 0; i--)
  {
    box = pinboard_actor_box(&pb->actors[order[i]]);
    if (box_contains_point(&box, p.x, p.y))
      return order[i];
  }

  return -1;
}

static void pinboard_actor_remove(pinboard_t *pb, int i)
{
  if (i != pb->actor_drag)
    pinboard_invalidate_actor(pb, i);

  pb->actors[i].owner = NULL;
  if (pb->actor_press == i)
    pb->actor_press = -1;
  if (pb->actor_drag == i)
    pb->actor_drag = -1; /* its DRAG_END then finds nothing to drop */
}

/* a wuss_MESSAGE_PINBOARD_ACTOR from owner */
static void pinboard_actor_message(pinboard_t                  *pb,
                                   const wuss_task_t           *owner,
                                   const wuss_pinboard_actor_t *msg)
{
  int i;

  i = pinboard_actor_find(pb, owner, msg->id);

  if (msg->op == wuss_PINBOARD_ACTOR_REMOVE)
  {
    if (i >= 0)
      pinboard_actor_remove(pb, i);
    return;
  }

  if (msg->bitmap == NULL)
    return;

  if (i < 0)
  {
    for (i = 0; i < PINBOARD_MAX_ACTORS; i++)
      if (pb->actors[i].owner == NULL)
        break;
    if (i == PINBOARD_MAX_ACTORS)
      return; /* full: the actor just isn't shown */
  }
  else if (i != pb->actor_drag)
  {
    pinboard_invalidate_actor(pb, i);
  }

  pb->actors[i].owner  = owner;
  pb->actors[i].id     = msg->id;
  pb->actors[i].bitmap = msg->bitmap;
  pb->actors[i].pos    = msg->pos;
  pb->actors[i].depth  = msg->depth;

  if (i != pb->actor_drag)
    pinboard_invalidate_actor(pb, i);
}

/* broadcast an actor event about actor i: ref heads a payload of size
 * bytes, the rest of it filled in by the caller */
static void pinboard_actor_send(pinboard_t                *pb,
                                int                        i,
                                int                        action,
                                wuss_pinboard_actor_ref_t *ref,
                                size_t                     size)
{
  ref->owner = pb->actors[i].owner;
  ref->id    = pb->actors[i].id;
  (void) wuss_send(pb->task, NULL, action, ref, size, 0);
}

/* a SELECT or ADJUST press on actor i: tell its owner */
static void pinboard_actor_click(pinboard_t   *pb,
                                 int           i,
                                 wuss_button_t button,
                                 point_t       p)
{
  wuss_pinboard_actor_click_t click;

  click.button = button;
  click.point  = p;
  pinboard_actor_send(pb, i, wuss_MESSAGE_PINBOARD_ACTOR_CLICK,
                      &click.actor, sizeof(click));
}

static void pinboard_actor_drag_maybe(pinboard_t *pb, point_t p)
{
  int            i;
  const actor_t *a;

  if (!wuss_drag_past_threshold(pb->wuss, pb->press_point, p))
    return;

  i               = pb->actor_press;
  pb->actor_press = -1;
  a               = &pb->actors[i];
  pb->hotspot     = POINT(pb->press_point.x - a->pos.x,
                          pb->press_point.y - a->pos.y);

  if (wuss_drag_start_bitmap(pb->window, a->bitmap,
                             pb->hotspot) != result_OK)
    return;

  pinboard_invalidate_actor(pb, i); /* hidden while its image is dragged */
  pb->actor_drag = i;
}

/* an actor drag ended: show it where it was dropped, or where it was if
 * cancelled, and tell its owner */
static void pinboard_actor_drag_end(pinboard_t         *pb,
                                    const wuss_event_t *event)
{
  int                        i;
  point_t                    p;
  wuss_pinboard_actor_drop_t drop;

  i              = pb->actor_drag;
  pb->actor_drag = -1;

  if (!event->data.drag_end.cancelled)
  {
    wuss_get_pointer(pb->wuss, &p);
    pb->actors[i].pos = POINT(p.x - pb->hotspot.x, p.y - pb->hotspot.y);
  }
  pinboard_invalidate_actor(pb, i);

  drop.pos       = pb->actors[i].pos;
  drop.cancelled = event->data.drag_end.cancelled;
  pinboard_actor_send(pb, i, wuss_MESSAGE_PINBOARD_ACTOR_DROP, &drop.actor,
                      sizeof(drop));
}

/* ----------------------------------------------------------------------- */

/* the first selected PNG or JPEG pin, which Image > Centre, Tile and Scale
 * take as the backdrop image, or -1 */
static int pinboard_selected_image(const pinboard_t *pb)
{
  int i;

  for (i = 0; i < pb->npins; i++)
    if (pb->pins[i].selected && !pb->pins[i].is_dir &&
        bitmap_loads_filetype(pb->pins[i].type.riscos))
      return i;

  return -1;
}

/* label the selection row for what is selected, as Filing does: "File 'leaf'"
 * or "Dir. 'leaf'" for a single pin, else "Selection" */
static void pinboard_label_selection(pinboard_t *pb, int nselected)
{
  const pin_t *pin;
  int          i;

  pin = NULL;
  if (nselected == 1)
    for (i = 0; pin == NULL && i < pb->npins; i++)
      if (pb->pins[i].selected)
        pin = &pb->pins[i];

  if (pin != NULL)
    snprintf(pb->sel_text, sizeof(pb->sel_text), "%s '%s'",
             pin->is_dir ? "Dir." : "File", path_leaf(pin->path));
  else
    snprintf(pb->sel_text, sizeof(pb->sel_text), "Selection");

  wuss_menu_set_item_text_live(pb->menu_handle, &pb->menu,
                               PINBOARD_MENU_SELECTION, pb->sel_text);
}

/* label, shade and tick the rows to match the Pinboard, in the descriptions
 * for the next open and in place on any level now open, as an ADJUST pick
 * leaves the menu open */
static void pinboard_menu_update(pinboard_t *pb)
{
  wuss_menu_handle_t h;
  int                i, set, nselected, no_image;

  h   = pb->menu_handle;
  set = pb->npins == 0;
  wuss_menu_disable_item_live(h, &pb->menu, PINBOARD_MENU_SELECT_ALL, set);
  wuss_menu_disable_item_live(h, &pb->menu, PINBOARD_MENU_TIDY, set);

  nselected = pinboard_nselected(pb);
  pinboard_label_selection(pb, nselected);
  set = nselected == 0;
  wuss_menu_disable_item_live(h, &pb->menu, PINBOARD_MENU_SELECTION, set);
  wuss_menu_disable_item_live(h, &pb->menu, PINBOARD_MENU_CLEAR_SELECTION,
                              set);
  for (i = 0; i < PINBOARD_SEL__LIMIT; i++)
    wuss_menu_disable_item_live(h, &pb->sel_menu, i, set);
#ifdef WUSS_ICONBAR
  set = pinboard_open_with_fill(pb) == 0;
#else
  set = 1; /* the list of apps is Filing's */
#endif
  wuss_menu_disable_item_live(h, &pb->sel_menu, PINBOARD_SEL_OPEN_WITH, set);

  wuss_menu_disable_item_live(h, &pb->bd_menu, PINBOARD_BD_CLEAR,
                              pb->image_mode == PINBOARD_IMAGE_NONE);

  for (i = 0; i < (int) NELEMS(pinboard_patterns); i++)
    wuss_menu_tick_item_live(h, &pb->pattern_menu, i,
                             pb->backdrop.fill.pattern ==
                             pinboard_patterns[i].pattern);

  no_image = !pb->have_image && pinboard_selected_image(pb) < 0;
  for (i = 0; i < PINBOARD_IMAGE__LIMIT; i++)
  {
    wuss_menu_tick_item_live(h, &pb->image_menu, i, i == pb->image_mode);
    wuss_menu_disable_item_live(h, &pb->image_menu, i,
                                i != PINBOARD_IMAGE_NONE && no_image);
  }
}

static result_t pinboard_menu_open(pinboard_t *pb)
{
  pinboard_menu_update(pb);
  return wuss_menu_open_at_pointer(pb->task, &pb->menu, &pb->menu_handle);
}

static result_t pinboard_menu_select(pinboard_t         *pb,
                                     const wuss_event_t *event)
{
  result_t           rc;
  const wuss_menu_t *menu;
  int                index, pin;
  wuss_colour_t      colour;

  menu  = event->data.menu_select.menu;
  index = event->data.menu_select.index;

  if (wuss_colourmenu_selected(pb->wuss, event, &colour))
  {
    if (colour != wuss_NO_BACKGROUND)
    {
      pb->backdrop.fill.colour = colour;
      pinboard_apply(pb);
    }
    return result_OK;
  }

  if (menu == &pb->display.dithering)
  {
    pb->dithering = displaymenu_select(&pb->display, pb->menu_handle, index);
    wuss_window_invalidate_visible(pb->window);
    return result_OK;
  }

  if (menu == &pb->pattern_menu)
  {
    pb->backdrop.fill.pattern = pinboard_patterns[index].pattern;
    if (pb->backdrop.fill.pattern_bg == wuss_NO_BACKGROUND)
      pb->backdrop.fill.pattern_bg = pb->label_bg;
    pinboard_apply(pb);
    return result_OK;
  }

  if (menu == &pb->image_menu)
  {
    /* a selected image pin replaces the image; a drop with SHIFT sets one
     * too */
    pin = pinboard_selected_image(pb);
    if (index != PINBOARD_IMAGE_NONE && pin >= 0)
    {
      rc = pinboard_set_image(pb, pb->pins[pin].path);
      if (rc != result_OK)
        return rc;
    }
    if (index != PINBOARD_IMAGE_NONE && !pb->have_image)
      return result_OK;
    pb->image_mode = index;
    pinboard_apply(pb);
    return result_OK;
  }

  if (wuss_menu_select_is(event, &pb->bd_menu, PINBOARD_BD_CLEAR))
  {
    pb->image_mode = PINBOARD_IMAGE_NONE;
    pb->backdrop   = pb->initial;
    pinboard_apply(pb);
    pinboard_drop_image(pb);
    return result_OK;
  }

#ifdef WUSS_ICONBAR
  if (menu == &pb->open_with_menu)
  {
    pinboard_open_with(pb, index);
    return result_OK;
  }
#endif

  if (wuss_menu_select_is(event, &pb->sel_menu, PINBOARD_SEL_REVEAL))
  {
    pinboard_reveal_selection(pb);
    return result_OK;
  }

  if (wuss_menu_select_is(event, &pb->sel_menu, PINBOARD_SEL_REMOVE))
  {
    pinboard_remove_selection(pb);
    return result_OK;
  }

  if (menu != &pb->menu)
    return result_OK;

  switch (index)
  {
  case PINBOARD_MENU_SELECT_ALL:
    pinboard_select_all(pb, 1);
    break;

  case PINBOARD_MENU_CLEAR_SELECTION:
    pinboard_select_all(pb, 0);
    break;

  case PINBOARD_MENU_TIDY:
    pinboard_tidy(pb);
    break;

  default:
    break;
  }

  return result_OK;
}

/* ----------------------------------------------------------------------- */

/* forget any press on a pin or an actor: it can no longer become a drag */
static void pinboard_press_clear(pinboard_t *pb)
{
  pb->press       = -1;
  pb->actor_press = -1;
}

static result_t pinboard_mouse(pinboard_t *pb, const wuss_event_t *event)
{
  point_t       p;
  wuss_button_t button;
  int           i;
  int           a;

  p      = event->data.mouse.point;
  button = event->data.mouse.button;

  switch (event->data.mouse.action)
  {
  case wuss_MOUSE_MOVE:
    /* hover moves carry no button state: only a captured move is a drag */
    if (!wuss_is_capturing(pb->wuss))
    {
      pinboard_press_clear(pb);
    }
    else if (pb->band.active)
    {
      wuss_rubberband_to(&pb->band, pb->window, p);
    }
    else if (pb->actor_press >= 0)
    {
      pinboard_actor_drag_maybe(pb, p);
    }
    else if (pb->press >= 0)
    {
      pinboard_drag_maybe(pb, p);
    }
    return result_OK;

  case wuss_MOUSE_UP:
    if (pb->band.active)
      pinboard_band_end(pb);
    pinboard_press_clear(pb);
    return result_OK;

  default:
    break;
  }

  i = pinboard_hit(pb, p);

  if (button & wuss_BUTTON_MENU)
  {
    /* as a Filer: MENU over a pin with nothing selected selects it */
    if (i >= 0 && pinboard_nselected(pb) == 0)
      pinboard_select(pb, i, 1);
    return pinboard_menu_open(pb);
  }

  if (!(button & (wuss_BUTTON_SELECT | wuss_BUTTON_ADJUST)))
    return result_OK;

  pb->press_point = p;

  /* actors sit over pins: a press on one is its owner's, not a selection */
  a = pinboard_actor_hit(pb, p);
  if (a >= 0)
  {
    pinboard_actor_click(pb, a, button, p);
    if (button & wuss_BUTTON_SELECT)
      pb->actor_press = a;
    return result_OK;
  }

  if (i < 0)
  {
    if (button & wuss_BUTTON_SELECT)
      pinboard_select_all(pb, 0);
    wuss_rubberband_start(&pb->band, pb->window, p);
    return result_OK;
  }

  pb->press = i;

  if (button & wuss_BUTTON_ADJUST)
  {
    pinboard_select(pb, i, !pb->pins[i].selected);
  }
  else if (!pb->pins[i].selected)
  {
    /* SELECT on a selected pin keeps the selection, so it can be dragged */
    pinboard_select_all(pb, 0);
    pinboard_select(pb, i, 1);
  }

  if (button & wuss_BUTTON_DOUBLE)
  {
    pinboard_select(pb, i, 0);
    pinboard_open(pb, i);
  }

  return result_OK;
}

static result_t pinboard_message(pinboard_t         *pb,
                                 wuss_window_t      *window,
                                 const wuss_event_t *event)
{
  const wuss_message_t *msg;
  char                  path[DPTLIB_MAXPATH];
  int                   cell;
  point_t               p;
  int                   i;

  msg = event->data.message;

  if (msg->action == wuss_MESSAGE_TASK_CLOSE_DOWN)
  {
    for (i = 0; i < PINBOARD_MAX_ACTORS; i++)
      if (pb->actors[i].owner == msg->sender)
        pinboard_actor_remove(pb, i);
    return result_OK;
  }

  if (msg->action == wuss_MESSAGE_PINBOARD_ACTOR)
  {
    if (msg->size != sizeof(wuss_pinboard_actor_t))
      return result_OK;
    pinboard_actor_message(pb, msg->sender,
                           (const wuss_pinboard_actor_t *) msg->data);
    return wuss_acknowledge(pb->task, msg);
  }

  if (msg->action != wuss_MESSAGE_PINBOARD_PIN &&
      (msg->action != wuss_MESSAGE_DATA_LOAD || window != pb->window))
    return result_OK; /* a DataSave is left to bounce: pins are references */

  snprintf(path, sizeof(path), "%.*s", (int) msg->size,
           (const char *) msg->data);
  if (path[0] == '\0')
    return result_OK;

  if (msg->action == wuss_MESSAGE_PINBOARD_PIN)
  {
    cell = -1;
  }
  else if (wuss_get_modifiers(pb->wuss) & wuss_KEY_MOD_SHIFT)
  {
    /* SHIFT and drop: an image becomes the backdrop instead of a pin */
    if (!bitmap_loads_filetype(filetype_from_path(path).riscos) ||
        pinboard_set_image(pb, path) != result_OK)
      return result_OK;
    return wuss_acknowledge(pb->task, msg);
  }
  else
  {
    wuss_get_pointer(pb->wuss, &p);
    cell = pinboard_cell_at(pb, p);
  }

  if (pinboard_pin(pb, path, cell) != result_OK)
    return result_OK;

  return wuss_acknowledge(pb->task, msg);
}

static void pinboard_destroy(pinboard_t *pb)
{
  if (g_pinboard == pb)
    g_pinboard = NULL;

  pinboard_drop_scaled(pb);
  pinboard_drop_image(pb);
  free(pb->pins);
  free(pb);
}

/* Take the label and backdrop colours from the live config again, after a
 * theme switch. The start-up image stays the one Clear goes back to. */
static void pinboard_take_colours(pinboard_t *pb)
{
  wuss_config_t   config;
  const bitmap_t *image;

  wuss_get_config(pb->wuss, &config);

  image                = pb->initial.image;
  pb->initial          = config.backdrop;
  pb->initial.image    = image;
  pb->backdrop         = config.backdrop;
  pb->label_fg         = config.button.fg;
  pb->label_bg         = config.body.window;
  pb->label_accent     = config.accent.colour;
}

static result_t pinboard_handle(wuss_window_t      *window,
                                const wuss_event_t *event,
                                void               *task_data)
{
  result_t    rc;
  pinboard_t *pb;

  pb = task_data;

  switch (event->kind)
  {
  case wuss_EVENT_REDRAW:
    pinboard_redraw(pb, event);
    return result_OK;

  case wuss_EVENT_MOUSE:
    return pinboard_mouse(pb, event);

  case wuss_EVENT_POINTER_EXIT:
    pinboard_press_clear(pb);
    return result_OK;

  case wuss_EVENT_RELAYOUT:
    /* a new screen size: the scaled image is remade at the next redraw */
    pinboard_drop_scaled(pb);
    wuss_window_invalidate_visible(pb->window);
    return result_OK;

  case wuss_EVENT_PALETTE:
    pinboard_take_colours(pb);
    wuss_window_invalidate_visible(pb->window);
    return result_OK;

  case wuss_EVENT_IDLE:
    pinboard_drag_tick(pb);
    return result_OK;

  case wuss_EVENT_DRAG_END:
    wuss_window_set_pointer(pb->window, wuss_POINTER_SHAPE_ARROW);
    if (pb->actor_drag >= 0)
      pinboard_actor_drag_end(pb, event);
    else
      pinboard_drag_end(pb, event);
    return result_OK;

  case wuss_EVENT_PRE_SUBMENU_OPEN:
    rc = wuss_colourmenu_open_rgb(pb->wuss, event, "Backdrop colour",
                                  wuss_get_palette(pb->wuss, NULL)
                                    [pb->backdrop.fill.colour]);
    return rc;

  case wuss_EVENT_MENU_SELECT:
    rc = pinboard_menu_select(pb, event);
    pinboard_menu_update(pb);
    return rc;

  case wuss_EVENT_MENU_CLOSED:
    pb->menu_handle = NULL;
    return result_OK;

  case wuss_EVENT_MESSAGE:
    return pinboard_message(pb, window, event);

  case wuss_EVENT_MESSAGE_BOUNCED:
    pinboard_open_bounced(pb, event->data.message);
    return result_OK;

  case wuss_EVENT_QUIT:
    pinboard_destroy(pb);
    return result_OK;

  default:
    return result_OK;
  }
}

/* ----------------------------------------------------------------------- */

static void pinboard_menus(pinboard_t *pb)
{
  int i;

  for (i = 0; i < (int) NELEMS(pinboard_patterns); i++)
    WUSS_MENU_ITEM(pb->pattern_items, i, pinboard_patterns[i].name,
                   wuss_MENU_ITEM_NONE);
  WUSS_MENU_TITLE(pb->pattern_menu, "Pattern", pb->pattern_items,
                  NELEMS(pb->pattern_items));

  WUSS_MENU_ITEM(pb->image_items, PINBOARD_IMAGE_NONE, "None",
                 wuss_MENU_ITEM_NONE);
  WUSS_MENU_ITEM(pb->image_items, PINBOARD_IMAGE_CENTRE, "Centre",
                 wuss_MENU_ITEM_NONE);
  WUSS_MENU_ITEM(pb->image_items, PINBOARD_IMAGE_TILE, "Tile",
                 wuss_MENU_ITEM_NONE);
  WUSS_MENU_ITEM(pb->image_items, PINBOARD_IMAGE_SCALE, "Scale",
                 wuss_MENU_ITEM_NONE);
  WUSS_MENU_TITLE(pb->image_menu, "Image", pb->image_items,
                  NELEMS(pb->image_items));

  /* the colour row's submenu is the shared colourmenu, opened per use */
  WUSS_MENU_ITEM_MENU(pb->bd_items, PINBOARD_BD_COLOUR, "Colours",
                      wuss_MENU_ITEM_PRE_OPEN |
                      wuss_MENU_ITEM_BORROWED_SUBMENU,
                      wuss_colourmenu_menu(pb->wuss));
  WUSS_MENU_ITEM_MENU(pb->bd_items, PINBOARD_BD_PATTERN, "Pattern",
                      wuss_MENU_ITEM_NONE, &pb->pattern_menu);
  WUSS_MENU_ITEM_MENU(pb->bd_items, PINBOARD_BD_IMAGE, "Image",
                      wuss_MENU_ITEM_NONE, &pb->image_menu);
  WUSS_MENU_ITEM(pb->bd_items, PINBOARD_BD_CLEAR, "Clear",
                 wuss_MENU_ITEM_DASHED);
  WUSS_MENU_TITLE(pb->bd_menu, "Backdrop", pb->bd_items,
                  NELEMS(pb->bd_items));

#ifdef WUSS_ICONBAR
  /* its rows are filled by pinboard_menu_update */
  WUSS_MENU_TITLE(pb->open_with_menu, "Open with", pb->open_with_items, 0);
  WUSS_MENU_ITEM_MENU(pb->sel_items, PINBOARD_SEL_OPEN_WITH, "Open with",
                      wuss_MENU_ITEM_NONE, &pb->open_with_menu);
#else
  WUSS_MENU_ITEM(pb->sel_items, PINBOARD_SEL_OPEN_WITH, "Open with",
                 wuss_MENU_ITEM_NONE);
#endif
  WUSS_MENU_ITEM(pb->sel_items, PINBOARD_SEL_REVEAL, "Reveal",
                 wuss_MENU_ITEM_NONE);
  WUSS_MENU_ITEM(pb->sel_items, PINBOARD_SEL_REMOVE, "Remove",
                 wuss_MENU_ITEM_NONE);
  WUSS_MENU_TITLE(pb->sel_menu, "Selection", pb->sel_items,
                  NELEMS(pb->sel_items));

  displaymenu_init(&pb->display, pb->dithering);

  WUSS_MENU_ITEM(pb->menu_items, PINBOARD_MENU_SELECT_ALL, "Select all",
                 wuss_MENU_ITEM_NONE);
  WUSS_MENU_ITEM(pb->menu_items, PINBOARD_MENU_CLEAR_SELECTION,
                 "Clear selection", wuss_MENU_ITEM_NONE);
  WUSS_MENU_ITEM_MENU(pb->menu_items, PINBOARD_MENU_DISPLAY, "Display",
                      wuss_MENU_ITEM_DASHED, &pb->display.menu);
  WUSS_MENU_ITEM_MENU(pb->menu_items, PINBOARD_MENU_BACKDROP, "Backdrop",
                      wuss_MENU_ITEM_NONE, &pb->bd_menu);
  WUSS_MENU_ITEM_MENU(pb->menu_items, PINBOARD_MENU_SELECTION, pb->sel_text,
                      wuss_MENU_ITEM_NONE, &pb->sel_menu);
  WUSS_MENU_ITEM(pb->menu_items, PINBOARD_MENU_TIDY, "Tidy",
                 wuss_MENU_ITEM_DASHED);
  WUSS_MENU_TITLE(pb->menu, "Pinboard", pb->menu_items,
                  NELEMS(pb->menu_items));
}

result_t pinboard_app_create(wuss_t *wuss)
{
  result_t         rc;
  pinboard_t      *pb;
  wuss_config_t    config;
  wuss_task_desc_t desc;
  box_t            box;

  if (g_pinboard != NULL)
    return result_OK;

  pb = calloc(1, sizeof(*pb));
  if (pb == NULL)
    return result_OOM;

  wuss_get_config(wuss, &config);

  pb->wuss         = wuss;
  pb->press        = -1;
  pb->drag         = -1;
  pb->actor_press  = -1;
  pb->actor_drag   = -1;
  pb->initial      = config.backdrop;
  pb->backdrop     = config.backdrop;
  pb->label_fg     = config.button.fg;
  pb->label_bg     = config.body.window;
  pb->label_accent = config.accent.colour;
  pb->dithering    = screen_DITHER_BLUE_NOISE;

  pinboard_menus(pb);

  desc.handle    = pinboard_handle;
  desc.task_data = pb;
  desc.name      = "Pinboard";
  rc = wuss_task_create(wuss, &desc, &pb->task);
  if (rc != result_OK)
  {
    free(pb);
    return rc;
  }

  pb->glyph_dir = wuss_task_iconpool_find(pb->task, "file_dir");

  /* wuss sizes the backdrop window to the screen; the box is ignored */
  box = (box_t) BOX_POS_SIZE(0, 0, 1, 1);
  rc  = wuss_window_create(pb->task, &box, NULL, wuss_WINDOW_BACKDROP,
                           wuss_NO_BACKDROP, SIZE2D(1, 1), SIZE2D(1, 1),
                           &pb->window);
  if (rc != result_OK)
  {
    wuss_task_destroy(pb->task); /* its QUIT frees pb */
    return rc;
  }

  g_pinboard = pb;

  pinboard_load(pb);

  return result_OK;
}

#endif /* WUSS_APP */
