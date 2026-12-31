/* wuss/tasks/common/common.h -- helpers shared by the wuss tasks */

#ifndef TASKS_COMMON_H
#define TASKS_COMMON_H

#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "base/debug.h"
#include "base/result.h"
#include "framebuf/bitmap.h"
#include "framebuf/bmfont.h"
#include "framebuf/screen.h"
#include "geom/box.h"
#include "geom/point.h"
#include "geom/size.h"
#include "io/filetype.h"
#include "io/path.h"
#include "wuss/component/colourmenu.h"
#include "wuss/icon-spec.h"
#include "wuss/icon.h"
#include "wuss/menu.h"
#include "wuss/message.h"
#include "wuss/task.h"
#include "wuss/window.h"
#include "wuss/wuss.h"

/* braced initialiser for a wuss_proginfo_desc_t, filling in the author and
 * version lines every task shares; icon may be NULL */
#define TASK_PROGINFO_DESC(name, purpose, icon) \
  { name, purpose, "© Wuss contributors", WUSS_VERSION " (" __DATE__ ")", icon }

/* where a task's window opens: in the free region of the safe area
 * nearest the pointer, else centred on the pointer */
static const wuss_place_t task_place =
{
  wuss_PLACE_SPARE | wuss_PLACE_POINTER,
  wuss_ALIGN_CENTRE, NULL, { 0, 0 }, { 0, 0, 0, 0 }
};

/* where a task's second window opens: as task_place, but cascaded from
 * parent rather than centred on the pointer when there is no free region */
static inline wuss_place_t task_place_after(const wuss_window_t *parent)
{
  wuss_place_t place;

  place             = task_place;
  place.relative_to = parent;
  place.offset      = POINT(32, 32);

  return place;
}

/* where a browser-style child window opens: cascaded from parent even when
 * there is a free region, so it reads as opened from there. NULL parent gives
 * task_place */
static inline wuss_place_t task_place_from(const wuss_window_t *parent)
{
  wuss_place_t place;

  place = task_place_after(parent);
  if (parent != NULL)
    place.flags &= ~wuss_PLACE_SPARE;

  return place;
}

/* create a focusable window with no backdrop whose document is exactly size,
 * as most tasks want */
static inline result_t task_window_create(wuss_task_t    *task,
                                          size2d_t        size,
                                          const char     *title,
                                          wuss_window_t **window)
{
  return wuss_window_create_at(task,
                               &task_place,
                               size,
                               title,
                               wuss_WINDOW_DEFAULT | wuss_WINDOW_FOCUSABLE,
                               wuss_NO_BACKDROP,
                               size,
                               SIZE2D(0, 0),
                               window);
}

/* fit *window and its document to size, first opening it, placed for that
 * size, if it is not open yet: a window showing a loaded file opens once the
 * file's size is known rather than at a placeholder size */
static inline result_t task_window_fit(wuss_task_t        *task,
                                       wuss_window_t     **window,
                                       const char         *title,
                                       wuss_window_flags_t flags,
                                       wuss_backdrop_t     bg,
                                       size2d_t            size,
                                       size2d_t            min_doc)
{
  result_t rc;

  if (*window == NULL)
    return wuss_window_create_at(task, &task_place, size, title, flags, bg,
                                 size, min_doc, window);

  rc = wuss_window_resize(*window, size);
  if (rc != result_OK)
    return rc;

  return wuss_window_set_doc(*window, size);
}

/* UTF-8 for U+25C6 BLACK DIAMOND, between a document title's leaf and app.
 * Drawn from the symbol font. */
#define TASK_TITLE_DIAMOND "\xE2\x97\x86"

/* title window for its document: "LEAF <> APP" (<> being the diamond), or
 * "*LEAF <> APP" when edited, or just "APP" with no document (leaf NULL). A
 * view that scales passes its scale as percent, giving "LEAF at 200% <> APP";
 * others pass 0 */
