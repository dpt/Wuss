/* wuss/tasks/hexing/hexing.c -- Hexing task: a hex editor */

#ifdef WUSS_APP

#include <ctype.h>
#include <limits.h>
#include <stdio.h>
#include <string.h>

#ifdef FORTIFY
#include "fortify/fortify.h"
#endif

#include "base/utils.h"
#include "framebuf/bmfont.h"
#include "framebuf/bmfontcache.h"
#include "framebuf/bmfontfamily.h"
#include "framebuf/colour.h"
#include "framebuf/screen.h"
#include "geom/box.h"
#include "geom/point.h"
#include "io/filetype.h"
#include "io/path.h"
#include "text/numfmt.h"
#include "wuss/component/dcs.h"
#include "wuss/component/fontmenu.h"
#include "wuss/component/info.h"
#include "wuss/menu.h"
#include "wuss/window.h"

#include "../apps.h"
#include "../common/common.h"
#include "../common/promptbox.h"
#include "../common/taskapp.h"
#include "hexing-doc.h"

/* Hexing shows one file per window: offsets, then 16 bytes in hex, then the
 * same bytes as characters. A cursor sits on one byte in either the hex or
 * the character column. Typing overwrites; the file's length never
 * changes. */

/* ----------------------------------------------------------------------- */

#define HX_ROW      16  /* bytes per row */
#define HX_INSET    4   /* round the content */
#define HX_VIEW     16  /* rows the window opens with, at most */
#define HX_FLOOR    8   /* rows the document has, at least */
#define HX_STATUS_PAD 2 /* above and below the status text */
#define HX_DIVIDER  1   /* the rule above the status pane */
#define HX_FONT     "RISC-OS-System Regular" /* the font a window opens in */

/* character columns: the offset, a gap, the hex bytes with an extra gap
 * after the eighth, a gap, then the characters */
#define HX_COL_HEX   10
#define HX_COL_CHARS (HX_COL_HEX + HX_ROW * 3 + 2)
#define HX_COLS      (HX_COL_CHARS + HX_ROW)

enum
{
  HX_MENU_INFO,
  HX_MENU_SAVE,
  HX_MENU_FONT,
  HX_MENU_UNDO,
  HX_MENU_REDO,
  HX_MENU_GOTO,
  HX_MENU_REVERT,
  HX_MENU__COUNT
};

enum
{
  HX_INFO_FILE,
  HX_INFO_SIZE,
  HX_INFO_CHANGED,
  HX_INFO__COUNT
};

#define HX_INFO_VALUE 64

typedef struct hexing
{
  taskapp_instance_t base;      /* must be first */
  struct hexing     *next;      /* every open file, to find one by path */
  hexingdoc_t       *doc;
  wuss_window_t     *status;    /* the pane under the bytes */
  wuss_info_t       *info;
  promptbox_t       *go;        /* the Goto offset box */
  wuss_dcs_t        *revert;    /* Revert's Discard or Cancel */
  bmfont_t          *font;
  int                own_font;  /* font came from the cache */
  char               font_name[64]; /* its label, or "" for the desktop's */
  int                cw, ch;    /* character cell */
  int                ascent;
  size_t             cursor;
  int                chars;     /* the cursor is in the character column */
  int                low;       /* the next hex digit is the low nibble */
  wuss_menu_item_t   items[HX_MENU__COUNT];
}
hexing_t;

static struct
{
  hexing_t *open;
}
g;

static wuss_window_fn_t hexing_handle;
static result_t hexing_load(void *instance, const char *path);
static result_t hexing_save(const char *path, void *opaque);
static bool hexing_modified(void *instance);
static result_t hexing_open(void *instance, const char *path);

const taskapp_desc_t hexing_desc =
{
  .name          = "Hexing",
  .purpose       = "Hex editor",
  .data_load     = hexing_load,
  .flags         = taskapp_desc_FLAG_DROP_ONLY | taskapp_desc_FLAG_EDITS_ANY,
  .instance_size = sizeof(hexing_t),
  .handle        = hexing_handle,
  .save_name     = "Data",
  .save          = hexing_save,
  .modified      = hexing_modified
};

/* ----------------------------------------------------------------------- */

static void hexing_report(wuss_t *wuss, const char *message)
{
  taskapp_report(wuss, "Hexing", message);
}

static hexing_t *hexing_find(const char *path)
{
  hexing_t *hx;

  for (hx = g.open; hx != NULL; hx = hx->next)
    if (strcmp(hx->base.path, path) == 0)
      return hx;

  return NULL;
}

static bool hexing_modified(void *instance)
{
  hexing_t *hx;

  hx = instance;

  return hx->doc != NULL && hexingdoc_modified(hx->doc);
}

static void hexing_title(hexing_t *hx)
{
  if (hx->base.window == NULL)
    return;

  task_set_doc_title(hx->base.window, path_leaf(hx->base.path), "Hexing",
                     hexing_modified(hx), 0);
}

static size_t hexing_length(const hexing_t *hx)
{
  return hexingdoc_length(hx->doc);
}

