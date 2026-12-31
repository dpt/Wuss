/* wuss/tasks/lettering/lettering.c -- bitmap font editor task */

#ifdef WUSS_APP

#include <ctype.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef FORTIFY
#include "fortify/fortify.h"
#endif

#include "base/utils.h"
#include "framebuf/bitmap.h"
#include "framebuf/bmfont.h"
#include "framebuf/bmfontfamily.h"
#include "framebuf/colour.h"
#include "framebuf/screen.h"
#include "geom/box.h"
#include "geom/point.h"
#include "io/path.h"
#include "text/mdtext.h"
#include "text/numfmt.h"
#include "text/utf8.h"
#include "wuss/component/fontmenu.h"
#include "wuss/component/info.h"
#include "wuss/component/saveas.h"
#include "wuss/gadget/gridview.h"
#include "wuss/icon.h"
#include "wuss/icon-spec.h"
#include "wuss/menu.h"
#include "wuss/task.h"
#include "wuss/window.h"

#include "../common/taskapp.h"
#include "../common/common.h"
#include "../common/displaymenu.h"
#include "../common/promptbox.h"
#include "../common/snapshot.h"
#include "../common/textstyle.h"
#include "lettering.h"
#include "lettering-face.h"
#include "lettering-new.h"
#include "lettering-transform.h"

/* Lettering edits one bitmap font face per instance. The face is a private
 * bmfont_t, edited in place (see docs/adr/0003). The grid window shows every
 * glyph; a double-click opens a glyph editor, and the preview window sets
 * sample text in the face as it is edited. */

/* ----------------------------------------------------------------------- */

#define LT_ZOOM_DEFAULT 10  /* index into lettering_zooms: 16x */
#define LT_GRID_ZOOM    5   /* least zoom that shows the pixel grid: 6x */
#define LT_EDITOR_MAX_H 384 /* an editor opens no taller than this */
#define LT_EDITORS      16  /* glyph editors open at once, per face */
#define LT_STEPS        100 /* undo history, per face */
#define LT_INSET        8   /* round an editor's and the preview's content */
#define LT_STRIP        8   /* height of an editor's advance strip */
#define LT_PAD          2   /* inside each grid cell */
#define LT_TICK         5   /* side of the many-characters corner tick */
#define LT_GRID_COLS    16  /* the grid opens this many cells wide */
#define LT_GRID_ROWS    8   /* and no more than this many tall */
#define LT_SCROLL_ZONE  16  /* a drag held this near the grid's edge scrolls */
#define LT_CUSTOM_MAX   1024 /* bytes of preview text */
#define LT_SCALES       4   /* preview scales, 1x to 4x */
#define LT_CHARS_MAX    256 /* codepoints the Characters box sets */
#define LT_POPULATE_MAX 2048 /* codepoints Populate covers in one go */

/* index i is (i + 1)x up to 9x, for the 1 to 9 keys */
static const int lettering_zooms[] =
{
  1, 2, 3, 4, 5, 6, 7, 8, 9, 12, 16, 24, 32, 48, 64
};

/* the main menu, opened on the grid */
enum
{
  LT_MENU_INFO,
  LT_MENU_SAVE,
  LT_MENU_EDIT,
  LT_MENU_PREVIEW,
  LT_MENU_SCALE,
  LT_MENU_FACE,
  LT_MENU__COUNT
};

/* a glyph editor's menu */
enum
{
  LT_GLYPH_EDIT,
  LT_GLYPH_NIB,
  LT_GLYPH_NIB_SIZE,
  LT_GLYPH_INVERT,
  LT_GLYPH_FLIP_H,
  LT_GLYPH_FLIP_V,
  LT_GLYPH__COUNT
};

/* the pencil's nib: the shape it stamps at each step of a stroke */
enum lettering_nib
{
  LT_NIB_PENCIL, /* one pixel */
  LT_NIB_ROUND,  /* a disc, the nib size across */
  LT_NIB_ITALIC, /* a '/' bar at 45 degrees, the nib size long */
  LT_NIB__COUNT
};

#define LT_NIB_SIZE_MIN     2
#define LT_NIB_SIZES        5 /* 2 to 6 pixels */
#define LT_NIB_SIZE_DEFAULT 3

static const char *const lettering_nib_names[LT_NIB__COUNT] =
{
  "Pencil", "Round", "Italic"
};

static const char *const lettering_nib_size_names[LT_NIB_SIZES] =
{
  "2", "3", "4", "5", "6"
};

enum
{
  LT_EDIT_UNDO,
  LT_EDIT_REDO,
  LT_EDIT_COPY,
  LT_EDIT_PASTE,
  LT_EDIT_CLEAR,
  LT_EDIT_TRANSFORM,
  LT_EDIT_CHARACTERS,
  LT_EDIT_SELECT_ALL,
  LT_EDIT_SELECT_NONE,
  LT_EDIT_FIND,
  LT_EDIT__COUNT
};

enum
{
  LT_FACE_ADD_ROW,
  LT_FACE_POPULATE,
  LT_FACE_CELL,
  LT_FACE_TRIM,
  LT_FACE_COMPACT,
  LT_FACE_RAISE,
  LT_FACE_LOWER,
  LT_FACE__COUNT
};

/* the cell menu: each row adds or removes a column or row at one edge */
static const struct
{
  const char *label;
  int         left, top, right, bottom;
}
lettering_cell_edits[] =
{
  { "Add column at left",     1,  0,  0,  0 },
  { "Remove column at left", -1,  0,  0,  0 },
  { "Add column at right",    0,  0,  1,  0 },
  { "Remove column at right", 0,  0, -1,  0 },
  { "Add row at top",         0,  1,  0,  0 },
  { "Remove row at top",      0, -1,  0,  0 },
  { "Add row at bottom",      0,  0,  0,  1 },
  { "Remove row at bottom",   0,  0,  0, -1 }
};

#define LT_CELL_EDITS ((int) NELEMS(lettering_cell_edits))

/* the preview window's menu */
enum
{
  LT_PV_SAVE,
  LT_PV_SCALE,
  LT_PV_SPACING,
  LT_PV_ALIGN,
  LT_PV_COLOURS,
  LT_PV_MONO,
  LT_PV_RESET,
  LT_PV__COUNT
};

/* the sample menu's rows */
static const struct
{
  const char *name; /* NULL to show the text itself */
  const char *text; /* NULL for the face's character set */
}
lettering_samples[] =
{
  { "Lorem ipsum",
    "Lorem ipsum dolor sit amet, consectetur adipiscing elit, sed do eiusmod "
    "tempor incididunt ut labore et dolore magna aliqua. Ut enim ad minim "
    "veniam, quis nostrud exercitation ullamco laboris nisi ut aliquip ex ea "
    "commodo consequat. Duis aute irure dolor in reprehenderit in voluptate "
    "velit esse cillum dolore eu fugiat nulla pariatur. Excepteur sint "
    "occaecat cupidatat non proident, sunt in culpa qui officia deserunt "
    "mollit anim id est laborum." },
  { NULL, "The quick brown fox jumps over the lazy dog." },
  { NULL, "Pack my box with five dozen liquor jugs." },
  { NULL, "Sphinx of black quartz, judge my vow." },
  { NULL, "How vexingly quick daft zebras jump!" },
  { NULL, "THE FIVE BOXING WIZARDS JUMP QUICKLY." },
  { "Digits and symbols", "0123456789 !\"#$%&'()*+,-./:;<=>?@[\\]^_`{|}~" },
  /* U+0080..U+009F, UTF-8 encoded, in rows of 16 */
  { "C1 Controls",
    "\xC2\x80\xC2\x81\xC2\x82\xC2\x83\xC2\x84\xC2\x85\xC2\x86\xC2\x87"
    "\xC2\x88\xC2\x89\xC2\x8A\xC2\x8B\xC2\x8C\xC2\x8D\xC2\x8E\xC2\x8F "
    "\xC2\x90\xC2\x91\xC2\x92\xC2\x93\xC2\x94\xC2\x95\xC2\x96\xC2\x97"
    "\xC2\x98\xC2\x99\xC2\x9A\xC2\x9B\xC2\x9C\xC2\x9D\xC2\x9E\xC2\x9F" },
  /* U+00A0..U+00FF, UTF-8 encoded, in rows of 16 */
  { "Latin-1 Supplement",
    "\xC2\xA0\xC2\xA1\xC2\xA2\xC2\xA3\xC2\xA4\xC2\xA5\xC2\xA6\xC2\xA7"
    "\xC2\xA8\xC2\xA9\xC2\xAA\xC2\xAB\xC2\xAC\xC2\xAD\xC2\xAE\xC2\xAF "
    "\xC2\xB0\xC2\xB1\xC2\xB2\xC2\xB3\xC2\xB4\xC2\xB5\xC2\xB6\xC2\xB7"
    "\xC2\xB8\xC2\xB9\xC2\xBA\xC2\xBB\xC2\xBC\xC2\xBD\xC2\xBE\xC2\xBF "
    "\xC3\x80\xC3\x81\xC3\x82\xC3\x83\xC3\x84\xC3\x85\xC3\x86\xC3\x87"
    "\xC3\x88\xC3\x89\xC3\x8A\xC3\x8B\xC3\x8C\xC3\x8D\xC3\x8E\xC3\x8F "
    "\xC3\x90\xC3\x91\xC3\x92\xC3\x93\xC3\x94\xC3\x95\xC3\x96\xC3\x97"
    "\xC3\x98\xC3\x99\xC3\x9A\xC3\x9B\xC3\x9C\xC3\x9D\xC3\x9E\xC3\x9F "
    "\xC3\xA0\xC3\xA1\xC3\xA2\xC3\xA3\xC3\xA4\xC3\xA5\xC3\xA6\xC3\xA7"
    "\xC3\xA8\xC3\xA9\xC3\xAA\xC3\xAB\xC3\xAC\xC3\xAD\xC3\xAE\xC3\xAF "
    "\xC3\xB0\xC3\xB1\xC3\xB2\xC3\xB3\xC3\xB4\xC3\xB5\xC3\xB6\xC3\xB7"
    "\xC3\xB8\xC3\xB9\xC3\xBA\xC3\xBB\xC3\xBC\xC3\xBD\xC3\xBE\xC3\xBF" },
  { "Character set", NULL }
};

#define LT_SAMPLES ((int) NELEMS(lettering_samples))

/* the quotes submenu's rows */
static const struct
{
  const char *name;
  const char *text;
}
lettering_quotes[] =
{
  { "Terry Pratchett",
    "The trouble with having an open mind, of course, is that people will "
    "insist on coming along and trying to put things in it." },
  { "Douglas Adams",
    "In the beginning the Universe was created. This has made a lot of people "
    "very angry and been widely regarded as a bad move." },
  { "Dr. Gregory House",
    "It's a basic truth of the human condition that everybody lies. The only "
    "variable is about what." }
};

#define LT_QUOTES ((int) NELEMS(lettering_quotes))

/* the languages submenu's rows: a pangram, or near one, for each language
 * that Latin-1 covers, UTF-8 encoded */
static const struct
{
  const char *name;
  const char *text;
}
lettering_languages[] =
{
  { "Catalan",
    "Jove xef, porti whisky amb quinze gla\xC3\xA7ons d'hidrogen, coi!" },
  { "Danish",
    "H\xC3\xB8j bly gom vandt fr\xC3\xA6k sexquiz p\xC3\xA5 wc." },
  { "Dutch",
    "Pa's wijze lynx bezag vroom het fikse aquaduct." },
  { "Finnish",
    "T\xC3\xB6rkylempij\xC3\xA4vongahdus." },
  { "French",
    "Voyez le brick g\xC3\xA9" "ant que j'examine pr\xC3\xA8s du wharf." },
  { "German",
    "Victor jagt zw\xC3\xB6lf Boxk\xC3\xA4mpfer quer \xC3\xBC" "ber "
    "den gro\xC3\x9F" "en Sylter Deich." },
  { "Icelandic",
    "K\xC3\xA6mi n\xC3\xBD \xC3\xB6xi h\xC3\xA9r, ykist "
    "\xC3\xBEj\xC3\xB3" "fum n\xC3\xBA b\xC3\xA6\xC3\xB0i v\xC3\xADl "
    "og \xC3\xA1" "drepa." },
  { "Irish",
    "D'fhuascail \xC3\x8Dosa, \xC3\x9Armhac na h\xC3\x93ighe "
    "Beannaithe, p\xC3\xB3r \xC3\x89" "ava agus \xC3\x81" "dhaimh." },
  { "Italian",
    "Quel vituperabile xenofobo zelante assaggia il whisky ed esclama: "
    "alleluja!" },
  { "Norwegian",
    "V\xC3\xA5r s\xC3\xA6re Zulu fra bade\xC3\xB8ya spilte jo whist og "
    "quickstep i min taxi." },
  { "Portuguese",
    "Lu\xC3\xADs arg\xC3\xBCia \xC3\xA0 J\xC3\xBAlia que "
    "\xC2\xAB" "bra\xC3\xA7\xC3\xB5" "es, f\xC3\xA9, ch\xC3\xA1, "
    "\xC3\xB3xido, p\xC3\xB4r, z\xC3\xA2ng\xC3\xA3o\xC2\xBB eram "
    "palavras do portugu\xC3\xAAs." },
  { "Spanish",
    "El veloz murci\xC3\xA9lago hind\xC3\xBA com\xC3\xAD" "a feliz "
    "cardillo y kiwi. La cig\xC3\xBC" "e\xC3\xB1" "a tocaba el "
    "saxof\xC3\xB3n detr\xC3\xA1s del palenque de paja." },
  { "Swedish",
    "Yxskaftbud, ge v\xC3\xA5r WC-zonm\xC3\xB6 IQ-hj\xC3\xA4lp." }
};

#define LT_LANGUAGES ((int) NELEMS(lettering_languages))

/* whole-glyph operations */
enum
{
  LT_OP_CLEAR,
  LT_OP_INVERT,
  LT_OP_PASTE,
  LT_OP_NUDGE,
  LT_OP_FLIP_H,
  LT_OP_FLIP_V
};

typedef enum lettering_stroke
{
  LT_STROKE_NONE,
  LT_STROKE_INK,    /* the pencil */
  LT_STROKE_ADVANCE /* a drag in the advance strip */
}
lettering_stroke_t;

/* a copy of the whole cmap */
typedef struct lettering_map
{
  int            n;      /* glyphs */
  int           *counts; /* each glyph's codepoints; NULL for no copy */
  unsigned long *cps;    /* every glyph's codepoints, in glyph order */
}
lettering_map_t;

/* one undo step: the glyphs an edit changed, before and after, and the cmap
 * if the edit changed it. With neither, a move of the baseline */
typedef struct lettering_step
{
  int             nudge;     /* merges with a following nudge of the same
                              * glyphs */
  int             ascent[2]; /* before and after */
  int             n;         /* glyphs changed */
  int            *gids;
  bmfont_width_t *adv[2];
  unsigned char  *ink[2];    /* n cells each, a byte per pixel */
  lettering_map_t map[2];    /* before and after */
}
lettering_step_t;

typedef struct lettering_editor
{
  wuss_window_t *window; /* NULL for a free slot */
  int            gid;
  int            zoom;   /* index into lettering_zooms */
}
lettering_editor_t;

typedef struct lettering
{
  taskapp_instance_t  base;      /* must be first */
  struct lettering   *next;      /* every face with a font, to find one by
                                  * its path */
  bmfont_t           *font;
  int                 w, h;      /* the cell */
  int                 count;     /* glyphs */
  wuss_gridview_t    *gv;
  int                 drag_gid;  /* the glyph dragged in the grid, or -1 */
  wuss_window_t      *drag_over; /* the grid that drag scrolls. Only compared:
                                  * it may have closed */
  wuss_info_t        *info;      /* the face's statistics, from the menu */
  promptbox_t        *chars;     /* sets a glyph's codepoints */
  int                 chars_gid; /* the glyph chars shows, or -1 */
  promptbox_t        *find;      /* selects the glyph of a character */
  promptbox_t        *populate;  /* adds box glyphs for a Unicode range */
  letteringtransform_t *transform; /* thickens or outlines the targets */
  wuss_saveas_t      *pv_saveas; /* saves the preview as a PNG */
  int                 grid_scale; /* 1..LT_SCALES */
  int                 label_w, label_h;

  lettering_editor_t  editors[LT_EDITORS];
  int                 target;    /* the editor a menu or key acts on, or -1
                                  * for the grid's selection */

  wuss_window_t      *preview;
  wuss_icon_t        *field;     /* the text previewed */
  wuss_icon_t        *arrow;     /* opens the sample menu, to fill field */
  int                 preview_h; /* preview's content height at last layout */
  char                custom[LT_CUSTOM_MAX];
  int                 mono;
  int                 scale;     /* 1..LT_SCALES */
  mdtext_t            md;        /* the sample, laid out */
  char               *charset;   /* the character set sample, made when first
                                  * shown */

  lettering_step_t    steps[LT_STEPS];
  int                 pos;       /* steps done */
  int                 nsteps;    /* steps done and undone */
  int                 saved_pos; /* pos when last saved, or -1 */
  int                 untracked; /* changed outside the history */
  int                 map_dirty; /* the cmap changed since the last save */

  /* the edit being collected: each glyph touched, as it was, and the cmap,
   * if the edit can change it */
  int                 npend;
  int                *pend_gid;
  bmfont_width_t     *pend_adv;
  unsigned char      *pend_ink;
  lettering_map_t     pend_map;

  lettering_stroke_t  stroke;
  int                 stroke_editor;
  int                 stroke_ink;
  point_t             stroke_last;

  char                edit_label[16]; /* "Edit 'A'": the Edit rows' text */
  wuss_menu_item_t    menu_items[LT_MENU__COUNT];
  wuss_menu_t         glyph_menu;
  wuss_menu_item_t    glyph_items[LT_GLYPH__COUNT];
  wuss_menu_t         nib_menu;
  wuss_menu_item_t    nib_items[LT_NIB__COUNT];
  wuss_menu_t         nib_size_menu;
  wuss_menu_item_t    nib_size_items[LT_NIB_SIZES];
  wuss_menu_t         edit_menu;
  wuss_menu_item_t    edit_items[LT_EDIT__COUNT];
  wuss_menu_t         face_menu;
  wuss_menu_item_t    face_items[LT_FACE__COUNT];
  wuss_menu_t         cell_menu;
  wuss_menu_item_t    cell_items[LT_CELL_EDITS];
  wuss_menu_t         grid_scale_menu;
  wuss_menu_item_t    grid_scale_items[LT_SCALES];
  wuss_menu_t         pv_menu;
  wuss_menu_item_t    pv_items[LT_PV__COUNT];
  wuss_menu_t         sample_menu;
  wuss_menu_item_t    sample_items[LT_SAMPLES + 2]; /* + Quotes, Languages */
  wuss_menu_t         quote_menu;
  wuss_menu_item_t    quote_items[LT_QUOTES];
  wuss_menu_t         language_menu;
  wuss_menu_item_t    language_items[LT_LANGUAGES];
  wuss_menu_t         scale_menu;
  wuss_menu_item_t    scale_items[LT_SCALES];
  textstyle_t         style;     /* the preview's spacing, alignment and
                                  * colours, with their dialogue and
                                  * submenus */
}
lettering_t;