static inline void task_set_doc_title(wuss_window_t *window,
                                      const char    *leaf,
                                      const char    *app,
                                      int            edited,
                                      int            percent)
{
  char title[256];

  if (leaf == NULL)
    snprintf(title, sizeof(title), "%s", app);
  else if (percent > 0)
    snprintf(title, sizeof(title), "%s%s at %d%% " TASK_TITLE_DIAMOND " %s",
             edited ? "*" : "", leaf, percent, app);
  else
    snprintf(title, sizeof(title), "%s%s " TASK_TITLE_DIAMOND " %s",
             edited ? "*" : "", leaf, app);

  wuss_window_set_title(window, title);
}

/* wuss_EVENT_CLOSE_ADJUST on a document window, as RISC OS: close window
 * unless Shift is held, then ask the Filer to open the directory holding
 * path. A vetoed close (e.g. a Discard, Cancel or Save prompt) opens no
 * directory, so the Filer window does not cover the prompt. path is the
 * document's file, or "" if it has none (nothing is sent).
 *
 * The close can free task (an autoclose instance) and path with it, so the
 * directory is copied first and the app's root task sends it. A task that
 * is its own root sends before the close, as it may not outlive it */
static inline result_t task_close_adjust(wuss_t             *wuss,
                                         wuss_task_t        *task,
                                         wuss_window_t      *window,
                                         const char         *path,
                                         const wuss_event_t *event)
{
  result_t     rc;
  char         dir[DPTLIB_MAXPATH];
  int          has_dir;
  wuss_task_t *root;

  has_dir = path_parent(path, dir, sizeof(dir));
  root    = wuss_task_get_root(task);

  if (has_dir && root == task)
  {
    (void) wuss_send(task, NULL, wuss_MESSAGE_FILER_OPEN_DIR,
                     dir, strlen(dir) + 1, 0);
    has_dir = 0;
  }

  if ((event->data.close_adjust.modifiers & wuss_KEY_MOD_SHIFT) == 0)
  {
    rc = wuss_window_try_close(window);
    if (rc != result_OK)
      return rc;
  }

  if (has_dir)
    (void) wuss_send(root, NULL, wuss_MESSAGE_FILER_OPEN_DIR,
                     dir, strlen(dir) + 1, 0);

  return result_OK;
}

/* offer a key event to menu's shortcuts. returns non-zero if the task should
 * handle the key itself: no shortcut claimed it and neither Ctrl nor Alt is
 * held. otherwise returns zero with *rc set to what the handler returns */
static inline int task_key_is_plain(wuss_task_t        *task,
                                    const wuss_menu_t  *menu,
                                    const wuss_event_t *key,
                                    result_t           *rc)
{
  *rc = wuss_menu_dispatch_shortcut(task, menu, key);
  if (*rc != result_WUSS_KEY_UNCLAIMED)
    return 0;

  return (key->data.key.modifiers &
          (wuss_KEY_MOD_CTRL | wuss_KEY_MOD_ALT)) == 0;
}

/* give window the input focus if it opens in place of parent (over), which is
 * about to close, and parent has the focus: keys then reach window rather
 * than nothing */
static inline void task_focus_over(wuss_t              *wuss,
                                   wuss_window_t       *window,
                                   const wuss_window_t *parent,
                                   int                  over)
{
  if (over && parent != NULL && wuss_get_focus(wuss) == parent)
    (void) wuss_set_focus(wuss, window);
}

/* scroll window for a scroll key, as the filer: Home and End go to the top
 * and bottom, Page Up and Page Down by a page, and with Ctrl held Page Up,
 * Page Down, Up and Down go to the top and bottom. Returns non-zero if the
 * key was one of these */
static inline int task_scroll_key(wuss_window_t      *window,
                                  const wuss_event_t *key)
{
  int     ctrl;
  box_t   content;
  int     page;
  point_t delta;

  if (key->data.key.modifiers & (wuss_KEY_MOD_ALT | wuss_KEY_MOD_SHIFT))
    return 0;

  ctrl = (key->data.key.modifiers & wuss_KEY_MOD_CTRL) != 0;

  wuss_window_get_content_bounds(window, &content);
  page = content.y1 - content.y0;

  delta.x = 0;
  switch (key->data.key.code)
  {
  case wuss_KEY_HOME:
    if (ctrl)
      return 0;
    delta.y = -INT_MAX / 2;
    break;

  case wuss_KEY_END:
    if (ctrl)
      return 0;
    delta.y = INT_MAX / 2;
    break;

  case wuss_KEY_PAGE_UP:
    delta.y = ctrl ? -INT_MAX / 2 : -page;
    break;

  case wuss_KEY_PAGE_DOWN:
    delta.y = ctrl ? INT_MAX / 2 : page;
    break;

  case wuss_KEY_UP:
    if (!ctrl)
      return 0;
    delta.y = -INT_MAX / 2;
    break;

  case wuss_KEY_DOWN:
    if (!ctrl)
      return 0;
    delta.y = INT_MAX / 2;
    break;

  default:
    return 0;
  }

  wuss_window_scroll_by(window, delta);
  return 1;
}