static int hexing_rows(const hexing_t *hx)
{
  return (int) ((hexing_length(hx) + HX_ROW - 1) / HX_ROW);
}

/* x of character column col, in document space */
static int hexing_col_x(const hexing_t *hx, int col)
{
  return HX_INSET + col * hx->cw;
}

/* first character column of byte i's hex pair within its row */
static int hexing_hex_col(int i)
{
  return HX_COL_HEX + i * 3 + (i >= HX_ROW / 2);
}

static int hexing_row_y(const hexing_t *hx, size_t offset)
{
  return HX_INSET + (int) (offset / HX_ROW) * hx->ch;
}

/* the document-space box of the row holding offset */
static box_t hexing_row_box(const hexing_t *hx, size_t offset)
{
  box_t box;

  box.x0 = 0;
  box.y0 = hexing_row_y(hx, offset);
  box.x1 = hexing_col_x(hx, HX_COLS) + HX_INSET;
  box.y1 = box.y0 + hx->ch;

  return box;
}

/* ----- drawing ----- */

static void hexing_text(const hexing_t *hx,
                        screen_t       *scr,
                        int             x,
                        int             y,
                        const char     *text,
                        colour_t        colour)
{
  point_t pos;

  pos.x = x;
  pos.y = y + hx->ascent;
  (void) bmfont_draw(hx->font, scr, text, (int) strlen(text), colour,
                     colour_rgba(0, 0, 0, 0), NULL, &pos, NULL);
}

static void hexing_draw_row(const hexing_t *hx,
                            screen_t       *scr,
                            point_t         origin,
                            int             row)
{
  colour_t      ink;
  colour_t      changed;
  colour_t      cursor;
  colour_t      shadow;
  size_t        base;
  size_t        offset;
  int           y;
  int           i;
  unsigned char b;
  int           x;
  int           xc;
  colour_t      fg;
  char          text[16];

  ink     = colour_rgb(0x00, 0x00, 0x00);
  changed = colour_rgb(0xDD, 0x00, 0x00);
  cursor  = colour_rgb(0xFF, 0xDD, 0x66);
  shadow  = colour_rgb(0xDD, 0xDD, 0xDD);

  base = (size_t) row * HX_ROW;
  y    = origin.y + HX_INSET + row * hx->ch;

  snprintf(text, sizeof(text), "%08lX", (unsigned long) base);
  hexing_text(hx, scr, origin.x + hexing_col_x(hx, 0), y, text,
              colour_rgb(0x77, 0x77, 0x77));

  for (i = 0; i < HX_ROW; i++)
  {
    offset = base + (size_t) i;
    if (offset >= hexing_length(hx))
      break;

    b  = hexingdoc_byte(hx->doc, offset);
    x  = origin.x + hexing_col_x(hx, hexing_hex_col(i));
    xc = origin.x + hexing_col_x(hx, HX_COL_CHARS + i);
    fg = hexingdoc_changed(hx->doc, offset) ? changed : ink;

    if (offset == hx->cursor)
    {
      screen_fill_rect(scr, x, y, SIZE2D(hx->cw * 2, hx->ch),
                       hx->chars ? shadow : cursor);
      screen_fill_rect(scr, xc, y, SIZE2D(hx->cw, hx->ch),
                       hx->chars ? cursor : shadow);
    }

    snprintf(text, sizeof(text), "%02X", b);
    hexing_text(hx, scr, x, y, text, fg);

    text[0] = (b >= 0x20 && b < 0x7F) ? (char) b : '.';
    text[1] = '\0';
    hexing_text(hx, scr, xc, y, text, fg);
  }
}

static void hexing_redraw(hexing_t *hx, const wuss_event_t *event)
{
  const box_t *content;
  point_t      origin;
  int          first;
  int          last;
  int          row;

  content  = event->data.redraw.content;
  origin.x = event->data.redraw.bounds->x0 - event->data.redraw.scroll.x;
  origin.y = event->data.redraw.bounds->y0 - event->data.redraw.scroll.y;

  first = MAX(0, (content->y0 - origin.y - HX_INSET) / hx->ch);
  last  = MIN(hexing_rows(hx) - 1,
              (content->y1 - origin.y - HX_INSET) / hx->ch);

  for (row = first; row <= last; row++)
    hexing_draw_row(hx, event->data.redraw.scr, origin, row);
}

static void hexing_redraw_status(hexing_t *hx, const wuss_event_t *event)
{
  const box_t  *bounds;
  unsigned char b;
  char          text[96];

  bounds = event->data.redraw.bounds;

  if (hexing_length(hx) == 0)
  {
    snprintf(text, sizeof(text), "Empty file");
  }
  else
  {
    b = hexingdoc_byte(hx->doc, hx->cursor);
    snprintf(text, sizeof(text),
             "Offset 0x%08lX (%lu)  Byte 0x%02X %3u '%c'",
             (unsigned long) hx->cursor, (unsigned long) hx->cursor, b, b,
             (b >= 0x20 && b < 0x7F) ? b : '.');
  }

  hexing_text(hx, event->data.redraw.scr, bounds->x0 + HX_INSET,
              bounds->y0 + HX_STATUS_PAD, text, colour_rgb(0, 0, 0));
}