/* the New face dialogue, every open face and the glyph clipboard, which
 * every face shares */
static struct
{
  int             installed; /* on the icon bar */
  int             nib;       /* the pencil's lettering_nib, in every face */
  int             nib_size;  /* Round and Italic's size in pixels */
  letteringnew_t *new_face;
  lettering_t    *open;
  struct
  {
    int            w, h;
    bmfont_width_t adv;
    unsigned char *ink; /* NULL while empty */
  }
  clip;
}
g;

static const char *const lettering_scale_names[LT_SCALES] =
{
  "1x", "2x", "3x", "4x"
};

static wuss_window_fn_t lettering_handle;
static result_t lettering_new_dialogue(wuss_t *wuss);
static result_t lettering_load(void *instance, const char *path);
static result_t lettering_save(const char *path, void *opaque);
static bool lettering_modified(void *instance);
static void lettering_menu_update(lettering_t *lt);
static const wuss_menu_t *lettering_fontmenu(wuss_t *wuss);
static result_t lettering_fontmenu_select(wuss_t             *wuss,
                                          const wuss_event_t *event);

static const taskapp_desc_t lettering_desc =
{
  .name          = "Lettering",
  .purpose       = "Bitmap font editor",
  .data_load     = lettering_load,
  .new_dialogue  = lettering_new_dialogue,
  .open_label    = "Open face",
  .open_menu     = lettering_fontmenu,
  .open_select   = lettering_fontmenu_select,
  .instance_size = sizeof(lettering_t),
  .handle        = lettering_handle,
  .flags         = taskapp_desc_FLAG_ALL_WINDOWS, /* the editors and the
                                                   * preview take clicks
                                                   * too */
  .save_name     = "Face.png",
  .save          = lettering_save,
  .modified      = lettering_modified
};

/* ----------------------------------------------------------------------- */

static void lettering_report(wuss_t *wuss, const char *message)
{
  taskapp_report(wuss, "Lettering", message);
}

/* taskapp_desc_t::modified: instance is the lettering_t */
static bool lettering_modified(void *instance)
{
  lettering_t *lt;

  lt = instance;

  return lt->font != NULL && (lt->pos != lt->saved_pos || lt->untracked);
}

/* title the grid for its font, starred while modified, and the preview */
static void lettering_title(lettering_t *lt)
{
  const char *leaf;

  if (lt->base.window == NULL)
    return;

  leaf = lt->base.path[0] ? path_leaf(lt->base.path) : "<Untitled>";
  task_set_doc_title(lt->base.window, leaf, "Lettering",
                     lettering_modified(lt), 0);
  if (lt->preview != NULL)
    task_set_doc_title(lt->preview, leaf, "Preview", 0, 0);
}

static void lettering_set_path(lettering_t *lt, const char *path)
{
  taskapp_set_path(&lt->base, path);
}

/* the face open at path, or NULL */
static lettering_t *lettering_find(const char *path)
{
  lettering_t *lt;

  for (lt = g.open; lt != NULL; lt = lt->next)
    if (strcmp(lt->base.path, path) == 0)
      return lt;

  return NULL;
}

static void lettering_front(lettering_t *lt)
{
  if (lt->base.window == NULL)
    return;

  wuss_window_restack(lt->base.window, wuss_ZORDER_FRONT);
  (void) wuss_set_focus(lt->base.wuss, lt->base.window);
}

static void lettering_editor_title(lettering_t        *lt,
                                   lettering_editor_t *ed);

/* redraw every window of the face, after an edit ends or is undone */
static void lettering_refresh(lettering_t *lt)
{
  int i;

  free(lt->charset); /* an advance or new row can change the codepoints */
  lt->charset = NULL;

  lettering_title(lt);
  if (lt->base.window != NULL)
    wuss_window_invalidate_visible(lt->base.window);
  for (i = 0; i < LT_EDITORS; i++)
    if (lt->editors[i].window != NULL)
    {
      lettering_editor_title(lt, &lt->editors[i]); /* the cmap can change */
      wuss_window_invalidate_visible(lt->editors[i].window);
    }
  if (lt->preview != NULL)
    wuss_window_invalidate_visible(lt->preview);
}

/* ----- undo ----- */

static size_t lettering_cell(const lettering_t *lt)
{
  return (size_t) lt->w * (size_t) lt->h;
}

/* the glyph's ink, a byte per pixel */
static void lettering_snap(const lettering_t *lt,
                           int                gid,
                           unsigned char     *ink)
{
  int x, y;

  for (y = 0; y < lt->h; y++)
    for (x = 0; x < lt->w; x++)
      ink[y * lt->w + x] = (unsigned char) bmfont_get_ink(lt->font, gid, x, y);
}

static void lettering_restore(lettering_t         *lt,
                              int                  gid,
                              bmfont_width_t       adv,
                              const unsigned char *ink)
{
  int x, y;

  bmfont_set_advance(lt->font, gid, adv);
  for (y = 0; y < lt->h; y++)
    for (x = 0; x < lt->w; x++)
      bmfont_set_ink(lt->font, gid, x, y, ink[y * lt->w + x]);
}

/* the pending buffers hold a slot for every glyph */
static result_t lettering_alloc_pending(lettering_t *lt)
{
  size_t          n;
  int            *gids;
  bmfont_width_t *adv;
  unsigned char  *ink;

  n = (size_t) lt->count;

  gids = realloc(lt->pend_gid, n * sizeof(*gids));
  if (gids == NULL)
    return result_OOM;
  lt->pend_gid = gids;

  adv = realloc(lt->pend_adv, n * sizeof(*adv));
  if (adv == NULL)
    return result_OOM;
  lt->pend_adv = adv;

  ink = realloc(lt->pend_ink, n * lettering_cell(lt));
  if (ink == NULL)
    return result_OOM;
  lt->pend_ink = ink;

  return result_OK;
}

static void lettering_map_free(lettering_map_t *map)
{
  free(map->counts);
  free(map->cps);
  memset(map, 0, sizeof(*map));
}

/* copy the whole cmap into map */
static result_t lettering_map_snap(const lettering_t *lt,
                                   lettering_map_t   *map)
{
  int total;
  int gid;
  int off;

  total = 0;
  for (gid = 0; gid < lt->count; gid++)
    total += bmfont_get_codepoints(lt->font, gid, NULL, 0);

  map->n      = lt->count;
  map->counts = malloc((size_t) lt->count * sizeof(*map->counts));
  map->cps    = malloc((size_t) MAX(total, 1) * sizeof(*map->cps));
  if (map->counts == NULL || map->cps == NULL)
  {
    lettering_map_free(map);
    return result_OOM;
  }

  off = 0;
  for (gid = 0; gid < lt->count; gid++)
  {
    map->counts[gid] = bmfont_get_codepoints(lt->font, gid, map->cps + off,
                                             total - off);
    off += map->counts[gid];
  }

  return result_OK;
}

static int lettering_map_equal(const lettering_map_t *a,
                               const lettering_map_t *b)
{
  int total;
  int i;

  if (a->n != b->n ||
      memcmp(a->counts, b->counts, (size_t) a->n * sizeof(*a->counts)) != 0)
    return 0;

  total = 0;
  for (i = 0; i < a->n; i++)
    total += a->counts[i];

  return memcmp(a->cps, b->cps, (size_t) total * sizeof(*a->cps)) == 0;
}

/* put the cmap back as map has it. Glyphs added since keep theirs */
static void lettering_map_restore(lettering_t           *lt,
                                  const lettering_map_t *map)
{
  int gid;
  int off;

  off = 0;
  for (gid = 0; gid < map->n; gid++)
  {
    /* each codepoint is in one glyph's list, so a glyph set later takes none
     * from one set earlier. Only OOM fails, and leaves a valid cmap */
    (void) bmfont_set_codepoints(lt->font, gid, map->cps + off,
                                 map->counts[gid]);
    off += map->counts[gid];
  }

  lt->map_dirty = 1;
}

static void lettering_begin(lettering_t *lt)
{
  lt->npend = 0;
}

/* begin an edit that can change the cmap as well as glyphs */
static result_t lettering_begin_map(lettering_t *lt)
{
  lettering_begin(lt);
  lettering_map_free(&lt->pend_map);

  return lettering_map_snap(lt, &lt->pend_map);
}

/* note the glyph as it was before the edit changes it. Returns its slot */
static int lettering_touch(lettering_t *lt, int gid)
{
  int i;

  /* ponytail: linear search, so an edit of every glyph is O(n^2) in glyphs;
   * a per-glyph slot map if faces get large */
  for (i = 0; i < lt->npend; i++)
    if (lt->pend_gid[i] == gid)
      return i;

  i               = lt->npend++;
  lt->pend_gid[i] = gid;
  lt->pend_adv[i] = bmfont_get_advance(lt->font, gid);
  lettering_snap(lt, gid, lt->pend_ink + (size_t) i * lettering_cell(lt));

  return i;
}

static void lettering_step_free(lettering_step_t *step)
{
  free(step->gids);
  free(step->adv[0]);
  free(step->adv[1]);
  free(step->ink[0]);
  free(step->ink[1]);
  lettering_map_free(&step->map[0]);
  lettering_map_free(&step->map[1]);
  memset(step, 0, sizeof(*step));
}

/* make step the latest, dropping anything undone and, if full, the oldest */
static void lettering_push(lettering_t *lt, const lettering_step_t *step)
{
  int i;

  for (i = lt->pos; i < lt->nsteps; i++)
    lettering_step_free(&lt->steps[i]);
  if (lt->saved_pos > lt->pos)
    lt->saved_pos = -1; /* the saved state was undone, then replaced */
  lt->nsteps = lt->pos;

  if (lt->nsteps == LT_STEPS)
  {
    lettering_step_free(&lt->steps[0]);
    memmove(&lt->steps[0], &lt->steps[1],
            (LT_STEPS - 1) * sizeof(lt->steps[0]));
    memset(&lt->steps[LT_STEPS - 1], 0, sizeof(lt->steps[0]));
    lt->nsteps--;
    lt->saved_pos = lt->saved_pos > 0 ? lt->saved_pos - 1 : -1;
  }

  lt->steps[lt->nsteps++] = *step;
  lt->pos                 = lt->nsteps;
}

/* whether step is a nudge of the same glyphs as the nudge on top of the
 * history, so it merges into that */
static int lettering_merges(const lettering_t      *lt,
                            const lettering_step_t *step)
{
  const lettering_step_t *top;

  if (!step->nudge || lt->pos == 0 || lt->pos != lt->nsteps)
    return 0;

  top = &lt->steps[lt->pos - 1];

  return top->nudge && top->n == step->n &&
         memcmp(top->gids, step->gids, (size_t) step->n * sizeof(int)) == 0;
}

/* the step takes the cmap from before the edit, and after it, if the edit
 * changed it */
static int lettering_commit_map(lettering_t *lt, lettering_step_t *step)
{
  lettering_map_t now;

  if (lt->pend_map.counts == NULL)
    return 1;

  if (lettering_map_snap(lt, &now) != result_OK)
  {
    lettering_map_free(&lt->pend_map);
    return 0;
  }

  if (lettering_map_equal(&lt->pend_map, &now))
  {
    lettering_map_free(&now);
    lettering_map_free(&lt->pend_map);
    return 1;
  }

  step->map[0] = lt->pend_map;
  step->map[1] = now;
  memset(&lt->pend_map, 0, sizeof(lt->pend_map));
  lt->map_dirty = 1;
  return 1;
}

/* end the edit: one undo step of every glyph it changed, and the cmap. A
 * nudge merges into a nudge of the same glyphs just before it. Without the
 * memory for a step, the edit stands but cannot be undone */
static void lettering_commit(lettering_t *lt, int nudge)
{
  lettering_step_t  step;
  size_t            cell;
  size_t            np;
  int               n;
  int               i;
  int               gid;
  unsigned char    *now;
  lettering_step_t *top;

  if (lt->npend == 0 && lt->pend_map.counts == NULL)
    return;

  memset(&step, 0, sizeof(step));
  cell        = lettering_cell(lt);
  np          = (size_t) MAX(lt->npend, 1);
  step.nudge  = nudge;
  step.gids   = malloc(np * sizeof(*step.gids));
  step.adv[0] = malloc(np * sizeof(*step.adv[0]));
  step.adv[1] = malloc(np * sizeof(*step.adv[1]));
  step.ink[0] = malloc(np * cell);
  step.ink[1] = malloc(np * cell);
  if (step.gids == NULL || step.adv[0] == NULL || step.adv[1] == NULL ||
      step.ink[0] == NULL || step.ink[1] == NULL ||
      !lettering_commit_map(lt, &step))
  {
    lettering_step_free(&step);
    lettering_map_free(&lt->pend_map);
    lt->untracked = 1;
    lt->map_dirty = 1;
    lt->npend     = 0;
    wuss_oom(lt->base.wuss); /* the edit stands, but cannot be undone */
    return;
  }

  /* a glyph is in the step only if it changed */
  n = 0;
  for (i = 0; i < lt->npend; i++)
  {
    gid = lt->pend_gid[i];
    now = step.ink[1] + (size_t) n * cell;
    lettering_snap(lt, gid, now);
    if (bmfont_get_advance(lt->font, gid) == lt->pend_adv[i] &&
        memcmp(now, lt->pend_ink + (size_t) i * cell, cell) == 0)
      continue;

    step.gids[n]   = gid;
    step.adv[0][n] = lt->pend_adv[i];
    step.adv[1][n] = bmfont_get_advance(lt->font, gid);
    memcpy(step.ink[0] + (size_t) n * cell, lt->pend_ink + (size_t) i * cell,
           cell);
    n++;
  }
  lt->npend = 0;
  step.n    = n;

  if (n == 0 && step.map[0].counts == NULL)
  {
    lettering_step_free(&step);
    return;
  }

  if (lettering_merges(lt, &step))
  {
    top = &lt->steps[lt->pos - 1];
    free(top->adv[1]);
    free(top->ink[1]);
    top->adv[1] = step.adv[1];
    top->ink[1] = step.ink[1];
    step.adv[1] = NULL;
    step.ink[1] = NULL;
    lettering_step_free(&step);
    if (lt->saved_pos == lt->pos)
      lt->saved_pos = -1;
    return;
  }

  lettering_push(lt, &step);
}

/* end a stroke in progress, as its release would */
static void lettering_end_stroke(lettering_t *lt)
{
  if (lt->stroke == LT_STROKE_NONE)
    return;

  if (lt->stroke == LT_STROKE_ADVANCE)
    wuss_window_set_pointer(lt->editors[lt->stroke_editor].window,
                            wuss_POINTER_SHAPE_ARROW);
  lt->stroke = LT_STROKE_NONE;
  lettering_commit(lt, 0);
  lettering_refresh(lt);
}

/* put back step's before (which 0) or after (which 1) */
static void lettering_apply_step(lettering_t            *lt,
                                 const lettering_step_t *step,
                                 int                     which)
{
  size_t cell;
  int    i;

  if (step->n == 0 && step->map[which].counts == NULL)
  {
    (void) bmfont_set_ascent(lt->font, step->ascent[which]);
    return;
  }

  cell = lettering_cell(lt);
  for (i = 0; i < step->n; i++)
    lettering_restore(lt, step->gids[i], step->adv[which][i],
                      step->ink[which] + (size_t) i * cell);

  if (step->map[which].counts != NULL)
    lettering_map_restore(lt, &step->map[which]);
}

static void lettering_undo(lettering_t *lt)
{
  lettering_end_stroke(lt);
  if (lt->pos == 0)
    return;

  lettering_apply_step(lt, &lt->steps[--lt->pos], 0);
  lettering_refresh(lt);
}

static void lettering_redo(lettering_t *lt)
{
  lettering_end_stroke(lt);
  if (lt->pos == lt->nsteps)
    return;

  lettering_apply_step(lt, &lt->steps[lt->pos++], 1);
  lettering_refresh(lt);
}

/* drop the undo history, after an edit that it cannot undo: one that moves
 * glyphs or changes the cell size */
static void lettering_forget(lettering_t *lt)
{
  int i;

  for (i = 0; i < lt->nsteps; i++)
    lettering_step_free(&lt->steps[i]);
  lt->pos       = 0;
  lt->nsteps    = 0;
  lt->saved_pos = -1;
  lt->untracked = 1;
}

/* ----- operations ----- */

/* the glyphs an operation acts on: the target editor's, else the grid's
 * selection. Start *i at 0; returns the next glyph, or -1 when done */
static int lettering_next_target(const lettering_t *lt, int *i)
{
  const lettering_editor_t *ed;

  if (lt->target >= 0)
  {
    ed = &lt->editors[lt->target];
    if ((*i)++ > 0 || ed->window == NULL)
      return -1;
    return ed->gid;
  }

  for (; *i < lt->count; (*i)++)
    if (wuss_gridview_is_selected(lt->gv, *i))
      return (*i)++;

  return -1;
}

/* the only glyph an operation acts on, or -1 for none or several */
static int lettering_sole_target(const lettering_t *lt)
{
  int i;
  int gid;

  i   = 0;
  gid = lettering_next_target(lt, &i);

  return lettering_next_target(lt, &i) < 0 ? gid : -1;
}

/* the ink op gives pixel (x, y) of a glyph that was before */
static int lettering_op_ink(const lettering_t   *lt,
                            int                  op,
                            const unsigned char *before,
                            int                  x,
                            int                  y,
                            int                  dx,
                            int                  dy)
{
  int sx, sy;

  switch (op)
  {
  case LT_OP_CLEAR:
    return 0;

  case LT_OP_INVERT:
    return !before[y * lt->w + x];

  case LT_OP_PASTE:
    if (x >= g.clip.w || y >= g.clip.h)
      return 0;
    return g.clip.ink[y * g.clip.w + x];

  default: /* LT_OP_NUDGE: what is pushed off an edge is lost */
    sx = x - dx;
    sy = y - dy;
    if (sx < 0 || sx >= lt->w || sy < 0 || sy >= lt->h)
      return 0;
    return before[sy * lt->w + sx];
  }
}