/* a confdlg applied callback's work for a square window "size" pixels across:
 * resize it if size has moved off old_size, then redraw. A NULL window
 * (closed while its dialogue lingers) is left alone */
static inline result_t task_resize_square(wuss_window_t *window,
                                          int            old_size,
                                          int            size)
{
  result_t rc;

  if (window == NULL)
    return result_OK;

  if (size != old_size)
  {
    rc = wuss_window_resize(window, SIZE2D(size, size));
    if (rc != result_OK)
      return rc;
    rc = wuss_window_set_doc(window, SIZE2D(size, size));
    if (rc != result_OK)
      return rc;
  }

  wuss_window_invalidate_visible(window);

  return result_OK;
}

/* answer a wuss_EVENT_PRE_SUBMENU_OPEN: colours' leaves retarget the shared
 * colourmenu; every other leaf opens its own submenu unchanged */
static inline result_t task_pre_submenu_open(wuss_colourlist_t  *colours,
                                             const wuss_t       *wuss,
                                             const wuss_event_t *event)
{
  result_t           rc;
  wuss_menu_handle_t handle;
  int                index;

  if (wuss_colourlist_pre_open(colours, wuss, event, &rc))
    return rc;

  handle = event->data.pre_submenu_open.handle;
  index  = event->data.pre_submenu_open.index;

  return wuss_menu_open_submenu_now(handle, index,
                                    wuss_menu_handle_menu(handle)->items[index].submenu);
}

/* pixel width of text in the desktop font, for sizing stack leaves; 0 for
 * empty text, which bmfont_measure rejects */
static inline int task_text_width(const wuss_t *wuss, const char *text)
{
  bmfont_width_t width;

  width = 0;
  if (text[0] != '\0')
    (void) bmfont_measure(wuss_get_font(wuss), text, (int) strlen(text), NULL,
                          INT_MAX, NULL, &width);

  return width;
}

/* glyph for a file of RISC OS type riscos: "file_" plus the type in lower
 * case hex (0xC85 finds "file_c85"), else the generic "file_unk". Looked up
 * through task's pools; NULL if neither is there */
static inline const bitmap_t *task_file_glyph(const wuss_task_t *task,
                                              unsigned int       riscos)
{
  char            name[16];
  const bitmap_t *bm;

  snprintf(name, sizeof(name), "file_%03x", riscos);
  bm = wuss_task_iconpool_find(task, name);
  if (bm == NULL)
    bm = wuss_task_iconpool_find(task, "file_unk");

  return bm;
}

/* the leafname of the image at path less its ".png", ".jpg" or ".jpeg"
 * extension (all lower or all upper case), into name (capacity cap). zero if
 * it has none of them or does not fit */
static inline int task_image_name(const char *path, char *name, size_t cap)
{
  static const char *exts[] =
  {
    ".png", ".jpg", ".jpeg", ".PNG", ".JPG", ".JPEG"
  };

  const char *leaf;
  size_t      i;

  leaf = path_leaf(path);
  for (i = 0; i < sizeof(exts) / sizeof(exts[0]); i++)
    if (path_leaf_strip_ext(leaf, exts[i], name, cap))
      return 1;

  return 0;
}

/* load the PNG or JPEG at path into *bm as RGBA8888, with its name as
 * task_image_name gives. result_BAD_ARG if path is not such an image; a load
 * failure is logged under who and returned */