/* ----- the cursor ----- */

/* redraw the rows holding offsets a and b, and the status */
static void hexing_touch(hexing_t *hx, size_t a, size_t b)
{
  box_t box;

  box = hexing_row_box(hx, a);
  wuss_window_invalidate(hx->base.window, &box);
  box = hexing_row_box(hx, b);
  wuss_window_invalidate(hx->base.window, &box);
  wuss_window_invalidate_visible(hx->status);
}

/* scroll so the cursor shows. Only a big font on a small screen leaves the
 * window too narrow for every column */
static void hexing_show_cursor(hexing_t *hx)
{
  box_t   content;
  point_t scroll;
  point_t old;
  int     w;
  int     h;
  int     i;
  int     x;
  int     y;

  wuss_window_get_content_bounds(hx->base.window, &content);
  wuss_window_get_scroll(hx->base.window, &scroll);
  old = scroll;
  w   = content.x1 - content.x0;
  h   = content.y1 - content.y0;
  i   = (int) (hx->cursor % HX_ROW);
  x   = hexing_col_x(hx, hx->chars ? HX_COL_CHARS + i : hexing_hex_col(i));
  y   = hexing_row_y(hx, hx->cursor);

  if (x + hx->cw * 2 + HX_INSET <= w)
    scroll.x = 0; /* bring the offsets back when there is room */
  else if (x - HX_INSET < scroll.x)
    scroll.x = x - HX_INSET;
  else if (x + hx->cw * 2 + HX_INSET > scroll.x + w)
    scroll.x = x + hx->cw * 2 + HX_INSET - w;

  if (y - HX_INSET < scroll.y)
    scroll.y = y - HX_INSET;
  else if (y + hx->ch + HX_INSET > scroll.y + h)
    scroll.y = y + hx->ch + HX_INSET - h;

  if (scroll.x != old.x || scroll.y != old.y)
    wuss_window_set_scroll(hx->base.window, scroll);
}

/* move the cursor to offset, clamped to the file */
static void hexing_move(hexing_t *hx, long offset)
{
  size_t old;

  if (hexing_length(hx) == 0)
    return;

  old        = hx->cursor;
  hx->cursor = (size_t) CLAMP(offset, 0L, (long) hexing_length(hx) - 1);
  hx->low    = 0;
  hexing_touch(hx, old, hx->cursor);
  hexing_show_cursor(hx);
}

/* ----- the font ----- */

/* the document's size in the current font */
static size2d_t hexing_doc_size(const hexing_t *hx)
{
  /* a floor, or a short file leaves too little for the scroll bar */
  return SIZE2D(hexing_col_x(hx, HX_COLS) + HX_INSET,
                MAX(hexing_rows(hx), HX_FLOOR) * hx->ch + 2 * HX_INSET);
}

static int hexing_status_height(const hexing_t *hx)
{
  return hx->ch + 2 * HX_STATUS_PAD;
}

static void hexing_release_font(hexing_t *hx)
{
  if (hx->own_font)
    bmfontcache_release(wuss_get_font_cache(hx->base.wuss), hx->font);
  hx->own_font = 0;
  hx->font     = NULL;
}

/* change to the font labelled name and measure its cell. If that font does
 * not load, keep the current one, or take the desktop's if there is none */
static result_t hexing_load_font(hexing_t *hx, const char *name)
{
  result_t       rc;
  wuss_t        *wuss;
  char           path[DPTLIB_MAXPATH];
  bmfont_t      *font;
  int            split;
  bmfont_width_t w;

  wuss = hx->base.wuss;

  rc = bmfontfamily_label_path(pathf("%s/resources/bmfonts",
                                     wuss_get_resources(wuss)),
                               name, path, sizeof(path));
  if (rc == result_OK)
    rc = bmfontcache_acquire(wuss_get_font_cache(wuss), path, &font);
  if (rc == result_OK)
  {
    hexing_release_font(hx);
    hx->font     = font;
    hx->own_font = 1;
    snprintf(hx->font_name, sizeof(hx->font_name), "%s", name);
  }
  else if (hx->font == NULL)
  {
    hx->font = wuss_get_font(wuss);
  }
  else
  {
    return rc;
  }

  bmfont_get_info(hx->font, NULL, &hx->ch, &hx->ascent, NULL);
  split = 0;
  (void) bmfont_measure(hx->font, "W", 1, NULL, INT_MAX, &split, &w);
  hx->cw = w;

  return result_OK;
}

/* move the window left and up by what it needs to grow to size on screen */
static void hexing_make_room(hexing_t *hx, size2d_t size)
{
  box_t    content;
  box_t    visible;
  size2d_t scr;
  int      dx;
  int      dy;

  wuss_window_get_content_bounds(hx->base.window, &content);
  wuss_window_get_visible_bounds(hx->base.window, &visible);
  wuss_get_screen_size(hx->base.wuss, &scr);

  dx = visible.x1 + size.w - (content.x1 - content.x0) - scr.w;
  dy = visible.y1 + size.h - (content.y1 - content.y0) - scr.h;
  dx = CLAMP(dx, 0, MAX(visible.x0, 0));
  dy = CLAMP(dy, 0, MAX(visible.y0, 0));
  if (dx > 0 || dy > 0)
    wuss_window_move(hx->base.window, POINT(content.x0 - dx, content.y0 - dy));
}