/* op on every target glyph, as one undo step. A nudge moves by (dx, dy). See
 * letteringface_flip for the flips */
static void lettering_apply(lettering_t *lt, int op, int dx, int dy)
{
  size_t               cell;
  int                  i;
  int                  gid;
  int                  slot;
  const unsigned char *before;
  int                  x, y;

  if (op == LT_OP_PASTE && g.clip.ink == NULL)
    return;

  lettering_end_stroke(lt);

  cell = lettering_cell(lt);
  lettering_begin(lt);
  i = 0;
  for (gid = lettering_next_target(lt, &i); gid >= 0;
       gid = lettering_next_target(lt, &i))
  {
    slot   = lettering_touch(lt, gid);
    before = lt->pend_ink + (size_t) slot * cell;
    if (op == LT_OP_PASTE)
      bmfont_set_advance(lt->font, gid, MIN(g.clip.adv, lt->w));
    if (op == LT_OP_FLIP_H || op == LT_OP_FLIP_V)
    {
      letteringface_flip(lt->font, gid, op == LT_OP_FLIP_V);
      continue;
    }
    for (y = 0; y < lt->h; y++)
      for (x = 0; x < lt->w; x++)
        bmfont_set_ink(lt->font, gid, x, y,
                       lettering_op_ink(lt, op, before, x, y, dx, dy));
  }

  lettering_commit(lt, op == LT_OP_NUDGE);
  lettering_refresh(lt);
}

/* ----- transform ----- */

/* tell the user which edges of the cell to grow, as the transform would
 * push ink across them */
static void lettering_report_edges(lettering_t *lt, unsigned edges)
{
  static const char *const names[] = { "left", "top", "right", "bottom" };
  int  n;
  int  e;
  char message[160];
  int  left;

  n = 0;
  for (e = 0; e < 4; e++)
    if (edges & (1u << e))
      n++;

  /* "the left, top and bottom": commas, with "and" before the last */
  strcpy(message, "Grow the cell at the ");
  left = n;
  for (e = 0; e < 4; e++)
  {
    if ((edges & (1u << e)) == 0)
      continue;
    strcat(message, names[e]);
    left--;
    if (left > 1)
      strcat(message, ", ");
    else if (left == 1)
      strcat(message, " and ");
  }
  strcat(message, " first: the transform would push ink off the cell. "
         "Use Face > Cell.");

  lettering_report(lt->base.wuss, message);
}

/* flip, slant, then thicken or outline, every target glyph, as one undo step.
 * Changes nothing if any glyph would lose ink off the cell */
static void lettering_transform(lettering_t                       *lt,
                                const letteringtransform_params_t *params)
{
  size_t   cell;
  unsigned edges;
  int      i;
  int      gid;
  unsigned slanted;

  if (params->matrix == 0 && !params->flip_h && !params->flip_v &&
      !params->italic)
    return;

  lettering_end_stroke(lt);

  /* flip first, so that a spread goes the way it was asked for. Check every
   * glyph, to name every edge that needs to grow */
  cell = lettering_cell(lt);
  lettering_begin(lt);
  edges = 0;
  i = 0;
  for (gid = lettering_next_target(lt, &i); gid >= 0;
       gid = lettering_next_target(lt, &i))
  {
    (void) lettering_touch(lt, gid); /* keeps the glyph for undo */
    if (params->flip_h)
      letteringface_flip(lt->font, gid, 0);
    if (params->flip_v)
      letteringface_flip(lt->font, gid, 1);
    slanted = params->italic ? letteringface_slant(lt->font, gid) : 0;
    edges  |= slanted;
    if (slanted == 0)
      edges |= letteringface_spread_edges(lt->font, gid, params->matrix);
  }

  if (edges)
  {
    for (i = 0; i < lt->npend; i++)
      lettering_restore(lt, lt->pend_gid[i], lt->pend_adv[i],
                        lt->pend_ink + (size_t) i * cell);
    lettering_begin(lt);
    lettering_report_edges(lt, edges);
    return;
  }

  i = 0;
  for (gid = lettering_next_target(lt, &i); gid >= 0;
       gid = lettering_next_target(lt, &i))
    (void) bmfont_spread(lt->font, gid, params->matrix, params->outline);

  lettering_commit(lt, 0);
  lettering_refresh(lt);
}

/* letteringtransform_accept_fn_t: opaque is the face */
static result_t lettering_transform_accept(const letteringtransform_params_t *params,
                                           void                              *opaque)
{
  lettering_transform(opaque, params);

  return result_OK;
}

/* the first target glyph to the clipboard */
static result_t lettering_copy(lettering_t *lt)
{
  int            i;
  int            gid;
  unsigned char *ink;

  i   = 0;
  gid = lettering_next_target(lt, &i);
  if (gid < 0)
    return result_OK;

  ink = realloc(g.clip.ink, lettering_cell(lt));
  if (ink == NULL)
    return result_OOM;

  g.clip.ink = ink;
  g.clip.w   = lt->w;
  g.clip.h   = lt->h;
  g.clip.adv = bmfont_get_advance(lt->font, gid);
  lettering_snap(lt, gid, ink);

  return result_OK;
}

/* move the baseline down by delta rows, as one undo step */
static void lettering_move_baseline(lettering_t *lt, int delta)
{
  int              ascent;
  lettering_step_t step;

  lettering_end_stroke(lt);

  bmfont_get_info(lt->font, NULL, NULL, &ascent, NULL);
  if (bmfont_set_ascent(lt->font, ascent + delta) != result_OK)
    return; /* already at the top or bottom */

  memset(&step, 0, sizeof(step));
  step.ascent[0] = ascent;
  step.ascent[1] = ascent + delta;
  lettering_push(lt, &step);
  lettering_refresh(lt);
}

/* add rows of 32 blank glyphs. Not undoable */
static result_t lettering_add_rows(lettering_t *lt, int rows)
{
  result_t rc;

  lettering_end_stroke(lt);

  rc = bmfont_add_rows(lt->font, rows);
  if (rc != result_OK)
    return rc;

  lt->count     = bmfont_get_count(lt->font);
  lt->untracked = 1;

  rc = lettering_alloc_pending(lt);
  if (rc != result_OK)
    return rc;

  rc = wuss_gridview_set_count(lt->gv, lt->count);
  if (rc != result_OK)
    return rc;

  lettering_refresh(lt);

  return result_OK;
}

/* ----- the grid ----- */

/* wuss_gridview_item_fn_t: lettering_draw_cell draws each cell */
static void lettering_item(wuss_gridview_t      *gridview,
                           int                   index,
                           wuss_gridview_item_t *out,
                           void                 *opaque)
{
  NOT_USED(gridview);
  NOT_USED(index);
  NOT_USED(opaque);

  out->glyph = NULL;
  out->label = NULL;
}

/* wuss_gridview_draw_fn_t: a glyph's first codepoint above its ink, with a
 * corner tick if it has more. A glyph no codepoint maps to is drawn in a
 * lighter grey, under the codepoint the implicit cmap would give it, and
 * its label turns white when selected */
static result_t lettering_draw_cell(wuss_gridview_t    *gv,
                                    const wuss_event_t *event,
                                    int                 index,
                                    const box_t        *screen_box,
                                    void               *opaque)
{
  lettering_t  *lt;
  screen_t     *scr;
  colour_t      bg;
  bmfont_t     *sys;
  int           sys_ascent;
  int           ncps;
  unsigned long cp;
  colour_t      fg;
  colour_t      ink;
  char          label[12];
  point_t       pos;
  int           gs;
  int           x0, y0;
  int           x, y;

  lt  = opaque;
  scr = event->data.redraw.scr;

  bg = colour_rgb(0xFF, 0xFF, 0xFF);
  if (wuss_gridview_is_selected(gv, index))
  {
    bg = colour_rgb(0xCC, 0xDD, 0xFF);
    screen_fill_rect(scr, screen_box->x0, screen_box->y0,
                     SIZE2D(screen_box->x1 - screen_box->x0,
                            screen_box->y1 - screen_box->y0), bg);
  }

  sys = wuss_get_font(lt->base.wuss);
  bmfont_get_info(sys, NULL, NULL, &sys_ascent, NULL);
  ncps = bmfont_get_codepoints(lt->font, index, &cp, 1);
  if (ncps > 0)
  {
    fg  = colour_rgb(0x88, 0x88, 0x88);
    ink = colour_rgb(0x00, 0x00, 0x00);
  }
  else
  {
    cp  = 0x20 + (unsigned long) index; /* as the implicit cmap would map it */
    fg  = colour_rgb(0xBB, 0xBB, 0xBB);
    ink = fg;
  }
  snprintf(label, sizeof(label), "%04lX", cp);
  pos.x = screen_box->x0 + LT_PAD;
  pos.y = screen_box->y0 + LT_PAD + sys_ascent;
  if (ncps <= 0 && wuss_gridview_is_selected(gv, index))
  {
    /* selected and unallocated: a white label so the selection shows. In 16
     * colours the selection tint snaps to the same grey as fg */
    (void) bmfont_draw(sys, scr, label, (int) strlen(label),
                       colour_rgb(0xFF, 0xFF, 0xFF), bg, NULL, &pos, NULL);
  }
  else
  {
    (void) bmfont_draw(sys, scr, label, (int) strlen(label), fg, bg, NULL,
                       &pos, NULL);
  }

  /* a triangle in the top right corner, inside the grid rule */
  if (ncps > 1)
    for (y = 0; y < LT_TICK; y++)
      screen_fill_rect(scr, screen_box->x1 - 1 - (LT_TICK - y),
                       screen_box->y0 + 1 + y, SIZE2D(LT_TICK - y, 1), fg);

  gs = lt->grid_scale;
  x0 = screen_box->x0 + LT_PAD;
  y0 = screen_box->y0 + LT_PAD * 2 + lt->label_h;
  for (y = 0; y < lt->h; y++)
    for (x = 0; x < lt->w; x++)
      if (bmfont_get_ink(lt->font, index, x, y))
        screen_fill_rect(scr, x0 + x * gs, y0 + y * gs, SIZE2D(gs, gs), ink);

  return result_OK;
}

/* the lines round every cell, drawn as one rule per row and column edge
 * across the whole grid, as Chars does. The last row can be short, so the
 * rules stop at its last cell. Only those the redraw clip reaches are
 * drawn. */
static void lettering_draw_grid(const lettering_t  *lt,
                                const wuss_event_t *event)
{
  screen_t *scr;
  int       cols;
  int       full, rem, rows;
  box_t     cell;
  int       cell_w, cell_h;
  int       x, y;
  int       first, last, i;
  colour_t  mg;

  scr  = event->data.redraw.scr;
  cols = wuss_gridview_get_columns(lt->gv);
  if (cols <= 0 || lt->count <= 0)
    return;

  full   = lt->count / cols;
  rem    = lt->count % cols;
  rows   = full + (rem > 0);
  wuss_gridview_cell_box(lt->gv, 0, &cell);
  cell_w = cell.x1 - cell.x0;
  cell_h = cell.y1 - cell.y0;
  x      = cell.x0 + event->data.redraw.bounds->x0 - event->data.redraw.scroll.x;
  y      = cell.y0 + event->data.redraw.bounds->y0 - event->data.redraw.scroll.y;
  mg     = colour_rgb(0xBB, 0xBB, 0xBB);

  /* column edge i borders cells i - 1 and i, so it reaches the short row
   * when either of them is in it */
  first = MAX((scr->clip.x0 - x) / cell_w, 0);
  last  = MIN((scr->clip.x1 - x) / cell_w, MIN(cols, lt->count));
  for (i = first; i <= last; i++)
    screen_fill_rect(scr, x + i * cell_w, y,
                     SIZE2D(1, (full + (rem > 0 && i <= rem)) * cell_h + 1),
                     mg);

  /* row edge i borders rows i - 1 and i, so it is full width when either of
   * them is full */
  first = MAX((scr->clip.y0 - y) / cell_h, 0);
  last  = MIN((scr->clip.y1 - y) / cell_h, rows);
  for (i = first; i <= last; i++)
    screen_fill_rect(scr, x, y + i * cell_h,
                     SIZE2D((full > 0 && i <= full ? cols : rem) * cell_w + 1,
                            1), mg);
}

static result_t lettering_editor_open(lettering_t *lt, int gid);

/* wuss_gridview_activate_fn_t: a double-click opens the glyph's editor */
static result_t lettering_activate(wuss_gridview_t *gv,
                                   int              index,
                                   wuss_button_t    button,
                                   void            *opaque)
{
  NOT_USED(gv);
  NOT_USED(button);

  return lettering_editor_open(opaque, index);
}

/* have the glyph's drag scroll a face's grid. The cells reflow to the width,
 * so never sideways */
static void lettering_drag_scroll(lettering_t *lt, wuss_window_t *grid)
{
  static const inset_t zones = INSET(LT_SCROLL_ZONE, 0, LT_SCROLL_ZONE, 0);

  lt->drag_over = grid;
  (void) wuss_autoscroll_start(grid, wuss_AUTOSCROLL_VERTICAL, &zones,
                               wuss_AUTOSCROLL_PAUSE_DEFAULT);
}

/* wuss_gridview_drag_fn_t: any glyph can be dragged, as the cell's ants */
static int lettering_drag(wuss_gridview_t *gv, int index, void *opaque)
{
  lettering_t *lt;

  NOT_USED(gv);

  lt           = opaque;
  lt->drag_gid = index;

  /* the press is still captured here, and the drag takes over from it */
  lettering_drag_scroll(lt, lt->base.window);

  return 1;
}

/* once a frame: a glyph dragged onto another face's grid scrolls that one
 * instead. Off every grid, the last one keeps scrolling */
static void lettering_drag_tick(lettering_t *lt)
{
  wuss_window_t     *over;
  const lettering_t *face;

  if (lt->drag_gid < 0 || !wuss_is_dragging(lt->base.wuss))
    return;

  over = wuss_get_pointer_window(lt->base.wuss);
  if (over == NULL || over == lt->drag_over)
    return;

  for (face = g.open; face != NULL; face = face->next)
    if (face->base.window == over)
    {
      lettering_drag_scroll(lt, over);
      return;
    }
}

/* give glyph to the codepoints of glyph from, which then has none. to's own
 * become unmapped */
static result_t lettering_move_codepoints(lettering_t *lt, int from, int to)
{
  result_t       rc;
  int            n;
  unsigned long *cps;

  n   = bmfont_get_codepoints(lt->font, from, NULL, 0);
  cps = malloc((size_t) MAX(n, 1) * sizeof(*cps));
  if (cps == NULL)
    return result_OOM;

  (void) bmfont_get_codepoints(lt->font, from, cps, n);
  rc = bmfont_set_codepoints(lt->font, to, cps, n);
  free(cps);

  return rc;
}

static int lettering_editor_of(const lettering_t   *lt,
                               const wuss_window_t *window);

/* the glyph that a drop at screen point on window lands on, and its face: a
 * cell of any face's grid, or the glyph of any face's editor. -1 if none */
static int lettering_drop_target(wuss_window_t *window,
                                 point_t        point,
                                 lettering_t  **out)
{
  lettering_t *lt;
  box_t        content;
  point_t      scroll;
  int          e;

  if (window == NULL)
    return -1; /* bare backdrop, or cancelled */

  for (lt = g.open; lt != NULL; lt = lt->next)
  {
    *out = lt;
    if (window == lt->base.window)
    {
      wuss_window_get_content_bounds(window, &content);
      wuss_window_get_scroll(window, &scroll);
      point = POINT(point.x - content.x0 + scroll.x,
                    point.y - content.y0 + scroll.y);
      return wuss_gridview_hit_test(lt->gv, point);
    }

    e = lettering_editor_of(lt, window);
    if (e >= 0)
      return lt->editors[e].gid;
  }

  return -1;
}

/* copy glyph from of face src over glyph to of face dst, as one undo step in
 * dst. As Paste does, the ink keeps its top left corner and the cell clips
 * it */
static void lettering_copy_glyph(lettering_t       *dst,
                                 int                to,
                                 const lettering_t *src,
                                 int                from)
{
  int x, y;

  lettering_end_stroke(dst);
  lettering_begin(dst);
  (void) lettering_touch(dst, to);
  bmfont_set_advance(dst->font, to,
                     MIN(bmfont_get_advance(src->font, from), dst->w));
  for (y = 0; y < dst->h; y++)
    for (x = 0; x < dst->w; x++)
      bmfont_set_ink(dst->font, to, x, y,
                     x < src->w && y < src->h &&
                     bmfont_get_ink(src->font, from, x, y));
  lettering_commit(dst, 0);
  lettering_refresh(dst);
}

/* the drag ended: a drop on another cell of the grid moves the glyph there
 * (SELECT) or copies it (ADJUST), ink and advance, as one undo step. A move
 * leaves the source's advance, as Clear does, and takes its codepoints. A
 * copy takes none, as a codepoint maps to one glyph. A drop on another
 * face's grid, or on any glyph editor, copies with either button */
static void lettering_drop(lettering_t *lt, const wuss_event_t *event)
{
  int           from;
  lettering_t  *dst;
  int           to;
  int           move;
  int           slot;
  unsigned char ink;
  int           x, y;

  from         = lt->drag_gid;
  lt->drag_gid = -1;
  if (from < 0 || event->data.drag_end.cancelled)
    return;

  to = lettering_drop_target(event->data.drag_end.drop,
                             event->data.drag_end.point, &dst);
  if (to < 0 || (dst == lt && to == from))
    return;

  if (dst != lt || event->data.drag_end.drop != lt->base.window)
  {
    lettering_copy_glyph(dst, to, lt, from);
    if (event->data.drag_end.drop == dst->base.window)
    {
      wuss_gridview_clear_selection(dst->gv);
      wuss_gridview_select(dst->gv, to);
    }
    return;
  }

  move = (event->data.drag_end.button & wuss_BUTTON_ADJUST) == 0;

  lettering_end_stroke(lt);
  if (!move)
  {
    lettering_begin(lt);
  }
  else if (lettering_begin_map(lt) != result_OK)
  {
    wuss_oom(lt->base.wuss); /* nothing has moved yet */
    return;
  }

  slot = lettering_touch(lt, from);
  (void) lettering_touch(lt, to);
  bmfont_set_advance(lt->font, to, lt->pend_adv[slot]);
  for (y = 0; y < lt->h; y++)
    for (x = 0; x < lt->w; x++)
    {
      ink = lt->pend_ink[(size_t) slot * lettering_cell(lt) + y * lt->w + x];
      bmfont_set_ink(lt->font, to, x, y, ink);
      if (move)
        bmfont_set_ink(lt->font, from, x, y, 0);
    }
  if (move && lettering_move_codepoints(lt, from, to) != result_OK)
    wuss_oom(lt->base.wuss); /* the ink moved; the codepoints stay */
  lettering_commit(lt, 0);

  wuss_gridview_clear_selection(lt->gv);
  wuss_gridview_select(lt->gv, to);
  lettering_refresh(lt);
}