static inline result_t task_image_load(const char *path,
                                       char       *name,
                                       size_t      cap,
                                       bitmap_t   *bm,
                                       const char *who)
{
  result_t rc;

  if (!task_image_name(path, name, cap))
    return result_BAD_ARG;

  rc = bitmap_load_deep(NULL, bm, path, pixelfmt_rgba8888);
  if (rc != result_OK)
    logf_warning("%s: cannot load \"%s\" (rc=0x%X)", who, path, rc);

  return rc;
}

/* smallest width of a button labelled text inside a border of the given
 * width: the text plus two spaces either side */
static inline int task_button_width(const wuss_t *wuss,
                                    const char   *text,
                                    int           border)
{
  return task_text_width(wuss, text) + 4 * task_text_width(wuss, " ") +
         2 * border;
}

/* the "gright" pop-up arrow bitmap, or NULL if the icon set lacks it */
static inline const bitmap_t *task_arrow_bitmap(const wuss_t *wuss)
{
  int idx;

  idx = wuss_iconpool_lookup(wuss, "gright");

  return (idx >= 0) ? wuss_iconpool_bitmap(wuss, idx) : NULL;
}

/* width of a menu-opening button: the "gright" arrow, else a ">" button */
static inline int task_arrow_width(const wuss_t *wuss)
{
  const bitmap_t *bm;

  bm = task_arrow_bitmap(wuss);

  return (bm != NULL)
         ? bm->size.w
         : task_button_width(wuss, ">", wuss_STD_SECONDARY_BUTTON_BORDER);
}

/* the box of a menu-opening button at the left of box: the "gright" arrow's
 * size, centred vertically, else box itself for a ">" button */
static inline box_t task_arrow_box(const wuss_t *wuss, box_t box)
{
  const bitmap_t *bm;

  bm = task_arrow_bitmap(wuss);
  if (bm == NULL)
    return box;

  return (box_t) BOX_POS_SIZE(box.x0,
                              box.y0 + (box.y1 - box.y0 - bm->size.h) / 2,
                              bm->size.w, bm->size.h);
}

/* fills in spec as a button in task_arrow_box(box) that opens a menu: the
 * "gright" arrow, else a ">" action button */
static inline void task_arrow_spec(const wuss_t     *wuss,
                                   box_t             box,
                                   wuss_icon_spec_t *spec)
{
  if (task_arrow_bitmap(wuss) == NULL)
  {
    wuss_icon_spec_action(spec, box, ">", 0);
    return;
  }

  memset(spec, 0, sizeof(*spec));
  spec->bbox  = task_arrow_box(wuss, box);
  spec->type  = wuss_ICON_TYPE_BITMAP;
  spec->flags = wuss_ICON_FLAGS_INTERACTIVE;
  spec->u.bitmap.name         = "gright";
  spec->u.bitmap.pressed_name = "gright-p";
}

/* fills in one slider row's three icon specs at (x,y): a label label_w wide,
 * right-justified, a slider slider_w wide, then a value readout value_w wide.
 * buf holds the readout's text, WUSS_SLIDER_ROW_BUF bytes */
static inline void task_slider_row_specs(const wuss_t     *wuss,
                                         wuss_icon_spec_t *label,
                                         wuss_icon_spec_t *slider,
                                         wuss_icon_spec_t *value,
                                         int               x,
                                         int               y,
                                         int               label_w,
                                         int               slider_w,
                                         int               value_w,
                                         const char       *text,
                                         int               min,
                                         int               max,
                                         int               current,
                                         const char       *fmt,
                                         char             *buf)
{
  int   h;
  box_t label_box, slider_box, value_box;

  h          = wuss_std_height(wuss, wuss_STD_SLIDER);
  label_box  = (box_t) BOX_POS_SIZE(x, y, label_w, h);
  slider_box = (box_t) BOX_POS_SIZE(x + label_w + wuss_STD_GAP, y,
                                    slider_w, h);
  value_box  = (box_t) BOX_POS_SIZE(x + label_w + slider_w +
                                    2 * wuss_STD_GAP, y, value_w, h);

  wuss_icon_spec_label(label, label_box, text, wuss_ICON_FLAGS_JUSTIFY_RIGHT);
  wuss_icon_spec_slider_row(slider, value, slider_box, value_box,
                            wuss_SLIDER_HORIZONTAL, min, max, current, fmt, 0,
                            buf, WUSS_SLIDER_ROW_BUF);
}