/* change to the font labelled name, keeping the number of rows in view */
static result_t hexing_set_font(hexing_t *hx, const char *name)
{
  result_t rc;
  box_t    content;
  int      rows;
  size2d_t doc;
  size2d_t size;
  int      status_h;

  if (strcmp(name, hx->font_name) == 0)
    return result_OK;

  wuss_window_get_content_bounds(hx->base.window, &content);
  rows = (content.y1 - content.y0 - 2 * HX_INSET) / hx->ch;

  rc = hexing_load_font(hx, name);
  if (rc != result_OK)
    return rc;

  doc      = hexing_doc_size(hx);
  size     = SIZE2D(doc.w, MIN(doc.h, rows * hx->ch + 2 * HX_INSET));
  status_h = hexing_status_height(hx);

  rc = wuss_window_set_doc(hx->status, SIZE2D(doc.w, status_h));
  if (rc == result_OK)
    rc = wuss_window_resize(hx->status, SIZE2D(doc.w, status_h));
  if (rc == result_OK)
    rc = wuss_window_set_doc(hx->base.window, doc);
  if (rc != result_OK)
    return rc;

  hexing_make_room(hx, size);
  rc = wuss_window_resize(hx->base.window, size);
  if (rc != result_OK)
    return rc;

  /* the screen can be too narrow for every column */
  wuss_window_get_content_bounds(hx->base.window, &content);
  rc = wuss_window_set_min_size(hx->base.window,
                                SIZE2D(MIN(doc.w, content.x1 - content.x0),
                                       MIN(doc.h, hx->ch * 4)));

  hexing_show_cursor(hx);
  wuss_window_invalidate_visible(hx->base.window);
  wuss_window_invalidate_visible(hx->status);

  return rc;
}

/* the shared font menu, listing the monospaced fonts by family */
static const wuss_menu_t *hexing_fontmenu(hexing_t *hx)
{
  return wuss_fontmenu_menu(hx->base.wuss,
                            pathf("%s/resources/bmfonts",
                                  wuss_get_resources(hx->base.wuss)),
                            "Font",
                            wuss_FONTMENU_NESTED | wuss_FONTMENU_MONOSPACE);
}

/* the current font's row in the font menu, or -1 if it is not listed */
static int hexing_font_row(const hexing_t *hx)
{
  int i;

  for (i = 0; i < wuss_fontmenu_count(hx->base.wuss); i++)
    if (strcmp(wuss_fontmenu_name(hx->base.wuss, i), hx->font_name) == 0)
      return i;

  return -1;
}

/* wuss_EVENT_PRE_SUBMENU_OPEN, from the Font row: another task can have
 * rebuilt the shared menu, so fetch it again and then tick it */
static result_t hexing_pre_submenu_open(hexing_t           *hx,
                                        const wuss_event_t *event)
{
  const wuss_menu_t *fontmenu;

  fontmenu = hexing_fontmenu(hx);
  if (fontmenu == NULL)
    return result_OOM;

  wuss_fontmenu_set_ticked(hx->base.wuss, hexing_font_row(hx));
  return wuss_menu_open_submenu_now(event->data.pre_submenu_open.handle,
                                    event->data.pre_submenu_open.index,
                                    fontmenu);
}

/* ----- menus ----- */

static void hexing_menu_update(hexing_t *hx)
{
  wuss_menu_disable_item_live(hx->base.menu_handle, &hx->base.menu,
                              HX_MENU_SAVE, hexing_length(hx) == 0);
  wuss_menu_disable_item_live(hx->base.menu_handle, &hx->base.menu,
                              HX_MENU_UNDO, !hexingdoc_can_undo(hx->doc));
  wuss_menu_disable_item_live(hx->base.menu_handle, &hx->base.menu,
                              HX_MENU_REDO, !hexingdoc_can_redo(hx->doc));
  wuss_menu_disable_item_live(hx->base.menu_handle, &hx->base.menu,
                              HX_MENU_GOTO, hexing_length(hx) == 0);
  wuss_menu_disable_item_live(hx->base.menu_handle, &hx->base.menu,
                              HX_MENU_REVERT, !hexing_modified(hx));
}

/* after the bytes change: the title, the menu and the whole view */
static void hexing_changed(hexing_t *hx)
{
  hexing_title(hx);
  hexing_menu_update(hx);
  wuss_window_invalidate_visible(hx->base.window);
  wuss_window_invalidate_visible(hx->status);
}