/* redraw the glyph's cell in the grid */
static void lettering_invalidate_cell(lettering_t *lt, int gid)
{
  box_t box;

  wuss_gridview_cell_box(lt->gv, gid, &box);
  wuss_window_invalidate(lt->base.window, &box);
}

/* ----- glyph editors ----- */

static int lettering_editor_of(const lettering_t   *lt,
                               const wuss_window_t *window)
{
  int i;

  if (window == NULL)
    return -1;

  for (i = 0; i < LT_EDITORS; i++)
    if (lt->editors[i].window == window)
      return i;

  return -1;
}

static size2d_t lettering_editor_size(const lettering_t *lt, int zoom)
{
  int z;

  z = lettering_zooms[zoom];

  return SIZE2D(lt->w * z + 2 * LT_INSET,
                lt->h * z + 3 * LT_INSET + LT_STRIP);
}

/* "A (U+0041, U+0391)", or "Glyph 7" for a glyph no codepoint maps to */
static void lettering_editor_title(lettering_t *lt, lettering_editor_t *ed)
{
  unsigned long cps[4];
  int           n;
  char          title[96];
  size_t        len;
  int           i;

  n = bmfont_get_codepoints(lt->font, ed->gid, cps, (int) NELEMS(cps));
  if (n == 0)
  {
    snprintf(title, sizeof(title), "Glyph %d", ed->gid);
    wuss_window_set_title(ed->window, title);
    return;
  }

  len = 0;
  if (cps[0] > 0x20)
  {
    len          = (size_t) utf8_encode(cps[0], title);
    title[len++] = ' ';
  }
  title[len++] = '(';
  for (i = 0; i < MIN(n, (int) NELEMS(cps)); i++)
    len += (size_t) snprintf(title + len, sizeof(title) - len, "%sU+%04lX",
                             i ? ", " : "", cps[i]);
  snprintf(title + len, sizeof(title) - len, "%s)", n > 4 ? ", ..." : "");
  wuss_window_set_title(ed->window, title);
}

/* open an editor on glyph gid beside the grid, or bring its editor to the
 * front */
static result_t lettering_editor_open(lettering_t *lt, int gid)
{
  result_t            rc;
  int                 slot;
  int                 i;
  lettering_editor_t *ed;
  wuss_place_t        place;
  size2d_t            size;

  slot = -1;
  for (i = 0; i < LT_EDITORS; i++)
  {
    ed = &lt->editors[i];
    if (ed->window != NULL && ed->gid == gid)
    {
      wuss_window_restack(ed->window, wuss_ZORDER_FRONT);
      return wuss_set_focus(lt->base.wuss, ed->window);
    }
    if (ed->window == NULL && slot < 0)
      slot = i;
  }

  if (slot < 0)
  {
    lettering_report(lt->base.wuss,
                     "Close a glyph editor first: a face can have 16 open.");
    return result_OK;
  }

  ed       = &lt->editors[slot];
  ed->gid  = gid;
  ed->zoom = LT_ZOOM_DEFAULT;
  while (ed->zoom > 0 && lt->h * lettering_zooms[ed->zoom] > LT_EDITOR_MAX_H)
    ed->zoom--;

  place = task_place_from(lt->base.window); /* a spare region may be small */
  size  = lettering_editor_size(lt, ed->zoom);
  rc = wuss_window_create_at(lt->base.delegate, &place, size, "",
                             wuss_WINDOW_DEFAULT | wuss_WINDOW_FOCUSABLE,
                             wuss_NO_BACKDROP, size, SIZE2D(0, 0),
                             &ed->window);
  if (rc != result_OK)
    return rc;

  lettering_editor_title(lt, ed);

  return wuss_set_focus(lt->base.wuss, ed->window);
}

static void lettering_editor_zoom(lettering_t        *lt,
                                  lettering_editor_t *ed,
                                  int                 zoom)
{
  displaymenu_anchor_t anchor;
  size2d_t             size;

  zoom = CLAMP(zoom, 0, (int) NELEMS(lettering_zooms) - 1);
  if (zoom == ed->zoom)
    return;

  anchor   = displaymenu_anchor_get(lt->base.wuss, ed->window,
                                    POINT(LT_INSET, LT_INSET),
                                    lettering_zooms[ed->zoom] * 100);
  ed->zoom = zoom;
  size     = lettering_editor_size(lt, zoom);
  (void) wuss_window_set_doc(ed->window, size);
  (void) wuss_window_resize(ed->window, size);
  displaymenu_anchor_restore(&anchor, ed->window, POINT(LT_INSET, LT_INSET),
                             lettering_zooms[zoom] * 100);
}

/* the cell, with the pixel grid from LT_GRID_ZOOM; the baseline and the
 * advance as blue rules; the advance strip below the cell, with the advance
 * in blue */
static void lettering_editor_redraw(lettering_t              *lt,
                                    const lettering_editor_t *ed,
                                    const wuss_event_t       *event)
{
  screen_t      *scr;
  const box_t   *bounds;
  int            z;
  int            ascent;
  bmfont_width_t adv;
  int            cx, cy;
  int            sy;
  colour_t       white, black, grey, dark, blue;
  int            x, y, i;

  scr    = event->data.redraw.scr;
  bounds = event->data.redraw.bounds;
  z      = lettering_zooms[ed->zoom];
  bmfont_get_info(lt->font, NULL, NULL, &ascent, NULL);
  adv = bmfont_get_advance(lt->font, ed->gid);
  cx  = bounds->x0 - event->data.redraw.scroll.x + LT_INSET;
  cy  = bounds->y0 - event->data.redraw.scroll.y + LT_INSET;
  sy  = cy + lt->h * z + LT_INSET;

  white = colour_rgb(0xFF, 0xFF, 0xFF);
  black = colour_rgb(0x00, 0x00, 0x00);
  grey  = colour_rgb(0xCC, 0xCC, 0xCC); /* all in the 8bpp colour cube */
  dark  = colour_rgb(0x99, 0x99, 0x99);
  blue  = colour_rgb(0x33, 0x66, 0xFF);

  screen_fill_rect(scr, bounds->x0, bounds->y0,
                   SIZE2D(bounds->x1 - bounds->x0, bounds->y1 - bounds->y0),
                   dark);

  screen_fill_rect(scr, cx, sy, SIZE2D(lt->w * z, LT_STRIP), white);
  if (adv > 0)
    screen_fill_rect(scr, cx, sy, SIZE2D(adv * z, LT_STRIP), blue);

  screen_fill_rect(scr, cx, cy, SIZE2D(lt->w * z, lt->h * z), white);
  for (y = 0; y < lt->h; y++)
    for (x = 0; x < lt->w; x++)
      if (bmfont_get_ink(lt->font, ed->gid, x, y))
        screen_fill_rect(scr, cx + x * z, cy + y * z, SIZE2D(z, z), black);

  if (z >= lettering_zooms[LT_GRID_ZOOM])
  {
    for (i = 0; i <= lt->w; i++)
      screen_fill_rect(scr, cx + i * z, cy, SIZE2D(1, lt->h * z + 1), grey);
    for (i = 0; i <= lt->h; i++)
      screen_fill_rect(scr, cx, cy + i * z, SIZE2D(lt->w * z + 1, 1), grey);
  }

  screen_fill_rect(scr, cx, cy + ascent * z, SIZE2D(lt->w * z + 1, 1), blue);
  screen_fill_rect(scr, cx + adv * z, cy, SIZE2D(1, lt->h * z + 1), blue);
}

/* the advance a drag in the strip at document x sets */
static bmfont_width_t lettering_strip_advance(const lettering_t *lt,
                                              int                x,
                                              int                z)
{
  x = x - LT_INSET + z / 2;
  if (x < 0)
    return 0;

  return MIN(x / z, lt->w);
}

/* paint the stroke's ink with the nib at cell pixel (x, y), clipped to the
 * cell. An even nib has no centre pixel: its extra column and row fall right
 * of and below (x, y) */
static void lettering_stamp(lettering_t *lt, int gid, int x, int y)
{
  int n;
  int i, j;
  int cx, cy;
  int px, py;

  n = (g.nib == LT_NIB_PENCIL) ? 1 : g.nib_size;
  for (j = 0; j < n; j++)
    for (i = 0; i < n; i++)
    {
      /* twice the offset from the nib's centre, so even sizes stay whole */
      cx = 2 * i - (n - 1);
      cy = 2 * j - (n - 1);
      if (g.nib == LT_NIB_ROUND && cx * cx + cy * cy > n * n - n)
        continue;
      if (g.nib == LT_NIB_ITALIC && i + j != n - 1)
        continue;
      px = x - (n - 1) / 2 + i;
      py = y - (n - 1) / 2 + j;
      if (px >= 0 && px < lt->w && py >= 0 && py < lt->h)
        bmfont_set_ink(lt->font, gid, px, py, lt->stroke_ink);
    }
}

/* paint the stroke's ink along the line from a to b, in cell pixels */
static void lettering_line(lettering_t *lt, int gid, point_t a, point_t b)
{
  int dx, dy;
  int n;
  int i;
  int x, y;
  int last_y;

  dx     = b.x - a.x;
  dy     = b.y - a.y;
  n      = MAX(abs(dx), abs(dy));
  last_y = a.y;
  for (i = 0; i <= n; i++)
  {
    x = a.x + (n ? dx * i / n : 0);
    y = a.y + (n ? dy * i / n : 0);
    /* a diagonal step leaves holes between two '/' bars: fill the corner */
    if (g.nib == LT_NIB_ITALIC && y != last_y)
      lettering_stamp(lt, gid, x, last_y);
    lettering_stamp(lt, gid, x, y);
    last_y = y;
  }
}

/* the pencil and the advance drag. A stroke is one undo step, and the
 * preview follows when it ends. The pointer is a grab over the strip and a
 * crosshair over the pixels */
static result_t lettering_editor_mouse(lettering_t        *lt,
                                       int                 e,
                                       const wuss_event_t *event)
{
  lettering_editor_t  *ed;
  point_t              p;
  int                  z;
  int                  px, py;
  int                  sy;
  int                  in_strip;
  int                  in_cell;
  wuss_pointer_shape_t shape;
  bmfont_width_t       adv;

  ed = &lt->editors[e];
  p  = event->data.mouse.point;
  z  = lettering_zooms[ed->zoom];
  px = FLOOR_DIV(p.x - LT_INSET, z);
  py = FLOOR_DIV(p.y - LT_INSET, z);
  sy = lt->h * z + 2 * LT_INSET;

  in_strip = p.y >= sy && p.y < sy + LT_STRIP;
  in_cell  = px >= 0 && px < lt->w && py >= 0 && py < lt->h;
  shape    = in_strip ? wuss_POINTER_SHAPE_GRAB
           : in_cell  ? wuss_POINTER_SHAPE_CROSSHAIR
                      : wuss_POINTER_SHAPE_ARROW;

  switch (event->data.mouse.action)
  {
  case wuss_MOUSE_DOWN:
    if ((event->data.mouse.button &
         (wuss_BUTTON_SELECT | wuss_BUTTON_ADJUST)) == 0)
      return result_OK;

    lettering_end_stroke(lt);
    lettering_begin(lt);
    lt->stroke_editor = e;

    if (in_strip)
    {
      lt->stroke = LT_STROKE_ADVANCE;
      wuss_window_set_pointer(ed->window, wuss_POINTER_SHAPE_GRAB);
      (void) lettering_touch(lt, ed->gid);
      bmfont_set_advance(lt->font, ed->gid,
                         lettering_strip_advance(lt, p.x, z));
    }
    else if (in_cell)
    {
      lt->stroke = LT_STROKE_INK;
      (void) lettering_touch(lt, ed->gid);
      /* SELECT toggles the pixel and paints that along the drag; ADJUST
       * always paints paper */
      if (event->data.mouse.button & wuss_BUTTON_ADJUST)
        lt->stroke_ink = 0;
      else
        lt->stroke_ink = !bmfont_get_ink(lt->font, ed->gid, px, py);
      lt->stroke_last = POINT(px, py);
      lettering_stamp(lt, ed->gid, px, py);
    }
    else
    {
      return result_OK;
    }
    break;

  case wuss_MOUSE_MOVE:
    if (lt->stroke == LT_STROKE_NONE || lt->stroke_editor != e)
    {
      wuss_window_set_pointer(ed->window, shape);
      return result_OK;
    }

    if (lt->stroke == LT_STROKE_ADVANCE)
    {
      adv = lettering_strip_advance(lt, p.x, z);
      if (adv == bmfont_get_advance(lt->font, ed->gid))
        return result_OK;
      bmfont_set_advance(lt->font, ed->gid, adv);
    }
    else
    {
      /* off the cell, the line is clipped to it */
      if (px == lt->stroke_last.x && py == lt->stroke_last.y)
        return result_OK;
      lettering_line(lt, ed->gid, lt->stroke_last, POINT(px, py));
      lt->stroke_last = POINT(px, py);
    }
    break;

  case wuss_MOUSE_UP:
    if (lt->stroke_editor == e)
      lettering_end_stroke(lt);
    wuss_window_set_pointer(ed->window, shape);
    return result_OK;

  default:
    return result_OK;
  }

  wuss_window_invalidate_visible(ed->window);
  lettering_invalidate_cell(lt, ed->gid);

  return result_OK;
}

/* arrows nudge the glyph; + and - zoom, 1 to 9 show it at that many times
 * actual size */
static result_t lettering_editor_key(lettering_t        *lt,
                                     int                 e,
                                     const wuss_event_t *event)
{
  lettering_editor_t *ed;

  ed = &lt->editors[e];

  switch (event->data.key.code)
  {
  case wuss_KEY_LEFT:
    lettering_apply(lt, LT_OP_NUDGE, -1, 0);
    return result_OK;
  case wuss_KEY_RIGHT:
    lettering_apply(lt, LT_OP_NUDGE, 1, 0);
    return result_OK;
  case wuss_KEY_UP:
    lettering_apply(lt, LT_OP_NUDGE, 0, -1);
    return result_OK;
  case wuss_KEY_DOWN:
    lettering_apply(lt, LT_OP_NUDGE, 0, 1);
    return result_OK;
  case '+':
  case '=':
    lettering_editor_zoom(lt, ed, ed->zoom + 1);
    return result_OK;
  case '-':
    lettering_editor_zoom(lt, ed, ed->zoom - 1);
    return result_OK;
  case '1': case '2': case '3': case '4': case '5': case '6': case '7':
  case '8': case '9':
    lettering_editor_zoom(lt, ed, event->data.key.code - '1');
    return result_OK;
  default:
    return result_WUSS_KEY_UNCLAIMED;
  }
}

/* ----- the preview ----- */

/* every mapped character of the face, in glyph order */
static const char *lettering_charset(lettering_t *lt)
{
  char         *s;
  size_t        len;
  int           gid;
  unsigned long cp;

  if (lt->charset != NULL)
    return lt->charset;

  s = malloc((size_t) lt->count * 4 + 1);
  if (s == NULL)
  {
    wuss_oom(lt->base.wuss);
    return "";
  }

  len = 0;
  for (gid = 0; gid < lt->count; gid++)
    if (bmfont_get_codepoints(lt->font, gid, &cp, 1) > 0 && cp >= 0x20)
      len += (size_t) utf8_encode(cp, s + len);
  s[len] = '\0';

  lt->charset = s;

  return s;
}

static const char *lettering_sample_text(lettering_t *lt, int sample)
{
  const char *text;

  text = lettering_samples[sample].text;

  return (text != NULL) ? text : lettering_charset(lt);
}

/* where the sample text starts, below the text field */
static int lettering_preview_top(const lettering_t *lt)
{
  return 2 * LT_INSET + wuss_std_height(lt->base.wuss, wuss_STD_FIELD);
}

/* the text field's box, and the sample menu's arrow at its right, from the
 * "gright" icons, or a square ">" button if the icon set lacks them */
static box_t lettering_field_box(const lettering_t *lt,
                                 wuss_icon_spec_t  *arrow)
{
  box_t           content;
  box_t           box;
  int             idx;
  const bitmap_t *bm;
  int             w, h;

  wuss_window_get_content_bounds(lt->preview, &content);
  box.x0 = LT_INSET;
  box.y0 = LT_INSET;
  box.x1 = MAX(content.x1 - content.x0 - LT_INSET, LT_INSET + 48);
  box.y1 = LT_INSET + wuss_std_height(lt->base.wuss, wuss_STD_FIELD);

  idx = wuss_iconpool_lookup(lt->base.wuss, "gright");
  bm  = (idx >= 0) ? wuss_iconpool_bitmap(lt->base.wuss, idx) : NULL;
  if (bm == NULL)
  {
    w = h = box.y1 - box.y0;
    wuss_icon_spec_action(arrow,
                          (box_t) BOX_POS_SIZE(box.x1 - w, box.y0, w, h),
                          ">", 0);
  }
  else
  {
    w = bm->size.w;
    h = bm->size.h;
    memset(arrow, 0, sizeof(*arrow));
    arrow->bbox  = (box_t) BOX_POS_SIZE(box.x1 - w,
                                        box.y0 + (box.y1 - box.y0 - h) / 2,
                                        w, h);
    arrow->type  = wuss_ICON_TYPE_BITMAP;
    arrow->flags = wuss_ICON_FLAGS_INTERACTIVE;
    arrow->u.bitmap.name         = "gright";
    arrow->u.bitmap.pressed_name = "gright-p";
  }
  box.x1 -= w + wuss_STD_GAP;

  return box;
}

/* lay the sample out at 1x to wrap at width pixels. The text is set afresh
 * each time, since an edit to a glyph leaves the font pointer the same and
 * would not otherwise move the lines */
static result_t lettering_preview_layout(lettering_t *lt, int width)
{
  result_t rc;

  lt->md.font = lt->font;
  textstyle_apply(&lt->style, &lt->md);
  rc = mdtext_set(&lt->md, lt->custom, (int) strlen(lt->custom), 0);
  if (rc != result_OK)
    return rc;

  return mdtext_layout(&lt->md, width);
}

/* draw the laid-out sample at 1x into a new bitmap of size, on the
 * background colour or, if transparent, on nothing. Free bm->base after */