/* smallest width of a field or display holding text: the text plus a space
 * either side */
static inline int task_field_width(const wuss_t *wuss, const char *text)
{
  return task_text_width(wuss, text) + 2 * task_text_width(wuss, " ");
}

/* resize a dialogue to a newly solved layout: min size, doc and visible
 * size all become size. used on wuss_EVENT_RELAYOUT */
static inline result_t task_fit_window(wuss_window_t *window, size2d_t size)
{
  result_t rc;

  rc = wuss_window_set_min_size(window, size);
  if (rc != result_OK)
    return rc;

  rc = wuss_window_set_doc(window, size);
  if (rc != result_OK)
    return rc;

  return wuss_window_resize(window, size);
}

/* as task_fit_window, but for a window the user can resize: its min size is
 * left alone. An axis shown in full stays in full at the new size; one the
 * user shrank keeps its size, cut only to fit the new doc. */
static inline result_t task_refit_window(wuss_window_t *window,
                                         size2d_t       size)
{
  result_t rc;
  size2d_t old_doc;
  box_t    content;
  int      w, h;

  wuss_window_get_doc(window, &old_doc);
  wuss_window_get_content_bounds(window, &content);
  w = content.x1 - content.x0;
  h = content.y1 - content.y0;

  rc = wuss_window_set_doc(window, size);
  if (rc != result_OK)
    return rc;

  w = (w >= old_doc.w) ? size.w : MIN(w, size.w);
  h = (h >= old_doc.h) ? size.h : MIN(h, size.h);

  return wuss_window_resize(window, SIZE2D(w, h));
}

/* fill box with a light and dark grey checkerboard of 4 pixel squares phased
 * to origin, to show through transparent pixels drawn over it */
static inline void task_draw_checks(screen_t    *scr,
                                    const box_t *box,
                                    point_t      origin)
{
  screen_fill_checks(scr, box, origin, 4, colour_rgb(0xCC, 0xCC, 0xCC),
                     colour_rgb(0xFF, 0xFF, 0xFF));
}

/* arm length of the crosshair that task_draw_tiles puts at each tile's
 * top-left */
#define TASK_CROSS (3)

/* draw a small crosshair centred on p: black, with a white centre line, so
 * it shows on any image */
static inline void task_draw_crosshair(screen_t *scr, point_t p)
{
  const int r = TASK_CROSS;

  screen_fill_rect(scr, p.x - r, p.y - 1, SIZE2D(2 * r + 1, 3),
                   colour_rgb(0x00, 0x00, 0x00));
  screen_fill_rect(scr, p.x - 1, p.y - r, SIZE2D(3, 2 * r + 1),
                   colour_rgb(0x00, 0x00, 0x00));
  screen_fill_hline(scr, p.x - r + 1, p.y, 2 * r - 1,
                    colour_rgb(0xFF, 0xFF, 0xFF));
  screen_fill_rect(scr, p.x, p.y - r + 1, SIZE2D(1, 2 * r - 1),
                   colour_rgb(0xFF, 0xFF, 0xFF));
}

/* fill box with copies of bm, a crosshair marking each one's top-left. base
 * is the screen position of one tile's top-left, at most one tile right of or
 * below box's top-left */
static inline result_t task_draw_tiles(screen_t       *scr,
                                       const box_t    *box,
                                       const bitmap_t *bm,
                                       point_t         base,
                                       screen_dither_t dithering)
{
  result_t rc;
  int      x, y;

  /* dithered, as the desktop is often 16 colours */
  rc = screen_copy_bitmap_tiled_dithered(scr, box, bm, base, dithering);
  if (rc != result_OK)
    return rc;

  for (y = base.y - bm->size.h; y <= box->y1 + TASK_CROSS; y += bm->size.h)
    for (x = base.x - bm->size.w; x <= box->x1 + TASK_CROSS; x += bm->size.w)
      task_draw_crosshair(scr, POINT(x, y));

  return result_OK;
}

#endif /* TASKS_COMMON_H */