static result_t hexing_info_update(hexing_t *hx)
{
  static const char *const labels[HX_INFO__COUNT] =
  {
    "File", "Size", "Changed"
  };

  wuss_info_row_t rows[HX_INFO__COUNT];
  char            values[HX_INFO__COUNT][HX_INFO_VALUE];
  char            n[numfmt_GROUPED_MAX];
  size_t          changed;
  size_t          i;
  int             r;

  changed = 0;
  for (i = 0; i < hexing_length(hx); i++)
    changed += hexingdoc_changed(hx->doc, i);

  snprintf(values[HX_INFO_FILE], HX_INFO_VALUE, "%s",
           path_leaf(hx->base.path));
  snprintf(values[HX_INFO_SIZE], HX_INFO_VALUE, "%s bytes",
           numfmt_grouped((unsigned long long) hexing_length(hx), n));
  snprintf(values[HX_INFO_CHANGED], HX_INFO_VALUE, "%s bytes",
           numfmt_grouped((unsigned long long) changed, n));

  for (r = 0; r < HX_INFO__COUNT; r++)
  {
    rows[r].label = labels[r];
    rows[r].value = values[r];
  }

  if (hx->info == NULL)
    return wuss_info_create(hx->base.delegate, "File information", rows,
                            HX_INFO__COUNT, &hx->info);

  return wuss_info_set_rows(hx->info, rows, HX_INFO__COUNT);
}

static void hexing_undo(hexing_t *hx, int redo)
{
  size_t offset;

  if (!(redo ? hexingdoc_redo(hx->doc, &offset)
             : hexingdoc_undo(hx->doc, &offset)))
    return;

  hx->cursor = offset;
  hx->low    = 0;
  hexing_show_cursor(hx);
  hexing_changed(hx);
}

/* wuss_dcs_choice_fn_t: opaque is the hexing_t, which destroys the dialogue
 * on quitting, so is still open here */
static result_t hexing_revert_choice(wuss_dcs_choice_t choice, void *opaque)
{
  hexing_t *hx;

  hx = opaque;
  if (choice != wuss_DCS_DISCARD)
    return result_OK;

  hexingdoc_revert(hx->doc);
  hx->low = 0;
  hexing_changed(hx);
  return result_OK;
}

static result_t hexing_revert(hexing_t *hx)
{
  result_t rc;

  if (hx->revert == NULL)
  {
    wuss_set_task_parent(hx->base.wuss, wuss_task_get_root(hx->base.delegate));
    rc = wuss_dcs_create(hx->base.wuss, wuss_DCS_KIND_QUIT, "Hexing",
                         "Discard every change since the file was saved?",
                         hexing_revert_choice, hx, &hx->revert);
    wuss_set_task_parent(hx->base.wuss, NULL);
    if (rc != result_OK)
      return rc;
  }

  return wuss_dcs_open(hx->revert);
}

/* promptbox_fill_fn_t: the cursor's offset */
static void hexing_goto_fill(char *text, size_t size, void *opaque)
{
  hexing_t *hx;

  hx = opaque;
  snprintf(text, size, "0x%lX", (unsigned long) hx->cursor);
}

/* promptbox_accept_fn_t: an offset in hex (0x...) or decimal */
static result_t hexing_goto_accept(const char *text, void *opaque)
{
  hexing_t     *hx;
  char         *end;
  unsigned long offset;
  char          message[128];

  hx = opaque;
  if (hx->base.window == NULL)
    return result_OK;

  while (isspace((unsigned char) *text))
    text++;
  /* not base 0, which reads a leading 0 as octal */
  if (text[0] == '0' && (text[1] == 'x' || text[1] == 'X'))
    offset = strtoul(text + 2, &end, 16);
  else
    offset = strtoul(text, &end, 10);
  while (isspace((unsigned char) *end))
    end++;
  if (end == text || *end != '\0' || offset >= hexing_length(hx))
  {
    snprintf(message, sizeof(message),
             "'%s' is not an offset in this file. Write 0x1F0 or 496.",
             text);
    hexing_report(hx->base.wuss, message);
    return result_OK;
  }

  hexing_move(hx, (long) offset);
  return result_OK;
}

static result_t hexing_menu_build(hexing_t *hx)
{
  const wuss_menu_t *fontmenu;
  wuss_menu_item_t  *items;

  fontmenu = hexing_fontmenu(hx);
  if (fontmenu == NULL)
    return result_OOM;

  items = hx->items;
  WUSS_MENU_ITEM_WINDOW(items, HX_MENU_INFO, "Info", wuss_MENU_ITEM_PRE_OPEN,
                        wuss_info_window(hx->info));
  taskapp_save_row(&hx->base, items, HX_MENU_SAVE, wuss_MENU_ITEM_NONE);
  WUSS_MENU_ITEM_MENU(items, HX_MENU_FONT, "Font",
                      wuss_MENU_ITEM_BORROWED_SUBMENU | wuss_MENU_ITEM_PRE_OPEN,
                      fontmenu);
  WUSS_MENU_ITEM_SHORTCUT(items, HX_MENU_UNDO, "Undo",wuss_MENU_ITEM_DASHED,
                          "F8");
  WUSS_MENU_ITEM_SHORTCUT(items, HX_MENU_REDO, "Redo", wuss_MENU_ITEM_NONE,
                          "F9");
  WUSS_MENU_ITEM_WINDOW(items, HX_MENU_GOTO, "Goto offset",
                        wuss_MENU_ITEM_DASHED | wuss_MENU_ITEM_PRE_OPEN,
                        promptbox_window(hx->go));
  items[HX_MENU_GOTO].shortcut = "F5"; /* opens the box on its own */
  WUSS_MENU_ITEM(items, HX_MENU_REVERT, "Revert to saved",
                 wuss_MENU_ITEM_NONE);
  WUSS_MENU_TITLE(hx->base.menu, "Hexing", items, HX_MENU__COUNT);

  return result_OK;
}