static result_t lettering_preview_render(lettering_t *lt,
                                         size2d_t     size,
                                         int          transparent,
                                         bitmap_t    *bm)
{
  result_t rc;
  colour_t fg, bg;
  screen_t scr;

  textstyle_colours(&lt->style, &fg, &bg);
  if (transparent)
    bg = colour_rgba(0, 0, 0, 0);

  rc = bitmap_create(NULL, bm, size, pixelfmt_rgba8888, NULL);
  if (rc != result_OK)
    return rc;

  bitmap_clear(bm, bg);
  screen_for_bitmap(&scr, bm);
  scr.clip = (box_t) BOX_POS_SIZE(0, 0, size.w, size.h); /* mdtext_draw picks
                                                          * lines by it */
  mdtext_draw(&lt->md, &scr, POINT(0, 0), fg, bg);

  return result_OK;
}

/* the sample text, set in the face at 1/scale, then scaled up by whole
 * pixels */
static void lettering_preview_redraw(lettering_t        *lt,
                                     const wuss_event_t *event)
{
  result_t       rc;
  screen_t      *scr;
  const box_t   *bounds;
  int            top;
  int            s;
  int            bw, bh;
  bitmap_t       bm;
  box_t          dst;
  screen_scale_t scale;

  scr    = event->data.redraw.scr;
  bounds = event->data.redraw.bounds;
  top    = lettering_preview_top(lt);
  s      = lt->scale;
  bw     = (bounds->x1 - bounds->x0 - 2 * LT_INSET) / s;
  bh     = (bounds->y1 - bounds->y0 - top - LT_INSET) / s;
  if (bw <= 0 || bh <= 0)
    return;

  rc = lettering_preview_layout(lt, bw);
  if (rc == result_OK)
    rc = lettering_preview_render(lt, SIZE2D(bw, bh), 0, &bm);
  if (rc != result_OK)
  {
    wuss_oom(lt->base.wuss);
    return;
  }

  dst.x0     = bounds->x0 + LT_INSET;
  dst.y0     = bounds->y0 + top;
  dst.x1     = dst.x0 + bw * s;
  dst.y1     = dst.y0 + bh * s;
  scale.xmul = s;
  scale.ymul = s;
  scale.xdiv = 1;
  scale.ydiv = 1;
  (void) screen_copy_bitmap_scaled(scr, &dst, &bm, &scale);
  free(bm.base);
}

/* wuss_saveas_save_fn_t: opaque is the lettering_t. Writes the sample as the
 * preview shows it: wrapped at its width and at its scale, but only as tall
 * as the lines */
static result_t lettering_preview_save(const char *path, void *opaque)
{
  result_t     rc;
  lettering_t *lt;
  box_t        content;
  int          s;
  int          bw, bh;
  bitmap_t     bm;
  bitmap_t    *big;

  lt = opaque;
  if (lt->preview == NULL)
    return result_BAD_ARG; /* closed while the Save As was open */

  wuss_window_get_content_bounds(lt->preview, &content);
  s  = lt->scale;
  bw = MAX((content.x1 - content.x0 - 2 * LT_INSET) / s, 1);

  rc = lettering_preview_layout(lt, bw);
  if (rc != result_OK)
    return rc;

  bh = MAX(mdtext_nlines(&lt->md) * mdtext_line_height(&lt->md), 1);
  rc = lettering_preview_render(lt, SIZE2D(bw, bh),
                                wuss_saveas_get_option(lt->pv_saveas), &bm);
  if (rc != result_OK)
    return rc;

  if (s == 1)
  {
    rc = bitmap_save_png(NULL, &bm, path);
    free(bm.base);
    return rc;
  }

  rc = bitmap_resize(NULL, &bm, SIZE2D(bw * s, bh * s),
                     bitmap_resample_NEAREST, 0, &big);
  free(bm.base);
  if (rc != result_OK)
    return rc;

  rc = bitmap_save_png(NULL, big, path);
  bitmap_destroy(NULL, big);

  return rc;
}

/* the glyph of the sample text under p, or -1. Uses the layout of the last
 * redraw, which is what is on screen */
static int lettering_preview_hit(lettering_t *lt, point_t p)
{
  int            s;
  point_t        at;
  int            i;
  point_t        left;
  int            line_y;
  int            next;
  unsigned long  cp;
  point_t        right;
  int            split;
  bmfont_width_t width;

  if (lt->md.text == NULL)
    return -1; /* not drawn yet */

  s    = lt->scale;
  at.x = (p.x - LT_INSET) / s;
  at.y = (p.y - lettering_preview_top(lt)) / s;
  if (p.x < LT_INSET || at.y < 0 ||
      at.y >= mdtext_nlines(&lt->md) * mdtext_line_height(&lt->md))
    return -1;

  /* the caret nearest the point is at one side or the other of the glyph */
  if (!mdtext_find_caret(&lt->md, at, &i) ||
      !mdtext_caret_pos(&lt->md, i, &left))
    return -1;
  line_y = left.y;
  if (left.x > at.x)
  {
    if (i == 0)
      return -1; /* left of the first line */
    i = utf8_prev(lt->md.text, i);
    (void) mdtext_caret_pos(&lt->md, i, &left);
  }
  if (lt->md.text[i] == '\0')
    return -1;

  next = i + utf8_decode(lt->md.text + i, (int) strlen(lt->md.text + i), &cp);
  (void) mdtext_caret_pos(&lt->md, next, &right);
  if (right.y != line_y && cp != ' ')
  {
    /* the line breaks inside a word here, so the caret after the glyph is on
     * the next line: find the glyph's right edge from its width */
    if (bmfont_measure(lt->font, lt->md.text + i, next - i, &lt->md.spacing,
                       INT_MAX, &split, &width) != result_OK)
      return -1;
    right = POINT(left.x + width, left.y);
  }
  if (left.y != line_y || right.y != line_y || left.x > at.x ||
      right.x <= at.x)
    return -1; /* off the end of a line, or beside an aligned one */

  return bmfont_lookup(lt->font, cp);
}

/* open the preview beside the grid, or bring it to the front */
static result_t lettering_preview_open(lettering_t *lt)
{
  result_t         rc;
  wuss_place_t     place;
  size2d_t         screen;
  wuss_icon_spec_t specs[2];
  wuss_icon_t     *icons[2];

  if (lt->preview != NULL)
  {
    wuss_window_restack(lt->preview, wuss_ZORDER_FRONT);
    return wuss_set_focus(lt->base.wuss, lt->preview);
  }

  place = task_place_after(lt->base.window);
  wuss_get_screen_size(lt->base.wuss, &screen);
  rc = wuss_window_create_at(lt->base.delegate, &place, SIZE2D(480, 240),
                             "Preview",
                             (wuss_WINDOW_DEFAULT &
                              ~(wuss_WINDOW_HSCROLL | wuss_WINDOW_VSCROLL)) |
                             wuss_WINDOW_FOCUSABLE,
                             wuss_BACKDROP_COLOUR(wuss_COLOUR_WINDOW),
                             screen, SIZE2D(160, 96), &lt->preview);
  if (rc != result_OK)
    return rc;
  lettering_title(lt);

  wuss_icon_spec_writable(&specs[0], lettering_field_box(lt, &specs[1]),
                          lt->custom, LT_CUSTOM_MAX, 0);
  rc = wuss_icon_create_array(lt->preview, specs, 2, icons);
  if (rc != result_OK)
    return rc;

  lt->field = icons[0];
  lt->arrow = icons[1];

  return wuss_set_focus(lt->base.wuss, lt->preview);
}

/* ----- grid scale ----- */

/* a grid cell: the glyph at grid_scale, under its codepoint label */
static size2d_t lettering_grid_cell(const lettering_t *lt)
{
  return SIZE2D(MAX(lt->w * lt->grid_scale, lt->label_w) + 2 * LT_PAD,
                lt->label_h + 3 * LT_PAD + lt->h * lt->grid_scale);
}

/* rescale the grid, and fit its window to the new cells, keeping the column
 * count the user has */
static void lettering_set_grid_scale(lettering_t *lt, int scale)
{
  int cols;

  cols = wuss_gridview_get_columns(lt->gv);
  if (cols < 1)
    cols = LT_GRID_COLS;

  lt->grid_scale = scale;
  wuss_menu_tick_exclusive_live(lt->base.menu_handle, &lt->grid_scale_menu,
                                scale - 1);
  wuss_gridview_set_cell_size(lt->gv, lettering_grid_cell(lt));
  wuss_gridview_fit_window(lt->gv, cols, LT_GRID_ROWS, NULL);
}

/* ----- face info ----- */

enum
{
  LT_INFO_FACE,
  LT_INFO_CELL,
  LT_INFO_GLYPHS,
  LT_INFO_CHARS,
  LT_INFO_ADVANCE,
  LT_INFO__COUNT
};

#define LT_INFO_VALUE 32 /* bytes of each value but the face's leaf */

/* make the info dialogue, or refill it with the face as it is now */
static result_t lettering_info_update(lettering_t *lt)
{
  static const char *const labels[LT_INFO__COUNT] =
  {
    "Face", "Cell size", "Glyphs", "Characters", "Advance widths"
  };

  wuss_info_row_t rows[LT_INFO__COUNT];
  char            values[LT_INFO__COUNT][LT_INFO_VALUE];
  int             ascent;
  int             chars;
  int             inked;
  int             lo, hi;
  int             gid;
  bmfont_width_t  adv;
  char            a[numfmt_GROUPED_MAX];
  char            b[numfmt_GROUPED_MAX];
  int             i;

  bmfont_get_info(lt->font, NULL, NULL, &ascent, NULL);

  chars = 0;
  inked = 0;
  lo    = INT_MAX;
  hi    = 0;
  for (gid = 0; gid < lt->count; gid++)
  {
    chars += bmfont_get_codepoints(lt->font, gid, NULL, 0);
    inked += letteringface_inked(lt->font, gid);
    adv    = bmfont_get_advance(lt->font, gid);
    if (adv > 0)
    {
      lo = MIN(lo, adv);
      hi = MAX(hi, adv);
    }
  }

  snprintf(values[LT_INFO_CELL], LT_INFO_VALUE, "%d x %d, baseline %d",
           lt->w, lt->h, ascent);
  numfmt_grouped((unsigned long long) inked, a);
  numfmt_grouped((unsigned long long) lt->count, b);
  snprintf(values[LT_INFO_GLYPHS], LT_INFO_VALUE, "%s defined of %s", a, b);
  snprintf(values[LT_INFO_CHARS], LT_INFO_VALUE, "%s mapped",
           numfmt_grouped((unsigned long long) chars, a));
  if (hi == 0)
    snprintf(values[LT_INFO_ADVANCE], LT_INFO_VALUE, "None");
  else if (lo == hi)
    snprintf(values[LT_INFO_ADVANCE], LT_INFO_VALUE, "%d", lo);
  else
    snprintf(values[LT_INFO_ADVANCE], LT_INFO_VALUE, "%d to %d", lo, hi);

  for (i = 0; i < LT_INFO__COUNT; i++)
  {
    rows[i].label = labels[i];
    rows[i].value = values[i];
  }
  rows[LT_INFO_FACE].value = lt->base.path[0] ? path_leaf(lt->base.path) :
                             "<Untitled>";

  if (lt->info == NULL)
    return wuss_info_create(lt->base.delegate, "Face information", rows,
                            LT_INFO__COUNT, &lt->info);

  return wuss_info_set_rows(lt->info, rows, LT_INFO__COUNT);
}

/* ----- the Characters box ----- */

/* whether p starts "U+" and a hex digit */
static int lettering_is_uplus(const char *p)
{
  return (p[0] == 'U' || p[0] == 'u') && p[1] == '+' &&
         isxdigit((unsigned char) p[2]);
}

/* parse text as a glyph's codepoints: U+0041, ranges such as U+0391..U+03A9
 * and the characters themselves, apart by commas or spaces. Returns the
 * count, -1 for a token that does not parse or -2 for more than max, with
 * *bad at the token */
static int lettering_parse_cps(const char    *text,
                               unsigned long *cps,
                               int            max,
                               const char   **bad)
{
  int           n;
  const char   *p;
  char         *end;
  unsigned long first;
  unsigned long last;

  n = 0;
  p = text;
  while (*p != '\0')
  {
    if (*p == ',' || *p == ' ')
    {
      p++;
      continue;
    }

    *bad = p;
    if (lettering_is_uplus(p))
    {
      first = strtoul(p + 2, &end, 16);
      last  = first;
      p     = end;
      if (p[0] == '.' && p[1] == '.')
      {
        if (!lettering_is_uplus(p + 2))
          return -1;
        last = strtoul(p + 4, &end, 16);
        p    = end;
      }
      if (last < first || last > 0x10FFFF ||
          (*p != '\0' && *p != ',' && *p != ' '))
        return -1;
    }
    else
    {
      /* a character: write a comma or a space as U+002C or U+0020 */
      p   += utf8_decode(p, (int) strlen(p), &first);
      last = first;
    }

    for (; first <= last; first++)
    {
      if (n == max)
        return -2;
      cps[n++] = first;
    }
  }

  return n;
}

/* promptbox_fill_fn_t: the codepoints of the one glyph that the Edit menu
 * acts on, with runs as ranges. opaque is the lettering_t */
static void lettering_chars_fill(char *text, size_t size, void *opaque)
{
  lettering_t  *lt;
  unsigned long cps[LT_CHARS_MAX];
  int           n;
  size_t        len;
  int           i;
  int           j;
  int           w;

  lt = opaque;

  lt->chars_gid = lettering_sole_target(lt);
  if (lt->chars_gid < 0)
    return;

  /* ponytail: shows at most LT_CHARS_MAX codepoints, or what fits the field,
   * so OK on a glyph with more drops the rest; grow both if fonts need it */
  n   = MIN(bmfont_get_codepoints(lt->font, lt->chars_gid, cps,
                                  LT_CHARS_MAX), LT_CHARS_MAX);
  len = 0;
  for (i = 0; i < n; i = j)
  {
    for (j = i + 1; j < n && cps[j] == cps[j - 1] + 1; j++)
      ;
    if (j - i == 1)
      w = snprintf(text + len, size - len, "%sU+%04lX", i ? ", " : "",
                   cps[i]);
    else
      w = snprintf(text + len, size - len, "%sU+%04lX..U+%04lX",
                   i ? ", " : "", cps[i], cps[j - 1]);
    if (w < 0 || (size_t) w >= size - len)
    {
      text[len] = '\0'; /* no part entries */
      break;
    }
    len += (size_t) w;
  }
}

/* promptbox_accept_fn_t: give the glyph the codepoints in text, as one
 * undo step. Any mapped to another glyph move. opaque is the lettering_t */
static result_t lettering_chars_accept(const char *text, void *opaque)
{
  result_t      rc;
  lettering_t  *lt;
  int           gid;
  const char   *bad;
  unsigned long cps[LT_CHARS_MAX];
  int           n;
  char          message[160];
  int           moved;
  unsigned long moved_cp;
  int           moved_from;
  int           i;
  int           other;

  lt  = opaque;
  gid = lt->chars_gid;
  if (gid < 0 || gid >= lt->count)
    return result_OK;

  bad = text;
  n   = lettering_parse_cps(text, cps, LT_CHARS_MAX, &bad);
  if (n < 0)
  {
    if (n == -2)
      snprintf(message, sizeof(message),
               "A glyph can have at most %d characters.", LT_CHARS_MAX);
    else
      snprintf(message, sizeof(message),
               "'%.*s' is not a character. Write U+0041, a range such as "
               "U+0391..U+03A9, or the characters themselves.",
               (int) strcspn(bad, ", "), bad);
    lettering_report(lt->base.wuss, message);
    return result_OK;
  }

  /* note what moves from other glyphs, before it does */
  moved      = 0;
  moved_cp   = 0;
  moved_from = -1;
  for (i = 0; i < n; i++)
  {
    other = bmfont_lookup(lt->font, cps[i]);
    if (other < 0 || other == gid)
      continue;
    if (moved++ == 0)
    {
      moved_cp   = cps[i];
      moved_from = other;
    }
  }

  lettering_end_stroke(lt);
  if (lettering_begin_map(lt) != result_OK)
  {
    wuss_oom(lt->base.wuss); /* nothing has changed yet */
    return result_OK;
  }
  rc = bmfont_set_codepoints(lt->font, gid, cps, n);
  lettering_commit(lt, 0); /* only OOM fails, and leaves a valid cmap */
  lettering_refresh(lt);
  lettering_menu_update(lt); /* the Edit row names the glyph's character */
  if (rc != result_OK)
    return rc;

  if (moved == 1)
    snprintf(message, sizeof(message), "U+%04lX moved from glyph %d.",
             moved_cp, moved_from);
  else if (moved > 1)
    snprintf(message, sizeof(message),
             "%d characters moved from other glyphs.", moved);
  if (moved > 0)
    lettering_report(lt->base.wuss, message);

  return result_OK;
}

/* ----- the Find box ----- */

/* promptbox_fill_fn_t: start empty */
static void lettering_find_fill(char *text, size_t size, void *opaque)
{
  NOT_USED(text);
  NOT_USED(size);
  NOT_USED(opaque);
}

/* promptbox_accept_fn_t: select the glyph of the first character in
 * text, written as for the Characters box. opaque is the lettering_t */
static result_t lettering_find_accept(const char *text, void *opaque)
{
  lettering_t  *lt;
  const char   *bad;
  unsigned long cps[LT_CHARS_MAX];
  int           n;
  char          message[160];
  int           gid;

  lt  = opaque;
  bad = text;
  n   = lettering_parse_cps(text, cps, LT_CHARS_MAX, &bad);
  if (n == 0)
    return result_OK;

  if (n == -1)
  {
    snprintf(message, sizeof(message),
             "'%.*s' is not a character. Write U+0041 or the character "
             "itself.", (int) strcspn(bad, ", "), bad);
    lettering_report(lt->base.wuss, message);
    return result_OK;
  }

  /* n == -2 had more than LT_CHARS_MAX, but cps[0] is good */
  gid = bmfont_lookup(lt->font, cps[0]);
  if (gid < 0)
  {
    snprintf(message, sizeof(message), "U+%04lX is not in this face.",
             cps[0]);
    lettering_report(lt->base.wuss, message);
    return result_OK;
  }

  wuss_gridview_select(lt->gv, gid);
  lettering_menu_update(lt);

  return result_OK;
}

/* ----- the Populate box ----- */

/* promptbox_fill_fn_t: start with an example, to show the format */
static void lettering_populate_fill(char *text, size_t size, void *opaque)
{
  NOT_USED(opaque);

  snprintf(text, size, "U+0100, 128");
}

/* parse text as a base, U+0100 or the character itself, and a decimal
 * length, apart by commas or spaces. Returns zero if it does not parse or
 * the range is too long or leaves Unicode */
static int lettering_parse_range(const char    *text,
                                 unsigned long *base,
                                 int           *length)
{
  const char *p;
  char       *end;
  long        n;

  p = text + strspn(text, " ");
  if (*p == '\0')
    return 0;

  if (lettering_is_uplus(p))
  {
    *base = strtoul(p + 2, &end, 16);
    p     = end;
  }
  else
  {
    p += utf8_decode(p, (int) strlen(p), base);
  }

  if (*p != ',' && *p != ' ')
    return 0;
  p += strspn(p, ", ");
  if (!isdigit((unsigned char) *p))
    return 0;
  n = strtol(p, &end, 10);
  if (end[strspn(end, " ")] != '\0')
    return 0;

  if (n < 1 || n > LT_POPULATE_MAX || *base > 0x10FFFF ||
      (unsigned long) n > 0x10FFFF - *base + 1)
    return 0;

  *length = (int) n;
  return 1;
}

/* give each of the length codepoints from base a box glyph, unless it has a
 * glyph already, as one undo step. Undo leaves any rows added, blank */
static result_t lettering_populate(lettering_t  *lt,
                                   unsigned long base,
                                   int           length)
{
  result_t rc;
  int     *gids;
  int      need;
  int      first;
  int      i;

  lettering_end_stroke(lt);

  gids = malloc((size_t) length * sizeof(*gids));
  if (gids == NULL)
    return result_OOM;

  need  = letteringface_populate_plan(lt->font, base, length, gids);
  first = -1;
  for (i = 0; i < length && first < 0; i++)
    first = gids[i];
  if (first < 0)
  {
    lettering_report(lt->base.wuss,
                     "Every character in that range already has a glyph.");
    rc = result_OK;
    goto exit;
  }

  /* make the cmap explicit, so that new rows and advances map nothing */
  rc = lettering_move_codepoints(lt, 0, 0);
  if (rc != result_OK)
    goto exit;

  if (need > lt->count)
  {
    rc = lettering_add_rows(lt, DIVIDE_ROUNDING_UP(need - lt->count, 32));
    if (rc != result_OK)
      goto exit;
  }

  rc = lettering_begin_map(lt);
  if (rc != result_OK)
    goto exit;

  for (i = 0; i < length && rc == result_OK; i++)
  {
    if (gids[i] < 0)
      continue;
    (void) lettering_touch(lt, gids[i]);
    rc = letteringface_populate(lt->font, gids[i], base + (unsigned long) i);
  }

  lettering_commit(lt, 0); /* only OOM fails, and leaves a valid cmap */
  lettering_refresh(lt);
  wuss_gridview_select(lt->gv, first);
  lettering_menu_update(lt);

exit:
  free(gids);

  return rc;
}

/* promptbox_accept_fn_t: opaque is the lettering_t */
static result_t lettering_populate_accept(const char *text, void *opaque)
{
  lettering_t  *lt;
  unsigned long base;
  int           length;
  char          message[160];

  lt = opaque;

  if (!lettering_parse_range(text, &base, &length))
  {
    snprintf(message, sizeof(message),
             "Write the first character and how many, such as U+0100, 128. "
             "The most is %d at a time, up to U+10FFFF.", LT_POPULATE_MAX);
    lettering_report(lt->base.wuss, message);
    return result_OK;
  }

  return lettering_populate(lt, base, length);
}

/* ----- compact ----- */

/* copy glyph from's advance and ink to glyph to, and give it from's
 * codepoints */
static void lettering_compact_move(lettering_t *lt, int from, int to)
{
  int x, y;

  bmfont_set_advance(lt->font, to, bmfont_get_advance(lt->font, from));
  for (y = 0; y < lt->h; y++)
    for (x = 0; x < lt->w; x++)
      bmfont_set_ink(lt->font, to, x, y, bmfont_get_ink(lt->font, from, x, y));
  if (lettering_move_codepoints(lt, from, to) != result_OK)
    wuss_oom(lt->base.wuss); /* the glyph moved; its codepoints stay */
}

/* discard the empty glyphs, sort the rest by codepoint into the first
 * cells, then remove the rows left unused. Empty glyphs have no ink and no
 * space character. Their codepoints become unmapped. Not undoable */
static result_t lettering_compact(lettering_t *lt)
{
  result_t            rc;
  int                *map;
  int                 changes;
  int                 n;
  int                 gid;
  int                 count;
  int                 x, y;
  int                 rows;
  int                 i;
  lettering_editor_t *ed;

  lettering_end_stroke(lt);

  map = malloc((size_t) lt->count * sizeof(*map));
  if (map == NULL)
    return result_OOM;

  changes = letteringface_compacts(lt->font, map);
  if (changes <= 0)
  {
    free(map);
    return (changes < 0) ? result_OOM : result_OK;
  }

  n = 0;
  for (gid = 0; gid < lt->count; gid++)
    if (map[gid] >= 0)
      n++;

  /* make the cmap explicit, so that it stays put as advances change, and
   * add scratch rows to sort the glyphs through */
  if (lettering_move_codepoints(lt, 0, 0) != result_OK ||
      bmfont_add_rows(lt->font, MAX(1, DIVIDE_ROUNDING_UP(n, 32))) !=
      result_OK)
  {
    free(map);
    return result_OOM; /* nothing has moved yet */
  }

  /* a glyph moves to scratch first, so that it never lands on one not yet
   * moved */
  for (gid = 0; gid < lt->count; gid++)
    if (map[gid] >= 0)
      lettering_compact_move(lt, gid, lt->count + map[gid]);
  for (i = 0; i < n; i++)
    lettering_compact_move(lt, lt->count + i, i);

  /* the cells after the last glyph are blank, as a new row's are */
  count = bmfont_get_count(lt->font);
  for (gid = n; gid < count; gid++)
  {
    bmfont_set_advance(lt->font, gid, lt->w - 1);
    for (y = 0; y < lt->h; y++)
      for (x = 0; x < lt->w; x++)
        bmfont_set_ink(lt->font, gid, x, y, 0);
    (void) bmfont_set_codepoints(lt->font, gid, NULL, 0); /* only unmaps */
  }

  rows = count / 32 - MAX(1, DIVIDE_ROUNDING_UP(n, 32));
  if (rows > 0)
    (void) bmfont_remove_rows(lt->font, rows); /* in range, so cannot fail */
  lt->count     = bmfont_get_count(lt->font);
  lt->map_dirty = 1;
  lettering_forget(lt);

  /* editors follow their glyphs, or close with them */
  for (i = 0; i < LT_EDITORS; i++)
  {
    ed = &lt->editors[i];
    if (ed->window == NULL)
      continue;
    if (map[ed->gid] >= 0)
    {
      ed->gid = map[ed->gid];
      continue;
    }
    wuss_window_destroy(ed->window);
    ed->window = NULL;
    if (lt->target == i)
      lt->target = -1;
  }
  lt->chars_gid = (lt->chars_gid >= 0) ? map[lt->chars_gid] : -1;
  lt->drag_gid  = -1;
  free(map);

  rc = lettering_alloc_pending(lt);
  if (rc != result_OK)
    return rc;

  wuss_gridview_clear_selection(lt->gv);
  rc = wuss_gridview_set_count(lt->gv, lt->count);
  if (rc != result_OK)
    return rc;

  lettering_refresh(lt);

  return result_OK;
}

/* ----- menus ----- */

/* shade the row, for the next open and, if open, on screen */
static void lettering_enable(lettering_t       *lt,
                             const wuss_menu_t *menu,
                             int                index,
                             int                enabled)
{
  wuss_menu_disable_item_live(lt->base.menu_handle, menu, index, !enabled);
}

/* name what the Edit rows act on: "Edit 'A'" for one glyph with a printable
 * codepoint, "Selection" for other grid selections, else "Edit" */
static void lettering_edit_label(lettering_t *lt)
{
  int           i;
  int           gid;
  int           many;
  unsigned long cp;
  int           len;

  i    = 0;
  gid  = lettering_next_target(lt, &i);
  many = lettering_next_target(lt, &i) >= 0;

  if (gid >= 0 && !many && bmfont_get_codepoints(lt->font, gid, &cp, 1) > 0 &&
      cp > 0x20 && (len = utf8_encode(cp, lt->edit_label + 6)) > 0)
  {
    memcpy(lt->edit_label, "Edit '", 6);
    lt->edit_label[6 + len]     = '\'';
    lt->edit_label[6 + len + 1] = '\0';
  }
  else
  {
    snprintf(lt->edit_label, sizeof(lt->edit_label), "%s",
             gid >= 0 && lt->target < 0 ? "Selection" : "Edit");
  }

  wuss_menu_set_item_text_live(lt->base.menu_handle, &lt->base.menu,
                               LT_MENU_EDIT, lt->edit_label);
  wuss_menu_set_item_text_live(lt->base.menu_handle, &lt->glyph_menu,
                               LT_GLYPH_EDIT, lt->edit_label);
}

/* whether bmfont_resize accepts the cell menu's row index */
static int lettering_cell_edit_fits(const lettering_t *lt, int index)
{
  return letteringface_cell_edit_fits(lt->font,
                                      lettering_cell_edits[index].left,
                                      lettering_cell_edits[index].top,
                                      lettering_cell_edits[index].right,
                                      lettering_cell_edits[index].bottom);
}

/* grey out what does nothing for the target, before the menu opens, after a
 * pick (an ADJUST pick leaves it open) or before a shortcut is dispatched */
static void lettering_menu_update(lettering_t *lt)
{
  int i;
  int targets;
  int ascent;
  int edges[4];

  i       = 0;
  targets = lettering_next_target(lt, &i) >= 0;
  bmfont_get_info(lt->font, NULL, NULL, &ascent, NULL);

  lettering_edit_label(lt);
  lettering_enable(lt, &lt->edit_menu, LT_EDIT_UNDO, lt->pos > 0);
  lettering_enable(lt, &lt->edit_menu, LT_EDIT_REDO, lt->pos < lt->nsteps);
  lettering_enable(lt, &lt->edit_menu, LT_EDIT_COPY, targets);
  lettering_enable(lt, &lt->edit_menu, LT_EDIT_PASTE,
                   targets && g.clip.ink != NULL);
  lettering_enable(lt, &lt->edit_menu, LT_EDIT_CLEAR, targets);
  lettering_enable(lt, &lt->edit_menu, LT_EDIT_TRANSFORM, targets);
  lettering_enable(lt, &lt->edit_menu, LT_EDIT_CHARACTERS,
                   lettering_sole_target(lt) >= 0);
  lettering_enable(lt, &lt->edit_menu, LT_EDIT_SELECT_ALL, lt->target < 0);
  lettering_enable(lt, &lt->edit_menu, LT_EDIT_SELECT_NONE,
                   lt->target < 0 && wuss_gridview_selected_count(lt->gv) > 0);
  lettering_enable(lt, &lt->edit_menu, LT_EDIT_FIND, lt->target < 0);
  wuss_menu_tick_exclusive_live(lt->base.menu_handle, &lt->nib_menu, g.nib);
  wuss_menu_tick_exclusive_live(lt->base.menu_handle, &lt->nib_size_menu,
                                g.nib_size - LT_NIB_SIZE_MIN);
  lettering_enable(lt, &lt->glyph_menu, LT_GLYPH_NIB_SIZE,
                   g.nib != LT_NIB_PENCIL);
  lettering_enable(lt, &lt->glyph_menu, LT_GLYPH_INVERT, targets);
  lettering_enable(lt, &lt->glyph_menu, LT_GLYPH_FLIP_H, targets);
  lettering_enable(lt, &lt->glyph_menu, LT_GLYPH_FLIP_V, targets);
  lettering_enable(lt, &lt->face_menu, LT_FACE_RAISE,
                   ascent > 1 &&
                   ascent - 1 < letteringface_cell_bottom(lt->font));
  lettering_enable(lt, &lt->face_menu, LT_FACE_LOWER,
                   ascent + 1 < letteringface_cell_bottom(lt->font));
  lettering_enable(lt, &lt->face_menu, LT_FACE_TRIM,
                   letteringface_trim_edges(lt->font, edges));
  lettering_enable(lt, &lt->face_menu, LT_FACE_COMPACT,
                   letteringface_compacts(lt->font, NULL));
  for (i = 0; i < LT_CELL_EDITS; i++)
    lettering_enable(lt, &lt->cell_menu, i, lettering_cell_edit_fits(lt, i));
}

/* taskapp_desc_t::open_menu: the icon bar menu's "Open face" submenu,
 * fetched each time as the fontmenu may have been rebuilt elsewhere. The
 * symbol font is no text font but is as editable as any */
static const wuss_menu_t *lettering_fontmenu(wuss_t *wuss)
{
  return wuss_fontmenu_menu(wuss,
                            pathf("%s/resources/bmfonts",
                                  wuss_get_resources(wuss)),
                            "Face",
                            wuss_FONTMENU_NESTED | wuss_FONTMENU_SYSTEM);
}

/* taskapp_desc_t::open_select: open the face picked from the fontmenu */
static result_t lettering_fontmenu_select(wuss_t             *wuss,
                                          const wuss_event_t *event)
{
  const char *label;
  char        path[DPTLIB_MAXPATH];

  label = wuss_fontmenu_selected(wuss, event);
  if (label == NULL)
    return result_OK;

  if (bmfontfamily_label_path(pathf("%s/resources/bmfonts",
                                    wuss_get_resources(wuss)),
                              label, path, sizeof(path)) != result_OK)
    return result_OK;

  return lettering_open(wuss, path);
}