static result_t hexing_menu_select(hexing_t *hx, const wuss_event_t *event)
{
  result_t    rc;
  const char *name;

  name = wuss_fontmenu_selected(hx->base.wuss, event);
  if (name != NULL)
  {
    rc = hexing_set_font(hx, name);
    /* an ADJUST pick leaves the menu open */
    wuss_fontmenu_set_ticked_live(hx->base.wuss, hx->base.menu_handle,
                                  hexing_font_row(hx));
    return rc;
  }

  if (event->data.menu_select.menu != &hx->base.menu)
    return result_OK;

  switch (event->data.menu_select.index)
  {
  case HX_MENU_UNDO:
    hexing_undo(hx, 0);
    break;
  case HX_MENU_REDO:
    hexing_undo(hx, 1);
    break;
  case HX_MENU_GOTO: /* only by its key: a click on the row opens the leaf */
    return promptbox_open(hx->go);
  case HX_MENU_REVERT:
    return hexing_revert(hx);
  default:
    break;
  }

  return result_OK;
}

/* ----- input ----- */

static result_t hexing_mouse(hexing_t *hx, const wuss_event_t *event)
{
  point_t p;
  int     row;
  int     col;
  int     i;
  int     chars;
  long    offset;

  if (event->data.mouse.action != wuss_MOUSE_DOWN)
    return result_OK;

  if (event->data.mouse.button & wuss_BUTTON_MENU)
  {
    hexing_menu_update(hx);
    return wuss_menu_open_at_pointer(hx->base.delegate, &hx->base.menu,
                                     &hx->base.menu_handle);
  }

  if ((event->data.mouse.button &
       (wuss_BUTTON_SELECT | wuss_BUTTON_ADJUST)) == 0)
    return result_OK;

  p = event->data.mouse.point;
  if (p.y < HX_INSET || p.x < HX_INSET)
    return result_OK;

  row = (p.y - HX_INSET) / hx->ch;
  col = (p.x - HX_INSET) / hx->cw;

  if (col >= HX_COL_CHARS && col < HX_COLS)
  {
    chars = 1;
    i     = col - HX_COL_CHARS;
  }
  else
  {
    chars = 0;
    for (i = HX_ROW - 1; i >= 0; i--)
      if (col >= hexing_hex_col(i))
        break;
    if (i < 0 || col > hexing_hex_col(i) + 1)
      return result_OK;
  }

  offset = (long) row * HX_ROW + i;
  if (offset >= (long) hexing_length(hx))
    return result_OK;

  hx->chars = chars;
  hexing_move(hx, offset);
  return result_OK;
}

/* type value into the cursor's byte, from the hex or character column */
static void hexing_type(hexing_t *hx, int code)
{
  unsigned char b;
  int           v;
  int           low;

  b   = hexingdoc_byte(hx->doc, hx->cursor);
  v   = isdigit(code) ? code - '0' : tolower(code) - 'a' + 10;
  low = hx->low; /* the second nibble merges into the first's step */

  if (hx->chars)
    b = (unsigned char) code;
  else if (!low)
    b = (unsigned char) ((v << 4) | (b & 0x0F));
  else
    b = (unsigned char) ((b & 0xF0) | v);

  if (hexingdoc_set(hx->doc, hx->cursor, b, low) != result_OK)
    return;

  if (hx->chars || low)
    hexing_move(hx, (long) hx->cursor + 1);
  else
    hx->low = 1;

  hexing_changed(hx);
}