static void lettering_menus_build(lettering_t *lt)
{
  wuss_menu_item_t *items;
  int               i;

  items = lt->edit_items;
  WUSS_MENU_ITEM_SHORTCUT(items, LT_EDIT_UNDO, "Undo", wuss_MENU_ITEM_NONE,
                          "F8");
  WUSS_MENU_ITEM_SHORTCUT(items, LT_EDIT_REDO, "Redo", wuss_MENU_ITEM_NONE,
                          "F9");
  WUSS_MENU_ITEM_SHORTCUT(items, LT_EDIT_COPY, "Copy", wuss_MENU_ITEM_DASHED,
                          "^C");
  WUSS_MENU_ITEM_SHORTCUT(items, LT_EDIT_PASTE, "Paste", wuss_MENU_ITEM_NONE,
                          "^V");
  WUSS_MENU_ITEM_SHORTCUT(items, LT_EDIT_CLEAR, "Clear", wuss_MENU_ITEM_DASHED,
                          "DEL");
  WUSS_MENU_ITEM_WINDOW(items, LT_EDIT_TRANSFORM, "Transform",
                        wuss_MENU_ITEM_PRE_OPEN,
                        letteringtransform_window(lt->transform));
  WUSS_MENU_ITEM_WINDOW(items, LT_EDIT_CHARACTERS, "Characters",
                        wuss_MENU_ITEM_PRE_OPEN, promptbox_window(lt->chars));
  WUSS_MENU_ITEM_SHORTCUT(items, LT_EDIT_SELECT_ALL, "Select all",
                          wuss_MENU_ITEM_DASHED, "^A");
  WUSS_MENU_ITEM_SHORTCUT(items, LT_EDIT_SELECT_NONE, "Clear selection",
                          wuss_MENU_ITEM_NONE, "^Z");
  WUSS_MENU_ITEM_WINDOW(items, LT_EDIT_FIND, "Find", wuss_MENU_ITEM_DASHED |
                        wuss_MENU_ITEM_PRE_OPEN,
                        promptbox_window(lt->find));
  items[LT_EDIT_FIND].shortcut = "F4"; /* opens the box on its own */
  WUSS_MENU_TITLE(lt->edit_menu, "Edit", items, LT_EDIT__COUNT);

  items = lt->face_items;
  WUSS_MENU_ITEM(items, LT_FACE_ADD_ROW, "Add row", wuss_MENU_ITEM_NONE);
  WUSS_MENU_ITEM_WINDOW(items, LT_FACE_POPULATE, "Populate",
                        wuss_MENU_ITEM_PRE_OPEN,
                        promptbox_window(lt->populate));
  WUSS_MENU_ITEM_MENU(items, LT_FACE_CELL, "Cell", wuss_MENU_ITEM_NONE,
                      &lt->cell_menu);
  WUSS_MENU_ITEM(items, LT_FACE_TRIM, "Trim", wuss_MENU_ITEM_NONE);
  WUSS_MENU_ITEM(items, LT_FACE_COMPACT, "Compact", wuss_MENU_ITEM_NONE);
  WUSS_MENU_ITEM(items, LT_FACE_RAISE, "Raise baseline",
                 wuss_MENU_ITEM_DASHED);
  WUSS_MENU_ITEM(items, LT_FACE_LOWER, "Lower baseline", wuss_MENU_ITEM_NONE);
  WUSS_MENU_TITLE(lt->face_menu, "Face", items, LT_FACE__COUNT);

  for (i = 0; i < LT_CELL_EDITS; i++)
    WUSS_MENU_ITEM(lt->cell_items, i, lettering_cell_edits[i].label,
                   (i == 4) ? wuss_MENU_ITEM_DASHED : wuss_MENU_ITEM_NONE);
  WUSS_MENU_TITLE(lt->cell_menu, "Cell", lt->cell_items, LT_CELL_EDITS);

  strcpy(lt->edit_label, "Edit");
  items = lt->menu_items;
  WUSS_MENU_ITEM_WINDOW(items, LT_MENU_INFO, "Info", wuss_MENU_ITEM_PRE_OPEN,
                        wuss_info_window(lt->info));
  taskapp_save_row(&lt->base, items, LT_MENU_SAVE, wuss_MENU_ITEM_NONE);
  WUSS_MENU_ITEM_MENU(items, LT_MENU_EDIT, lt->edit_label, wuss_MENU_ITEM_NONE,
                      &lt->edit_menu);
  WUSS_MENU_ITEM(items, LT_MENU_PREVIEW, "Preview", wuss_MENU_ITEM_DASHED);
  WUSS_MENU_ITEM_MENU(items, LT_MENU_SCALE, "Scale", wuss_MENU_ITEM_NONE,
                      &lt->grid_scale_menu);
  WUSS_MENU_ITEM_MENU(items, LT_MENU_FACE, "Face", wuss_MENU_ITEM_NONE,
                      &lt->face_menu);
  WUSS_MENU_TITLE(lt->base.menu, "Lettering", items, LT_MENU__COUNT);

  items = lt->glyph_items;
  WUSS_MENU_ITEM_MENU(items, LT_GLYPH_EDIT, lt->edit_label,
                      wuss_MENU_ITEM_NONE, &lt->edit_menu);
  WUSS_MENU_ITEM_MENU(items, LT_GLYPH_NIB, "Nib", wuss_MENU_ITEM_NONE,
                      &lt->nib_menu);
  WUSS_MENU_ITEM_MENU(items, LT_GLYPH_NIB_SIZE, "Nib size", wuss_MENU_ITEM_NONE,
                      &lt->nib_size_menu);
  WUSS_MENU_ITEM_SHORTCUT(items, LT_GLYPH_INVERT, "Invert",
                          wuss_MENU_ITEM_DASHED, "^I");
  WUSS_MENU_ITEM_SHORTCUT(items, LT_GLYPH_FLIP_H, "Flip horizontally",
                          wuss_MENU_ITEM_NONE, WUSS_MENU_SHIFT "H");
  WUSS_MENU_ITEM_SHORTCUT(items, LT_GLYPH_FLIP_V, "Flip vertically",
                          wuss_MENU_ITEM_NONE, WUSS_MENU_SHIFT "V");
  WUSS_MENU_TITLE(lt->glyph_menu, "Glyph", items, LT_GLYPH__COUNT);

  for (i = 0; i < LT_NIB__COUNT; i++)
    WUSS_MENU_ITEM(lt->nib_items, i, lettering_nib_names[i],
                   wuss_MENU_ITEM_NONE);
  WUSS_MENU_TITLE(lt->nib_menu, "Nib", lt->nib_items, LT_NIB__COUNT);

  for (i = 0; i < LT_NIB_SIZES; i++)
    WUSS_MENU_ITEM(lt->nib_size_items, i, lettering_nib_size_names[i],
                   wuss_MENU_ITEM_NONE);
  WUSS_MENU_TITLE(lt->nib_size_menu, "Nib size", lt->nib_size_items,
                  LT_NIB_SIZES);

  for (i = 0; i < LT_SCALES; i++)
    WUSS_MENU_ITEM(lt->grid_scale_items, i, lettering_scale_names[i],
                   wuss_MENU_ITEM_NONE);
  WUSS_MENU_TITLE(lt->grid_scale_menu, "Scale", lt->grid_scale_items,
                  LT_SCALES);
  wuss_menu_tick_exclusive(&lt->grid_scale_menu, lt->grid_scale - 1);

  for (i = 0; i < LT_SAMPLES; i++)
    WUSS_MENU_ITEM(lt->sample_items, i,
                   (lettering_samples[i].name != NULL) ?
                     lettering_samples[i].name : lettering_samples[i].text,
                   wuss_MENU_ITEM_NONE);
  for (i = 0; i < LT_QUOTES; i++)
    WUSS_MENU_ITEM(lt->quote_items, i, lettering_quotes[i].name,
                   wuss_MENU_ITEM_NONE);
  WUSS_MENU_TITLE(lt->quote_menu, "Quotes", lt->quote_items, LT_QUOTES);
  for (i = 0; i < LT_LANGUAGES; i++)
    WUSS_MENU_ITEM(lt->language_items, i, lettering_languages[i].name,
                   wuss_MENU_ITEM_NONE);
  WUSS_MENU_TITLE(lt->language_menu, "Languages", lt->language_items,
                  LT_LANGUAGES);
  WUSS_MENU_ITEM_MENU(lt->sample_items, LT_SAMPLES, "Quotes",
                      wuss_MENU_ITEM_NONE, &lt->quote_menu);
  WUSS_MENU_ITEM_MENU(lt->sample_items, LT_SAMPLES + 1, "Languages",
                      wuss_MENU_ITEM_NONE, &lt->language_menu);
  WUSS_MENU_TITLE(lt->sample_menu, "Sample", lt->sample_items,
                  LT_SAMPLES + 2);

  for (i = 0; i < LT_SCALES; i++)
    WUSS_MENU_ITEM(lt->scale_items, i, lettering_scale_names[i],
                   wuss_MENU_ITEM_NONE);
  WUSS_MENU_TITLE(lt->scale_menu, "Scale", lt->scale_items, LT_SCALES);

  WUSS_MENU_ITEM_SHORTCUT(lt->pv_items, LT_PV_SAVE, "Save", wuss_MENU_ITEM_NONE,
                          "F3");
  wuss_saveas_attach(lt->pv_saveas, &lt->pv_items[LT_PV_SAVE]);
  WUSS_MENU_ITEM_MENU(lt->pv_items, LT_PV_SCALE, "Scale", wuss_MENU_ITEM_NONE,
                      &lt->scale_menu);
  WUSS_MENU_ITEM_WINDOW(lt->pv_items, LT_PV_SPACING, "Spacing",
                        wuss_MENU_ITEM_PRE_OPEN,
                        wuss_dialogue_window(lt->style.spacing_dlg.dialogue));
  WUSS_MENU_ITEM_MENU(lt->pv_items, LT_PV_ALIGN, "Alignment",
                      wuss_MENU_ITEM_NONE, &lt->style.align_menu);
  WUSS_MENU_ITEM_MENU(lt->pv_items, LT_PV_COLOURS, "Colours",
                      wuss_MENU_ITEM_NONE, &lt->style.colours_menu);
  WUSS_MENU_ITEM(lt->pv_items, LT_PV_MONO, "Monospace", wuss_MENU_ITEM_DASHED);
  WUSS_MENU_ITEM(lt->pv_items, LT_PV_RESET, "Reset", wuss_MENU_ITEM_DASHED);
  WUSS_MENU_TITLE(lt->pv_menu, "Preview", lt->pv_items, LT_PV__COUNT);
}

/* set the preview's options to how a face opens */
static void lettering_pv_defaults(lettering_t *lt)
{
  lt->scale = 1;
  lt->mono  = 0;
  textstyle_reset(&lt->style);
}

/* confdlg_applied_fn_t: the Spacing dialogue changed the preview's style */
static result_t lettering_spacing_applied(lettering_t *lt, int old)
{
  NOT_USED(old);

  if (lt->preview != NULL)
    wuss_window_invalidate_visible(lt->preview);

  return result_OK;
}

/* tick the preview's options, in the menus and, if open, on screen */
static void lettering_pv_ticks(lettering_t *lt)
{
  wuss_menu_tick_exclusive_live(lt->base.menu_handle, &lt->scale_menu,
                                lt->scale - 1);
  textstyle_ticks(&lt->style, lt->base.menu_handle);
  wuss_menu_tick_item_live(lt->base.menu_handle, &lt->pv_menu, LT_PV_MONO,
                           lt->mono);
}

/* wuss_EVENT_PRE_SUBMENU_OPEN, for the Colours rows: point the shared colour
 * menu at the row's colour */
static result_t lettering_pre_submenu_open(lettering_t        *lt,
                                           const wuss_event_t *event)
{
  result_t rc;

  if (!textstyle_pre_submenu_open(&lt->style, event, &rc))
    return result_OK;

  return rc;
}

static result_t lettering_edit_select(lettering_t *lt, int index)
{
  switch (index)
  {
  case LT_EDIT_UNDO:
    lettering_undo(lt);
    break;
  case LT_EDIT_REDO:
    lettering_redo(lt);
    break;
  case LT_EDIT_COPY:
    return lettering_copy(lt);
  case LT_EDIT_PASTE:
    lettering_apply(lt, LT_OP_PASTE, 0, 0);
    break;
  case LT_EDIT_CLEAR:
    lettering_apply(lt, LT_OP_CLEAR, 0, 0);
    break;
  case LT_EDIT_SELECT_ALL:
    wuss_gridview_select_all(lt->gv);
    break;
  case LT_EDIT_SELECT_NONE:
    wuss_gridview_clear_selection(lt->gv);
    break;
  case LT_EDIT_FIND: /* only by its key: a click on the row opens the leaf */
    return promptbox_open(lt->find);
  default:
    break;
  }

  return result_OK;
}

/* add or remove columns and rows at the edges of the cell. The undo history
 * holds cells of the old size, so it is dropped. Not undoable */
static result_t lettering_resize(lettering_t *lt,
                                 int          left,
                                 int          top,
                                 int          right,
                                 int          bottom)
{
  result_t            rc;
  int                 i;
  lettering_editor_t *ed;
  size2d_t            size;

  lettering_end_stroke(lt);

  rc = bmfont_resize(lt->font, left, top, right, bottom);
  if (rc == result_BAD_ARG)
  {
    lettering_report(lt->base.wuss,
                     "The cell cannot be that size: a face is 3 to 32 pixels "
                     "wide, at most three times as tall, and keeps its "
                     "baseline inside.");
    return result_OK;
  }
  if (rc != result_OK)
    return rc;

  bmfont_get_info(lt->font, &lt->w, &lt->h, NULL, NULL);
  lettering_forget(lt);

  rc = lettering_alloc_pending(lt);
  if (rc != result_OK)
    return rc;

  for (i = 0; i < LT_EDITORS; i++)
  {
    ed = &lt->editors[i];
    if (ed->window == NULL)
      continue;
    size = lettering_editor_size(lt, ed->zoom);
    (void) wuss_window_set_doc(ed->window, size);
    (void) wuss_window_resize(ed->window, size);
  }

  lettering_set_grid_scale(lt, lt->grid_scale);
  lettering_refresh(lt);

  return result_OK;
}

static result_t lettering_face_select(lettering_t *lt, int index)
{
  int edges[4];

  switch (index)
  {
  case LT_FACE_ADD_ROW:
    return lettering_add_rows(lt, 1);
  case LT_FACE_TRIM:
    if (!letteringface_trim_edges(lt->font, edges))
      break;
    return lettering_resize(lt, -edges[0], -edges[1], -edges[2], -edges[3]);
  case LT_FACE_COMPACT:
    return lettering_compact(lt);
  case LT_FACE_RAISE:
    lettering_move_baseline(lt, -1);
    break;
  case LT_FACE_LOWER:
    lettering_move_baseline(lt, 1);
    break;
  default:
    break;
  }

  return result_OK;
}

static result_t lettering_menu_select(lettering_t        *lt,
                                      const wuss_event_t *event)
{
  result_t           rc;
  const wuss_menu_t *menu;
  int                index;

  menu  = event->data.menu_select.menu;
  index = event->data.menu_select.index;

  if (menu == &lt->edit_menu)
    return lettering_edit_select(lt, index);
  if (menu == &lt->face_menu)
    return lettering_face_select(lt, index);
  if (menu == &lt->cell_menu)
    return lettering_resize(lt, lettering_cell_edits[index].left,
                            lettering_cell_edits[index].top,
                            lettering_cell_edits[index].right,
                            lettering_cell_edits[index].bottom);
  if (menu == &lt->base.menu && index == LT_MENU_PREVIEW)
    return lettering_preview_open(lt);
  if (menu == &lt->glyph_menu && index == LT_GLYPH_INVERT)
  {
    lettering_apply(lt, LT_OP_INVERT, 0, 0);
    return result_OK;
  }
  if (menu == &lt->glyph_menu && index == LT_GLYPH_FLIP_H)
  {
    lettering_apply(lt, LT_OP_FLIP_H, 0, 0);
    return result_OK;
  }
  if (menu == &lt->glyph_menu && index == LT_GLYPH_FLIP_V)
  {
    lettering_apply(lt, LT_OP_FLIP_V, 0, 0);
    return result_OK;
  }
  if (menu == &lt->nib_menu)
  {
    g.nib = index;
    return result_OK;
  }
  if (menu == &lt->nib_size_menu)
  {
    g.nib_size = LT_NIB_SIZE_MIN + index;
    return result_OK;
  }
  if (menu == &lt->grid_scale_menu)
  {
    lettering_set_grid_scale(lt, index + 1);
    return result_OK;
  }

  if (menu == &lt->sample_menu || menu == &lt->quote_menu ||
      menu == &lt->language_menu)
  {
    if (lt->field == NULL || (menu == &lt->sample_menu && index >= LT_SAMPLES))
      return result_OK;

    rc = wuss_icon_set_text(lt->preview, lt->field,
                            (menu == &lt->language_menu) ?
                              lettering_languages[index].text :
                            (menu == &lt->quote_menu) ?
                              lettering_quotes[index].text :
                              lettering_sample_text(lt, index));
    if (rc != result_OK)
      return rc;

    snprintf(lt->custom, sizeof(lt->custom), "%s",
             wuss_icon_get_text(lt->field));
  }
  else if (menu == &lt->scale_menu)
  {
    lt->scale = index + 1;
  }
  else if (menu == &lt->pv_menu && index == LT_PV_SAVE)
  {
    return wuss_saveas_open(lt->pv_saveas);
  }
  else if (menu == &lt->pv_menu && index == LT_PV_MONO)
  {
    lt->mono = !lt->mono;
  }
  else if (menu == &lt->pv_menu && index == LT_PV_RESET)
  {
    lettering_pv_defaults(lt);
  }
  else if (textstyle_select(&lt->style, lt->base.menu_handle, event))
  {
    /* ticked; drawn below */
  }
  else if (menu != &lt->pv_menu)
  {
    return result_OK;
  }

  bmfont_set_flags(lt->font, lt->mono ? bmfont_FLAG_MONOSPACE : 0);
  lettering_pv_ticks(lt);
  if (lt->preview != NULL)
    wuss_window_invalidate_visible(lt->preview);

  return result_OK;
}

static result_t lettering_open_menu(lettering_t       *lt,
                                    const wuss_menu_t *menu)
{
  return wuss_menu_open_at_pointer(lt->base.delegate, menu,
                                   &lt->base.menu_handle);
}

/* ----------------------------------------------------------------------- */

static void lettering_quit(lettering_t *lt)
{
  lettering_t **p;
  int           i;

  for (p = &g.open; *p != NULL; p = &(*p)->next)
    if (*p == lt)
    {
      *p = lt->next;
      break;
    }

  for (i = 0; i < lt->nsteps; i++)
    lettering_step_free(&lt->steps[i]);
  free(lt->pend_gid);
  free(lt->pend_adv);
  free(lt->pend_ink);
  lettering_map_free(&lt->pend_map);
  mdtext_free(&lt->md);
  free(lt->charset);
  promptbox_destroy(lt->chars);
  lt->chars = NULL;
  promptbox_destroy(lt->find);
  lt->find = NULL;
  promptbox_destroy(lt->populate);
  lt->populate = NULL;
  letteringtransform_destroy(lt->transform);
  lt->transform = NULL;
  wuss_saveas_destroy(lt->pv_saveas);
  lt->pv_saveas = NULL;
  wuss_gridview_destroy(lt->gv);
  bmfont_destroy(lt->font);
  lt->font = NULL;

  if (g.open == NULL)
  {
    free(g.clip.ink);
    g.clip.ink = NULL;
  }
}

/* the grid closes the face's other windows with it */
static void lettering_close(lettering_t *lt, wuss_window_t *window)
{
  int i;

  if (window == lt->base.window)
  {
    lettering_end_stroke(lt);
    for (i = 0; i < LT_EDITORS; i++)
      if (lt->editors[i].window != NULL)
      {
        wuss_window_destroy(lt->editors[i].window);
        lt->editors[i].window = NULL;
      }
    if (lt->preview != NULL)
      wuss_window_destroy(lt->preview);
    lt->preview = NULL;
    lt->field   = NULL;
    lt->arrow   = NULL;
    wuss_info_destroy(lt->info); /* or the face never runs out of windows */
    lt->info = NULL;
    return;
  }

  if (window == lt->preview)
  {
    lt->preview = NULL;
    lt->field   = NULL;
    lt->arrow   = NULL;
    return;
  }

  i =lettering_editor_of(lt, window);
  if (i < 0)
    return;

  if (lt->stroke_editor == i)
    lettering_end_stroke(lt);
  if (lt->target == i)
    lt->target = -1;
  lt->editors[i].window = NULL;
}

static result_t lettering_mouse(lettering_t        *lt,
                                wuss_window_t      *window,
                                const wuss_event_t *event)
{
  result_t rc;
  int      down;
  int      gid;
  int      e;

  rc   = result_OK;
  down = event->data.mouse.action == wuss_MOUSE_DOWN;

  if (window != NULL && window == lt->preview)
  {
    if (down && (event->data.mouse.button & wuss_BUTTON_MENU))
    {
      lettering_pv_ticks(lt);
      return lettering_open_menu(lt, &lt->pv_menu);
    }

    /* a click on the sample text opens the editor of the glyph under it */
    gid = lettering_preview_hit(lt, event->data.mouse.point);
    wuss_window_set_pointer(window, gid >= 0 ? wuss_POINTER_SHAPE_POINT
                                             : wuss_POINTER_SHAPE_ARROW);
    if (down && gid >= 0 && (event->data.mouse.button & wuss_BUTTON_SELECT))
      return lettering_editor_open(lt, gid);
    return result_OK;
  }

  e = lettering_editor_of(lt, window);

  if (down && (event->data.mouse.button & wuss_BUTTON_MENU))
  {
    /* a MENU click calls no activate, so nothing to fail */
    if (window == lt->base.window)
      (void) wuss_gridview_handle_event(lt->gv, event, &rc);
    lt->target = e;
    lettering_menu_update(lt);
    return lettering_open_menu(lt, e >= 0 ? &lt->glyph_menu : &lt->base.menu);
  }

  if (e >= 0)
    return lettering_editor_mouse(lt, e, event);

  if (window == lt->base.window)
    (void) wuss_gridview_handle_event(lt->gv, event, &rc);

  return rc;
}

static result_t lettering_key(lettering_t        *lt,
                              wuss_window_t      *window,
                              const wuss_event_t *event)
{
  result_t rc;
  int      e;
  int      scale;

  if (window != NULL && window == lt->preview)
    return wuss_menu_dispatch_shortcut(lt->base.delegate, &lt->pv_menu, event);

  e          = lettering_editor_of(lt, window);
  lt->target = e;
  lettering_menu_update(lt);

  /* an editor's own menu first, then the main menu's Save and the rest */
  if (e >= 0)
  {
    rc = wuss_menu_dispatch_shortcut(lt->base.delegate, &lt->glyph_menu,
                                     event);
    if (rc != result_WUSS_KEY_UNCLAIMED)
      return rc;
  }
  if (!task_key_is_plain(lt->base.delegate, &lt->base.menu, event, &rc))
    return rc;

  if (e >= 0)
    return lettering_editor_key(lt, e, event);

  /* 1 to 4 set the grid's scale; + and - step it */
  if (window == lt->base.window)
  {
    scale = 0;
    if (event->data.key.code >= '1' && event->data.key.code < '1' + LT_SCALES)
      scale = event->data.key.code - '0';
    else if (event->data.key.code == '+' || event->data.key.code == '=')
      scale = MIN(lt->grid_scale + 1, LT_SCALES);
    else if (event->data.key.code == '-')
      scale = MAX(lt->grid_scale - 1, 1);

    if (scale > 0)
    {
      if (scale != lt->grid_scale)
        lettering_set_grid_scale(lt, scale);
      return result_OK;
    }
  }

  if (window == lt->base.window &&
      wuss_gridview_handle_event(lt->gv, event, &rc))
    return rc;

  return result_WUSS_KEY_UNCLAIMED;
}