static result_t hexing_key(hexing_t *hx, const wuss_event_t *event)
{
  result_t rc;
  int      code;
  int      ctrl;
  box_t    content;
  long     page;
  long     at;

  hexing_menu_update(hx);

  code = event->data.key.code;
  ctrl = (event->data.key.modifiers & wuss_KEY_MOD_CTRL) != 0;
  at   = (long) hx->cursor;

  if (hexing_length(hx) > 0 && ctrl &&
      (code == wuss_KEY_HOME || code == wuss_KEY_END))
  {
    hexing_move(hx, code == wuss_KEY_HOME ? 0 : LONG_MAX);
    return result_OK;
  }

  if (!task_key_is_plain(hx->base.delegate, &hx->base.menu, event, &rc))
    return rc;

  if (hexing_length(hx) == 0)
    return result_WUSS_KEY_UNCLAIMED;

  wuss_window_get_content_bounds(hx->base.window, &content);
  page = MAX(1, (content.y1 - content.y0) / hx->ch - 1) * HX_ROW;

  switch (code)
  {
  case wuss_KEY_LEFT:
    hexing_move(hx, at - 1);
    break;
  case wuss_KEY_RIGHT:
    hexing_move(hx, at + 1);
    break;
  case wuss_KEY_UP:
    if (at >= HX_ROW)
      hexing_move(hx, at - HX_ROW);
    break;
  case wuss_KEY_DOWN:
    if (at + HX_ROW < (long) hexing_length(hx))
      hexing_move(hx, at + HX_ROW);
    break;
  case wuss_KEY_PAGE_UP:
    hexing_move(hx, at - page);
    break;
  case wuss_KEY_PAGE_DOWN:
    hexing_move(hx, at + page);
    break;
  case wuss_KEY_HOME:
    hexing_move(hx, at - at % HX_ROW);
    break;
  case wuss_KEY_END:
    hexing_move(hx, at - at % HX_ROW + HX_ROW - 1);
    break;
  case wuss_KEY_TAB:
    hx->chars = !hx->chars;
    hx->low   = 0;
    hexing_touch(hx, hx->cursor, hx->cursor);
    hexing_show_cursor(hx);
    break;
  default:
    if (hx->chars ? (code >= 0x20 && code < 0x7F) :
                    (code < 0x80 && isxdigit(code)))
    {
      hexing_type(hx, code);
      break;
    }
    return result_WUSS_KEY_UNCLAIMED;
  }

  return result_OK;
}

/* ----------------------------------------------------------------------- */

static void hexing_quit(hexing_t *hx)
{
  hexing_t **p;

  for (p = &g.open; *p != NULL; p = &(*p)->next)
    if (*p == hx)
    {
      *p = hx->next;
      break;
    }

  promptbox_destroy(hx->go);
  hx->go = NULL;
  wuss_dcs_destroy(hx->revert);
  hx->revert = NULL;
  hexing_release_font(hx);
  hexingdoc_destroy(hx->doc);
  hx->doc = NULL;
}

static result_t hexing_handle(wuss_window_t      *window,
                              const wuss_event_t *event,
                              void               *task_data)
{
  result_t  rc;
  hexing_t *hx;

  hx = task_data;
  if (hx->doc == NULL || hx->font == NULL)
    return result_OK; /* not built yet, or failed to build */

  switch (event->kind)
  {
  case wuss_EVENT_QUIT:
    hexing_quit(hx);
    return result_OK;

  case wuss_EVENT_CLOSE:
    if (window == hx->base.window)
    {
      hx->status = NULL; /* the pane closes with its parent */
      wuss_info_destroy(hx->info);
      hx->info = NULL;
    }
    return result_OK;

  case wuss_EVENT_REDRAW:
    if (window == hx->base.window)
      hexing_redraw(hx, event);
    else if (window != NULL && window == hx->status)
      hexing_redraw_status(hx, event);
    return result_OK;

  case wuss_EVENT_MOUSE:
    return hexing_mouse(hx, event);

  case wuss_EVENT_KEY:
    return hexing_key(hx, event);

  case wuss_EVENT_MENU_SELECT:
    rc = hexing_menu_select(hx, event);
    hexing_menu_update(hx);
    return rc;

  case wuss_EVENT_PRE_SUBMENU_OPEN:
    return hexing_pre_submenu_open(hx, event);

  case wuss_EVENT_PRE_SHOW:
    if (hx->info != NULL && window == wuss_info_window(hx->info))
    {
      rc = hexing_info_update(hx);
      if (rc != result_OK)
        return rc;
    }
    if (event->data.pre_show.handle == NULL)
      return result_OK;
    return wuss_menu_open_window_now(event->data.pre_show.handle,
                                     event->data.pre_show.index);

  case wuss_EVENT_MESSAGE:
    if (window == NULL || window != hx->base.window)
      return result_OK;
    return taskapp_window_data_load(hx->base.wuss, hx->base.delegate, hx,
                                    (taskapp_data_load_fn_t) hexing_open,
                                    event->data.message);

  case wuss_EVENT_CLOSE_ADJUST:
    if (window != hx->base.window)
      return result_OK;
    return task_close_adjust(hx->base.wuss, hx->base.delegate, window,
                             hx->base.path, event);

  default:
    return result_OK;
  }
}

/* ----------------------------------------------------------------------- */

/* open the window on hx->doc */
static result_t hexing_build(hexing_t *hx)
{
  result_t   rc;
  size2d_t   doc;
  int        w;
  int        h;
  int        status_h;
  filetype_t type;

  (void) hexing_load_font(hx, HX_FONT); /* falls back, so cannot fail */

  doc      = hexing_doc_size(hx);
  w        = doc.w;
  h        = doc.h;
  status_h = hexing_status_height(hx);

  /* the pane takes its height, and a divider, from the content */
  rc = wuss_window_create_at(hx->base.delegate, &task_place,
                             SIZE2D(w, MIN(h, HX_VIEW * hx->ch +
                                           2 * HX_INSET) +
                                       status_h + HX_DIVIDER),
                             "Hexing",
                             (wuss_WINDOW_DEFAULT & ~wuss_WINDOW_HSCROLL) |
                             wuss_WINDOW_FOCUSABLE | wuss_WINDOW_TEXT,
                             wuss_BACKDROP_COLOUR(wuss_COLOUR_WHITE),
                             SIZE2D(w, h), SIZE2D(w, MIN(h, hx->ch * 4)),
                             &hx->base.window);
  if (rc != result_OK)
    return rc;

  rc = wuss_window_create_at(hx->base.delegate, &task_place,
                             SIZE2D(w, status_h), NULL,
                             wuss_WINDOW_NO_TITLEBAR |
                             wuss_WINDOW_NO_OUTLINE,
                             wuss_BACKDROP_COLOUR(wuss_COLOUR_WINDOW),
                             SIZE2D(w, status_h), SIZE2D(0, 0), &hx->status);
  if (rc != result_OK)
    return rc;

  rc = wuss_window_attach_pane(hx->status, hx->base.window,
                               wuss_EDGE_BOTTOM);
  if (rc != result_OK)
    return rc;

  rc = hexing_info_update(hx);
  if (rc != result_OK)
    return rc;

  rc = promptbox_create(hx->base.wuss, &hx->items[HX_MENU_GOTO],
                        "Goto offset", "Go", hexing_goto_fill,
                        hexing_goto_accept, hx, &hx->go);
  if (rc != result_OK)
    return rc;

  /* ponytail: the type comes from the extension, so on RISC OS a save to a
   * new name is typed Data; read the source's type if that matters */
  type = filetype_from_path(hx->base.path);
  wuss_saveas_set_filetype(hx->base.saveas, &type);

  rc = hexing_menu_build(hx);
  if (rc != result_OK)
    return rc;
  hexing_menu_update(hx);
  hexing_title(hx);
  (void) wuss_set_focus(hx->base.wuss, hx->base.window);

  return result_OK;
}

static void hexing_front(hexing_t *hx)
{
  if (hx->base.window == NULL)
    return;

  wuss_window_restack(hx->base.window, wuss_ZORDER_FRONT);
  (void) wuss_set_focus(hx->base.wuss, hx->base.window);
}

/* taskapp_data_load_fn_t, on a fresh instance (a hexing_t). A file already
 * open is brought to the front instead */
static result_t hexing_load(void *instance, const char *path)
{
  result_t  rc;
  hexing_t *hx;
  hexing_t *open;
  char      message[DPTLIB_MAXPATH + 96];

  hx = instance;

  open = hexing_find(path);
  if (open != NULL)
  {
    hexing_front(open);
    wuss_task_destroy(hx->base.delegate);
    return result_OK;
  }

  rc = hexingdoc_load(path, &hx->doc);
  if (rc == result_OK)
  {
    taskapp_set_path(&hx->base, path);
    hx->next = g.open;
    g.open   = hx;

    rc = hexing_build(hx);
    if (rc == result_OK)
      return result_OK;
  }

  if (rc == result_TOO_BIG)
    snprintf(message, sizeof(message),
             "'%s' is too big: Hexing opens files of up to %d MiB.",
             path_leaf(path), HEXINGDOC_MAX / (1024 * 1024));
  else
    snprintf(message, sizeof(message), "'%s' will not open: %s.",
             path_leaf(path), wuss_result_string(rc));
  hexing_report(hx->base.wuss, message);
  wuss_task_destroy(hx->base.delegate); /* its QUIT frees the doc */
  return rc;
}

/* wuss_saveas_save_fn_t: opaque is the hexing_t */
static result_t hexing_save(const char *path, void *opaque)
{
  result_t  rc;
  hexing_t *hx;
  char      message[DPTLIB_MAXPATH + 96];

  hx = opaque;

  rc = hexingdoc_save(hx->doc, path);
  if (rc != result_OK)
  {
    snprintf(message, sizeof(message), "'%s' was not saved: %s.",
             path_leaf(path), wuss_result_string(rc));
    hexing_report(hx->base.wuss, message);
    return rc;
  }

  taskapp_set_path(&hx->base, path);
  hexing_changed(hx);
  return result_OK;
}

/* taskapp_spawn_fn_t: param is the path */
static result_t hexing_spawn_open(wuss_t *wuss, void *param, void **out)
{
  result_t rc;
  void    *instance;

  rc = taskapp_instance_create(wuss, &hexing_desc, &instance);
  if (rc != result_OK)
    return rc;

  *out = instance;
  return hexing_load(instance, param);
}

static result_t hexing_open(void *instance, const char *path)
{
  hexing_t *hx;
  hexing_t *open;
  char      copy[DPTLIB_MAXPATH];

  hx = instance;

  open = hexing_find(path);
  if (open != NULL)
  {
    hexing_front(open);
    return result_OK;
  }

  /* path may be pathf's shared buffer */
  snprintf(copy, sizeof(copy), "%s", path);

  return taskapp_spawn(hx->base.wuss, &hexing_desc, hexing_spawn_open, copy,
                       NULL);
}

result_t hexing_app_create(wuss_t *wuss)
{
  return taskapp_install(wuss, &hexing_desc);
}

#endif /* WUSS_APP */