/* Ctrl and the wheel step the zoom of whichever window is under the pointer */
static void lettering_wheel(lettering_t        *lt,
                            wuss_window_t      *window,
                            const wuss_event_t *event)
{
  int step;
  int e;
  int scale;

  if ((event->data.scroll.modifiers & wuss_KEY_MOD_CTRL) == 0 ||
      event->data.scroll.delta == 0)
    return;

  step = event->data.scroll.delta > 0 ? 1 : -1;
  e    = lettering_editor_of(lt, window);
  if (e >= 0)
  {
    lettering_editor_zoom(lt, &lt->editors[e], lt->editors[e].zoom + step);
  }
  else if (window == lt->base.window)
  {
    scale = CLAMP(lt->grid_scale + step, 1, LT_SCALES);
    if (scale != lt->grid_scale)
      lettering_set_grid_scale(lt, scale);
  }
  else if (window == lt->preview)
  {
    lt->scale = CLAMP(lt->scale + step, 1, LT_SCALES);
    lettering_pv_ticks(lt);
    wuss_window_invalidate_visible(lt->preview);
  }
}

static result_t lettering_handle(wuss_window_t      *window,
                                 const wuss_event_t *event,
                                 void               *task_data)
{
  result_t         rc;
  lettering_t     *lt;
  box_t            box;
  wuss_icon_spec_t arrow;
  box_t            old;
  box_t            content;
  int              h;
  int              e;

  lt = task_data;
  if (lt->font == NULL)
    return result_OK; /* not built yet, or failed to build */

  switch (event->kind)
  {
  case wuss_EVENT_QUIT:
    (void) confdlg_event(&lt->style.spacing_dlg, window, event);
    lettering_quit(lt);
    return result_OK;

  case wuss_EVENT_CLOSE:
    (void) confdlg_event(&lt->style.spacing_dlg, window, event);
    lettering_close(lt, window);
    return result_OK;

  case wuss_EVENT_MOUSE:
    return lettering_mouse(lt, window, event);

  case wuss_EVENT_SCROLL:
    lettering_wheel(lt, window, event);
    return result_OK;

  case wuss_EVENT_KEY:
    return lettering_key(lt, window, event);

  case wuss_EVENT_OPEN:
  case wuss_EVENT_RELAYOUT:
    if (window == lt->base.window)
    {
      (void) wuss_gridview_handle_event(lt->gv, event, &rc);
      return rc;
    }
    else if (window != NULL && window == lt->preview && lt->field != NULL)
    {
      /* a plain move leaves the field, and so the text's wrap, as it was;
       * a change of height alone moves the bottom of the sample */
      box = lettering_field_box(lt, &arrow);
      wuss_icon_get_bbox(lt->field, &old);
      wuss_window_get_content_bounds(lt->preview, &content);
      h = content.y1 - content.y0;
      if (event->kind == wuss_EVENT_OPEN && box_equal(&box, &old) &&
          h == lt->preview_h)
        return result_OK;
      lt->preview_h = h;

      wuss_icon_set_bbox(lt->preview, lt->field, &box);
      wuss_icon_set_bbox(lt->preview, lt->arrow, &arrow.bbox);
      wuss_window_invalidate_visible(lt->preview);
    }
    return confdlg_event(&lt->style.spacing_dlg, window, event);

  case wuss_EVENT_ICON:
    if (lt->arrow != NULL && event->data.icon.icon == lt->arrow &&
        event->data.icon.action == wuss_MOUSE_DOWN &&
        (event->data.icon.button &
         (wuss_BUTTON_SELECT | wuss_BUTTON_ADJUST)))
      return lettering_open_menu(lt, &lt->sample_menu);

    /* an edit to the field's text, not a pointer over it */
    if (lt->field != NULL && event->data.icon.icon == lt->field &&
        event->data.icon.action == wuss_MOUSE_UP &&
        event->data.icon.button == 0)
    {
      snprintf(lt->custom, sizeof(lt->custom), "%s",
               wuss_icon_get_text(lt->field));
      wuss_window_invalidate_visible(lt->preview);
    }
    return confdlg_event(&lt->style.spacing_dlg, window, event);

  case wuss_EVENT_PRE_SHOW:
    if (lt->info != NULL && window == wuss_info_window(lt->info))
    {
      rc = lettering_info_update(lt);
      if (rc != result_OK)
        return rc;
    }
    /* opens any window, not only its own */
    return confdlg_event(&lt->style.spacing_dlg, window, event);

  case wuss_EVENT_MENU_SELECT:
    rc = lettering_menu_select(lt, event);
    lettering_menu_update(lt);
    return rc;

  case wuss_EVENT_PRE_SUBMENU_OPEN:
    return lettering_pre_submenu_open(lt, event);

  case wuss_EVENT_MENU_CLOSED:
    (void) wuss_gridview_handle_event(lt->gv, event, &rc);
    return rc;

  case wuss_EVENT_IDLE:
    lettering_drag_tick(lt);
    return result_OK;

  case wuss_EVENT_DRAG_END:
    lettering_drop(lt, event);
    return result_OK;

  case wuss_EVENT_REDRAW:
    if (window == lt->base.window)
    {
      (void) wuss_gridview_handle_event(lt->gv, event, &rc);
      lettering_draw_grid(lt, event);
      return rc;
    }
    if (window != NULL && window == lt->preview)
    {
      lettering_preview_redraw(lt, event);
      return result_OK;
    }
    e = lettering_editor_of(lt, window);
    if (e >= 0)
      lettering_editor_redraw(lt, &lt->editors[e], event);
    return result_OK;

  default:
    return result_OK;
  }
}

/* ----------------------------------------------------------------------- */

/* open the grid on font, which the instance takes */
static result_t lettering_build(lettering_t *lt, bmfont_t *font)
{
  result_t       rc;
  bmfont_t      *sys;
  int            split;
  bmfont_width_t label_w;
  size2d_t       cell;
  size2d_t       size;

  lt->font = font;
  bmfont_get_info(font, &lt->w, &lt->h, NULL, NULL);
  lt->count         = bmfont_get_count(font);
  lt->target        = -1;
  lt->stroke_editor = -1;
  lt->drag_gid      = -1;
  lt->next          = g.open;
  snprintf(lt->custom, sizeof(lt->custom), "%s", lettering_samples[0].text);
  g.open            = lt;

  rc = textstyle_init(&lt->style, &lt->base, 0,
                      (confdlg_applied_fn_t) lettering_spacing_applied);
  if (rc != result_OK)
    return rc;
  lettering_pv_defaults(lt);

  rc = lettering_alloc_pending(lt);
  if (rc != result_OK)
    return rc;

  lt->grid_scale = MAX(1, MIN(LT_SCALES, 32 / MAX(lt->w, lt->h)));
  sys            = wuss_get_font(lt->base.wuss);
  bmfont_get_info(sys, NULL, &lt->label_h, NULL, NULL);
  split = 0;
  (void) bmfont_measure(sys, "0000", 4, NULL, INT_MAX, &split, &label_w);
  lt->label_w = label_w;
  cell        = lettering_grid_cell(lt);

  size = SIZE2D(cell.w * LT_GRID_COLS + 2 * wuss_STD_INSET,
                cell.h * LT_GRID_ROWS + 2 * wuss_STD_INSET);
  rc = wuss_window_create_at(lt->base.delegate, &task_place, size, "Lettering",
                             (wuss_WINDOW_DEFAULT & ~wuss_WINDOW_HSCROLL) |
                             wuss_WINDOW_FOCUSABLE,
                             wuss_NO_BACKDROP, size, SIZE2D(64, 64),
                             &lt->base.window);
  if (rc != result_OK)
    return rc;

  rc = wuss_gridview_create(lt->base.window, lt->count, lettering_item, 1,
                            lettering_activate, lt, &lt->gv);
  if (rc != result_OK)
    return rc;

  wuss_gridview_set_layout(lt->gv, 32, 1, wuss_STD_INSET);
  wuss_gridview_set_draw(lt->gv, lettering_draw_cell, 1);
  wuss_gridview_set_drag(lt->gv, lettering_drag);
  wuss_gridview_set_ranges(lt->gv, 1);
  wuss_gridview_set_background(lt->gv, colour_rgb(0xFF, 0xFF, 0xFF));
  wuss_gridview_set_cell_size(lt->gv, cell);
  (void) wuss_window_resize(lt->base.window,
                            wuss_gridview_natural_size(lt->gv, LT_GRID_COLS,
                                                       LT_GRID_ROWS));

  rc = lettering_info_update(lt);
  if (rc != result_OK)
    return rc;

  lt->chars_gid = -1;
  rc = promptbox_create(lt->base.wuss, &lt->edit_items[LT_EDIT_CHARACTERS],
                        "Characters", "Set", lettering_chars_fill,
                        lettering_chars_accept, lt, &lt->chars);
  if (rc != result_OK)
    return rc;

  rc = promptbox_create(lt->base.wuss, &lt->edit_items[LT_EDIT_FIND],
                        "Find", "Find", lettering_find_fill,
                        lettering_find_accept, lt, &lt->find);
  if (rc != result_OK)
    return rc;

  rc = promptbox_create(lt->base.wuss, &lt->face_items[LT_FACE_POPULATE],
                        "Populate: Base, Length", "Populate",
                        lettering_populate_fill, lettering_populate_accept,
                        lt, &lt->populate);
  if (rc != result_OK)
    return rc;

  rc = letteringtransform_create(lt->base.wuss, lettering_transform_accept,
                                 lt, &lt->transform);
  if (rc != result_OK)
    return rc;

  rc = snapshot_saveas_create(lt->base.wuss, "Preview.png",
                              lettering_preview_save, lt, &lt->pv_saveas);
  if (rc == result_OK)
    rc = wuss_saveas_set_option(lt->pv_saveas, "Transparent");
  if (rc != result_OK)
    return rc;

  lettering_menus_build(lt);
  lettering_title(lt);

  return result_OK;
}

/* taskapp_data_load_fn_t, on a fresh instance (a lettering_t). A face already
 * open is brought to the front instead */
static result_t lettering_load(void *instance, const char *path)
{
  result_t     rc;
  lettering_t *lt;
  lettering_t *open;
  bmfont_t    *font;
  char         message[DPTLIB_MAXPATH + 96];

  lt = instance;

  open = lettering_find(path);
  if (open != NULL)
  {
    lettering_front(open);
    wuss_task_destroy(lt->base.delegate);
    return result_OK;
  }

  rc = bmfont_create(NULL, path, &font);
  if (rc != result_OK)
  {
    snprintf(message, sizeof(message), "'%s' will not open as a face: %s.",
             path_leaf(path), wuss_result_string(rc));
    lettering_report(lt->base.wuss, message);
    wuss_task_destroy(lt->base.delegate);
    return rc;
  }

  lettering_set_path(lt, path);
  rc = lettering_build(lt, font);
  if (rc != result_OK)
  {
    wuss_task_destroy(lt->base.delegate); /* its QUIT frees the font */
    return rc;
  }

  return result_OK;
}

/* taskapp_spawn_fn_t: param is the path */
static result_t lettering_spawn_open(wuss_t *wuss, void *param, void **out)
{
  result_t rc;
  void    *instance;

  NOT_USED(out);

  rc = taskapp_instance_create(wuss, &lettering_desc, &instance);
  if (rc != result_OK)
    return rc;

  return lettering_load(instance, param);
}

result_t lettering_open(wuss_t *wuss, const char *path)
{
  result_t     rc;
  lettering_t *open;

  open = lettering_find(path);
  if (open != NULL)
  {
    lettering_front(open);
    return result_OK;
  }

  /* not on the icon bar yet (another task opened a face): put it there */
  if (!g.installed)
  {
    rc = lettering_app_create(wuss);
    if (rc != result_OK)
      return rc;
  }

  return taskapp_spawn(wuss, &lettering_desc, lettering_spawn_open,
                       (void *) path, NULL);
}

/* taskapp_spawn_fn_t: param is the dialogue's letteringnew_params_t */
static result_t lettering_spawn_new(wuss_t *wuss, void *param, void **out)
{
  result_t                     rc;
  const letteringnew_params_t *params;
  bmfont_t                    *font;
  void                        *instance;

  NOT_USED(out);

  params = param;

  rc = bmfont_create_blank(NULL, params->width, params->height,
                           params->ascent, params->rows, &font);
  if (rc != result_OK)
    return rc;

  rc = taskapp_instance_create(wuss, &lettering_desc, &instance);
  if (rc != result_OK)
  {
    bmfont_destroy(font);
    return rc;
  }

  rc = lettering_build(instance, font);
  if (rc != result_OK)
  {
    wuss_task_destroy(((lettering_t *) instance)->base.delegate);
    return rc;
  }

  return result_OK;
}

/* letteringnew_accept_fn_t: opaque is the wuss_t */
static result_t lettering_accept_new(const letteringnew_params_t *params,
                                     void                        *opaque)
{
  return taskapp_spawn(opaque, &lettering_desc, lettering_spawn_new,
                       (void *) params, NULL);
}

static result_t lettering_new_dialogue(wuss_t *wuss)
{
  result_t rc;

  if (g.new_face == NULL)
  {
    rc = letteringnew_create(&g.new_face, wuss, lettering_accept_new, wuss);
    if (rc != result_OK)
      return rc;
  }

  return letteringnew_open(g.new_face);
}

/* png's .map sidecar, as bmfont_create looks for it. Returns 0 if it has
 * none */
static int lettering_map_path(const char *png, char *map, size_t size)
{
  size_t len;

  len = strlen(png);
  if (len >= 3 && strcmp(png + len - 3, "png") == 0)
  {
    snprintf(map, size, "%.*smap", (int) (len - 3), png);
    return 1;
  }

#ifdef TARGET_RISCOS
  snprintf(map, size, "%s/map", png);
  return 1;
#else
  return 0;
#endif
}

/* copy the file from to to; a missing from is no error, as a face with the
 * implicit cmap has no sidecar */
static result_t lettering_copy_file(const char *from, const char *to)
{
  FILE  *in;
  FILE  *out;
  int    bad;
  char   buf[4096];
  size_t n;

  in = fopen(from, "rb");
  if (in == NULL)
    return result_OK;

  out = fopen(to, "wb");
  if (out == NULL)
  {
    fclose(in);
    return result_FILE_NOT_FOUND;
  }

  bad = 0;
  while ((n = fread(buf, 1, sizeof(buf), in)) > 0)
    if (fwrite(buf, 1, n, out) != n)
      bad = 1;

  fclose(in);
  if (fclose(out) != 0)
    bad = 1;

  return bad ? result_FILE_NOT_FOUND : result_OK;
}

/* the comment lines at the top of the .map file map, into header. Empty if
 * it has none, or there is no such file */
static void lettering_map_header(const char *map, char *header, size_t size)
{
  FILE  *fp;
  char   line[256];
  size_t len;
  size_t n;

  header[0] = '\0';
  fp        = fopen(map, "r");
  if (fp == NULL)
    return;

  len = 0;
  while (fgets(line, sizeof(line), fp) != NULL && line[0] == '#')
  {
    n = strlen(line);
    if (line[n - 1] != '\n' || len + n >= size)
      break; /* only whole lines, as many as fit */

    memcpy(header + len, line, n + 1);
    len += n;
  }

  fclose(fp);
}

/* write the .map beside path: the cmap if it changed, under the old map's
 * header, else a copy of the old map if path is new */
static result_t lettering_save_map(lettering_t *lt, const char *path)
{
  result_t rc;
  char     from[DPTLIB_MAXPATH];
  char     to[DPTLIB_MAXPATH];
  int      old;
  char     header[1024];

  if (!lettering_map_path(path, to, sizeof(to)))
    return lt->map_dirty ? result_BAD_ARG : result_OK;

  old = lt->base.path[0] != '\0' &&
        lettering_map_path(lt->base.path, from, sizeof(from));

  if (!lt->map_dirty)
    return (old && strcmp(from, to) != 0) ? lettering_copy_file(from, to) :
                                            result_OK;

  if (old)
    lettering_map_header(from, header, sizeof(header));
  else
    header[0] = '\0';

  rc = bmfont_save_map(lt->font, to, header);
  if (rc == result_OK && !wuss_saveas_is_unsafe(lt->base.saveas))
    lt->map_dirty = 0;

  return rc;
}

/* wuss_saveas_save_fn_t: opaque is the lettering_t. Writes the PNG and its
 * .map */
static result_t lettering_save(const char *path, void *opaque)
{
  result_t     rc;
  lettering_t *lt;
  char         message[DPTLIB_MAXPATH + 96];

  lt = opaque;

  lettering_end_stroke(lt);

  rc = bmfont_save_png(lt->font, path);
  if (rc != result_OK)
  {
    if (rc == result_BMFONT_NO_ADVANCE)
      snprintf(message, sizeof(message),
               "A row of glyphs has no advance widths, so the face would not "
               "load back. Give one of its glyphs an advance first.");
    else
      snprintf(message, sizeof(message), "The face was not saved: %s.",
               wuss_result_string(rc));
    lettering_report(lt->base.wuss, message);
    return rc;
  }

  rc = lettering_save_map(lt, path);
  if (rc != result_OK)
  {
    snprintf(message, sizeof(message),
             "The face was saved, but its map was not: %s.",
             wuss_result_string(rc));
    lettering_report(lt->base.wuss, message);
  }

  if (wuss_saveas_is_unsafe(lt->base.saveas))
    return result_OK;

  lettering_set_path(lt, path);
  lt->saved_pos = lt->pos;
  lt->untracked = 0;
  lettering_title(lt);

  return result_OK;
}

result_t lettering_app_create(wuss_t *wuss)
{
  result_t rc;

  rc = taskapp_install(wuss, &lettering_desc);
  if (rc == result_OK)
  {
    g.installed = 1;
    g.nib_size  = LT_NIB_SIZE_DEFAULT;
  }

  return rc;
}

#endif /* WUSS_APP */
