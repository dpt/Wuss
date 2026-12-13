/* wuss/tasks/reading/reading.c -- Reading task for Markdown and text files */

#ifdef WUSS_APP

#include <stdio.h>
#include <stdlib.h>

#include <string.h>

#ifdef FORTIFY
#include "fortify/fortify.h"
#endif

#include "base/debug.h"
#include "base/utils.h"
#include "framebuf/bmfontfamily.h"
#include "framebuf/palettes.h"
#include "geom/box.h"
#include "geom/point.h"
#include "io/path.h"
#include "wuss/menu.h"
#include "wuss/message.h"
#include "wuss/component/error.h"

#include "reading.h"
#include "../common/taskapp.h"
#include "../common/common.h"

#define READING_INSET 4
#define LEADING       2

/* the rows of task->top_items[] */
enum
{
  READING_MENU_FONT,
  READING_MENU_SPACING,
  READING_MENU_ALIGN,
  READING_MENU_COLOURS,
  READING_MENU_RESET
};

/* ----------------------------------------------------------------------- */

/* task->base.wuss's shared font menu, retargeted at its bmfonts dir -- cheap
 * to call repeatedly since wuss_fontmenu_menu only rebuilds when the dir or
 * flags actually change */
static const wuss_menu_t *reading_fontmenu(reading_task_t *task)
{
  const char *resources;
  const char *bmfonts_dir;

  resources   = wuss_get_resources(task->base.wuss);
  bmfonts_dir = pathf("%s/resources/bmfonts", resources);
  return wuss_fontmenu_menu(task->base.wuss, bmfonts_dir, "Font",
                            wuss_FONTMENU_FAMILIES);
}

/* menu's row for the current family, or -1 if it lists no such family */
static int reading_font_row(const reading_task_t *task,
                            const wuss_menu_t    *menu)
{
  int i;

  for (i = 0; i < menu->nitems; i++)
    if (strcmp(menu->items[i].text, task->family) == 0)
      return i;

  return -1;
}

/* release the fonts this task acquired; the system font (family "") is
 * wuss's, not ours */
static void reading_release_fonts(reading_task_t *task)
{
  if (task->family[0] == '\0')
    return;

  bmfontcache_release(wuss_get_font_cache(task->base.wuss), task->md.font);
  if (task->md.bold != NULL)
    bmfontcache_release(wuss_get_font_cache(task->base.wuss), task->md.bold);
  if (task->md.italic != NULL)
    bmfontcache_release(wuss_get_font_cache(task->base.wuss),
                        task->md.italic);
  if (task->md.bold_italic != NULL)
    bmfontcache_release(wuss_get_font_cache(task->base.wuss),
                        task->md.bold_italic);
}

/* make family name the paragraph's: its Regular face (or its first face if
 * it has none), and its Bold, Italic and Bold Italic faces, if any. On
 * failure the current fonts stay. */
static result_t reading_load_family(reading_task_t *task, const char *name)
{
  result_t            rc;
  const char         *resources;
  bmfontfamily_t     *family;
  const bmfontface_t *face;
  bmfontcache_t      *cache;
  bmfont_t           *font;
  bmfont_t           *bold;
  bmfont_t           *italic;
  bmfont_t           *bold_italic;

  if (strcmp(name, task->family) == 0)
    return result_OK;

  if (strlen(name) >= sizeof(task->family))
    return result_BUFFER_OVERFLOW;

  resources = wuss_get_resources(task->base.wuss);
  rc = bmfontfamily_scan(NULL,
                         pathf("%s/resources/bmfonts/%s", resources, name),
                         &family);
  if (rc != result_OK)
    return rc;

  face = bmfontfamily_find(family, bmfontfamily_WEIGHT_REGULAR,
                           bmfontfamily_SLANT_UPRIGHT);
  if (face == NULL)
    face = bmfontfamily_face(family, 0); /* a scanned family has a face */

  cache = wuss_get_font_cache(task->base.wuss);
  rc = bmfontcache_acquire(cache, face->path, &font);
  if (rc != result_OK)
  {
    bmfontfamily_destroy(family);
    return rc;
  }

  bold = NULL;
  face = bmfontfamily_find(family, bmfontfamily_WEIGHT_BOLD,
                           bmfontfamily_SLANT_UPRIGHT);
  if (face != NULL)
    rc = bmfontcache_acquire(cache, face->path, &bold);
  if (rc != result_OK)
  {
    bmfontfamily_destroy(family);
    bmfontcache_release(cache, font);
    return rc;
  }

  italic = NULL;
  face   = bmfontfamily_find(family, bmfontfamily_WEIGHT_REGULAR,
                             bmfontfamily_SLANT_ITALIC);
  if (face != NULL)
    rc = bmfontcache_acquire(cache, face->path, &italic);
  if (rc != result_OK)
  {
    bmfontfamily_destroy(family);
    if (bold != NULL)
      bmfontcache_release(cache, bold);
    bmfontcache_release(cache, font);
    return rc;
  }

  bold_italic = NULL;
  face        = bmfontfamily_find(family, bmfontfamily_WEIGHT_BOLD,
                                  bmfontfamily_SLANT_ITALIC);
  if (face != NULL)
    rc = bmfontcache_acquire(cache, face->path, &bold_italic);
  bmfontfamily_destroy(family);
  if (rc != result_OK)
  {
    if (italic != NULL)
      bmfontcache_release(cache, italic);
    if (bold != NULL)
      bmfontcache_release(cache, bold);
    bmfontcache_release(cache, font);
    return rc;
  }

  reading_release_fonts(task);
  task->md.font        = font;
  task->md.bold        = bold;
  task->md.italic      = italic;
  task->md.bold_italic = bold_italic;
  strcpy(task->family, name);
  return result_OK;
}

/* switch the paragraph to the family the user picked, which then stays when
 * the system font changes */
static void reading_pick_family(reading_task_t *task, const char *name)
{
  if (reading_load_family(task, name) != result_OK)
    return; /* leave the current font in place */

  task->font_picked = true;
  wuss_window_invalidate_visible(task->base.window);
}

/* read the whole of path into a freshly malloc'd NUL-terminated buffer,
 * less any trailing newlines; caller frees *out_text */
static result_t reading__load_file(const char *path,
                                   char      **out_text,
                                   int        *out_len)
{
  result_t rc;
  FILE    *f;
  long     len;
  char    *text;

  *out_text = NULL;
  *out_len  = 0;

  f = fopen(path, "rb");
  if (f == NULL)
    return result_FILE_NOT_FOUND;

  rc = result_FILE_NOT_FOUND;
  if (fseek(f, 0, SEEK_END) != 0)
    goto exit;

  len = ftell(f);
  if (len < 0 || fseek(f, 0, SEEK_SET) != 0)
    goto exit;

  rc   = result_OOM;
  text = malloc((size_t) len + 1);
  if (text == NULL)
    goto exit;

  if (fread(text, 1, (size_t) len, f) != (size_t) len)
  {
    free(text);
    rc = result_FILE_NOT_FOUND;
    goto exit;
  }

  /* a NUL byte means binary data, not text */
  if (memchr(text, '\0', (size_t) len) != NULL)
  {
    free(text);
    rc = result_BAD_ARG;
    goto exit;
  }

  while (len > 0 && text[len - 1] == '\n')
    len--;
  text[len] = '\0';

  *out_text = text;
  *out_len  = (int) len;
  rc        = result_OK;

exit:
  fclose(f);
  return rc;
}

/* load the file at path into task->md, parsed as Markdown if markdown is
 * set; on failure the previous text stays shown */
static result_t reading__load_text(reading_task_t *task,
                                   const char     *path,
                                   bool            markdown)
{
  result_t rc;
  char    *raw;
  int      rawlen;

  rc = reading__load_file(path, &raw, &rawlen);
  if (rc != result_OK)
    return rc;

  rc = mdtext_set(&task->md, raw, rawlen, markdown);
  free(raw);
  return rc;
}

/* show the file at path (e.g. dropped from the Filer): parsed as Markdown if
 * named ".md", else shown as plain text. Binary files are refused. */
static result_t reading_show(reading_task_t *task, const char *path)
{
  result_t    rc;
  const char *leaf;
  char        name[64];
  char        message[128];
  char        glyph[TASKAPP_GLYPH_NAME_MAX];
  bool        markdown;

  leaf = path_leaf(path);
  /* ponytail: on RISC OS every leaf matches ".md", so any file is parsed as
   * Markdown -- check the filetype if that matters */
  markdown = path_leaf_strip_ext(leaf, ".md", name, sizeof(name));

  rc = reading__load_text(task, path, markdown);
  if (rc != result_OK)
  {
    logf_warning("reading: cannot load \"%s\" (rc=0x%X)", path, rc);

    if (rc == result_BAD_ARG)
      snprintf(message, sizeof(message), "%s is not a text file", leaf);
    else
      snprintf(message, sizeof(message), "Cannot read %s", leaf);
    taskapp_glyph_name("Reading", glyph);
    (void) wuss_error_report(task->base.wuss, glyph, "Reading", message,
                             wuss_ERROR_KIND_ERROR, wuss_ERROR_BUTTONS_OK,
                             NULL, NULL);

    return rc;
  }

  snprintf(task->path, sizeof(task->path), "%s", path);
  task_set_doc_title(task->base.window, leaf, "Reading", 0, 0);
  wuss_window_invalidate_visible(task->base.window);
  return result_OK;
}

/* a file dropped on the app icon opened a fresh instance: if the file will
 * not load, close that instance rather than leave an empty window */
static result_t reading_drop(reading_task_t *task, const char *path)
{
  result_t rc;

  rc = reading_show(task, path);
  if (rc != result_OK)
    wuss_task_destroy(task->base.delegate); /* its QUIT frees task */

  return rc;
}

/* switch to the system font's family ("Family Style"), if it loads; else to
 * the system font itself. This leaves the shared font menu alone: a relayout
 * can come from a pick in that menu, still open. */
static void reading_default_font(reading_task_t *task)
{
  const char *sysname;
  char        family[sizeof(task->family)];
  const char *style;

  task->font_picked = false;

  sysname = wuss_get_font_name_n(task->base.wuss, wuss_FONT_SLOT_REGULAR);
  if (sysname != NULL &&
      bmfontfamily_split_label(sysname, family, sizeof(family), &style) ==
      result_OK &&
      reading_load_family(task, family) == result_OK)
    return;

  reading_release_fonts(task);
  task->md.font        = wuss_get_font(task->base.wuss);
  task->md.bold        = wuss_get_font_n(task->base.wuss, wuss_FONT_SLOT_BOLD);
  task->md.italic      = wuss_get_font_n(task->base.wuss,
                                         wuss_FONT_SLOT_ITALIC);
  task->md.bold_italic = wuss_get_font_n(task->base.wuss,
                                         wuss_FONT_SLOT_BOLD_ITALIC);
  task->family[0]      = '\0';
}

/* Reset: every setting back to how a window opens, the font included */
static void reading_reset(reading_task_t *task)
{
  reading_default_font(task);
  textstyle_reset(&task->style);
  textstyle_ticks(&task->style, task->base.menu_handle);
  textstyle_apply(&task->style, &task->md);
  wuss_window_invalidate_visible(task->base.window);
}

static result_t reading_open_menu(reading_task_t *task)
{
  return wuss_menu_open_at_pointer(task->base.delegate, &task->top_menu,
                                   &task->base.menu_handle);
}

/* wuss_EVENT_PRE_SUBMENU_OPEN, from the Font row or a Colours row: the only
 * rows flagged wuss_MENU_ITEM_PRE_OPEN */
static result_t reading_pre_submenu_open(reading_task_t     *task,
                                         const wuss_event_t *event)
{
  result_t           rc;
  const wuss_menu_t *fontmenu;

  if (textstyle_pre_submenu_open(&task->style, event, &rc))
    return rc;

  /* the shared font menu may have been rebuilt (at a new address) by
   * another task since top_items[READING_MENU_FONT].submenu was cached in
   * reading_init -- re-fetch instead of handing the spawner a stale
   * pointer, and before ticking, as a rebuild would drop the tick */
  fontmenu = reading_fontmenu(task);
  if (fontmenu == NULL)
    return result_OOM;
  wuss_fontmenu_set_ticked(task->base.wuss, reading_font_row(task, fontmenu));
  return wuss_menu_open_submenu_now(event->data.pre_submenu_open.handle,
                                    event->data.pre_submenu_open.index,
                                    fontmenu);
}

/* ----------------------------------------------------------------------- */

/* create an empty Reading window; it shows text once a file is dropped on it.
 * the font picker loads bmfonts from
 * wuss_get_resources(wuss)/resources/bmfonts/<family>/<style>.png */
static result_t reading_init(reading_task_t *task)
{
  result_t           rc;
  wuss_t            *wuss;
  const wuss_menu_t *menu;
  size2d_t           sz;

  wuss = task->base.wuss;

  task->md.leading = LEADING;

  /* Background offers None: blend onto the window backdrop, the default */
  rc = textstyle_init(&task->style, wuss, 1);
  if (rc != result_OK)
    return rc;
  textstyle_apply(&task->style, &task->md);

  /* the shared picker: every font family under resources/bmfonts, sorted,
   * less any SYSTEM-class font (e.g. the one wuss draws menu ticks/arrows
   * from) */
  menu = reading_fontmenu(task);
  if (menu == NULL)
    return result_OOM;

  reading_default_font(task);

  /* "Font" borrows the fontmenu's own live wuss_menu_t, so ticks and
   * wuss_fontmenu_selected keep working */
  WUSS_MENU_ITEM_MENU(task->top_items, READING_MENU_FONT, "Font",
                      wuss_MENU_ITEM_PRE_OPEN, menu);
  WUSS_MENU_ITEM_MENU(task->top_items, READING_MENU_SPACING, "Spacing",
                      wuss_MENU_ITEM_NONE, &task->style.spacing_menu);
  WUSS_MENU_ITEM_MENU(task->top_items, READING_MENU_ALIGN, "Alignment",
                      wuss_MENU_ITEM_NONE, &task->style.align_menu);
  WUSS_MENU_ITEM_MENU(task->top_items, READING_MENU_COLOURS, "Colours",
                      wuss_MENU_ITEM_NONE, &task->style.colours_menu);
  WUSS_MENU_ITEM(task->top_items, READING_MENU_RESET, "Reset",
                 wuss_MENU_ITEM_DASHED);

  WUSS_MENU_TITLE(task->top_menu, "Reading", task->top_items,
                 NELEMS(task->top_items));

  sz = SIZE2D(220, 220);
  return wuss_window_create_at(task->base.delegate,
                               &task_place,
                               sz,
                               "Reading",
                               (wuss_WINDOW_DEFAULT & ~wuss_WINDOW_HSCROLL) | wuss_WINDOW_NO_RESIZE_BLIT, /* paragraph reflows across the whole window, so a resize must redraw all of it, not just the newly (un)covered edge */
                               wuss_BACKDROP_COLOUR(wuss_COLOUR_WINDOW),
                               SIZE2D(sz.w, 220 * 4),
                               SIZE2D(0, 0),
                               &task->base.window);
}

static const unsigned short reading_opens[] =
{
  filetype_RISCOS_TEXT, filetype_RISCOS_MARKDOWN, 0
};

static wuss_window_fn_t reading_handle;

const taskapp_desc_t reading_desc =
{
  .name          = "Reading",
  .purpose       = "Read Markdown and text files",
  .data_load     = (taskapp_data_load_fn_t) reading_drop,
  .drop_only     = true,
  .opens         = reading_opens,
  .instance_size = sizeof(reading_task_t),
  .init          = (taskapp_init_fn_t) reading_init,
  .handle        = reading_handle
};

result_t reading_app_create(wuss_t *wuss)
{
  return taskapp_install(wuss, &reading_desc);
}

static result_t reading__spawn_show(wuss_t *wuss, void *param, void **out)
{
  result_t rc;
  void    *task;

  rc = taskapp_instance_create(wuss, &reading_desc, &task);
  if (rc != result_OK)
    return rc;

  *out = task;
  return reading_drop(task, (const char *) param);
}

result_t reading_open_file(wuss_t *wuss, const char *path)
{
  void *task;
  char  copy[512];

  /* reading_init calls pathf, so path may be pathf's shared buffer */
  snprintf(copy, sizeof(copy), "%s", path);

  return taskapp_spawn(wuss, &reading_desc, reading__spawn_show, copy,
                       &task);
}

static result_t reading_redraw(const wuss_event_t *event, void *task_data)
{
  result_t        rc;
  reading_task_t *tcx;
  const box_t    *bounds;
  colour_t        fg, bg;
  point_t         origin;

  tcx = task_data;
  if (tcx->md.text == NULL)
    return result_OK; /* nothing dropped yet; the backdrop shows */

  bounds = event->data.redraw.bounds;
  textstyle_colours(&tcx->style, &fg, &bg);

  rc = mdtext_layout(&tcx->md, bounds->x1 - bounds->x0 - 2 * READING_INSET);
  if (rc != result_OK)
    return rc;

  origin.x = bounds->x0 - event->data.redraw.scroll.x + READING_INSET;
  origin.y = bounds->y0 - event->data.redraw.scroll.y + READING_INSET;
  mdtext_draw(&tcx->md, event->data.redraw.scr, origin, fg, bg);

  return result_OK;
}

/* Size the scrollable document to the laid-out text. Done from idle rather
 * than from redraw: set_doc repaints the scrollbar and invalidates the
 * content, which a redraw in progress would lose. Only done when the line
 * count changes. */
static result_t reading_idle(void *task_data)
{
  result_t        rc;
  reading_task_t *tcx;
  box_t           bounds;
  size2d_t        doc;

  tcx = task_data;

  /* the proginfo dialogue is a second window on this same (autoclose)
   * delegate, so the main window may already be gone */
  if (tcx->base.window == NULL || tcx->md.text == NULL)
    return result_OK;

  wuss_window_get_content_bounds(tcx->base.window, &bounds);
  rc = mdtext_layout(&tcx->md, bounds.x1 - bounds.x0 - 2 * READING_INSET);
  if (rc != result_OK)
    return rc;

  /* a window cannot be dragged wider than its document, so make the
   * document as wide as the screen allows; the text reflows to fit */
  wuss_window_get_max_content(tcx->base.window, &doc);
  doc.h = mdtext_nlines(&tcx->md) * mdtext_line_height(&tcx->md) +
          2 * READING_INSET;

  if (doc.h == tcx->doc_h)
    return result_OK;
  tcx->doc_h = doc.h;

  return wuss_window_set_doc(tcx->base.window, doc);
}

/* A DataLoad on the reading window: show the file it names. */
static result_t reading_message(reading_task_t     *tcx,
                                wuss_window_t      *window,
                                const wuss_event_t *event)
{
  if (tcx->base.window == NULL || window != tcx->base.window)
    return result_OK;

  return taskapp_window_data_load(tcx->base.wuss, tcx->base.delegate, tcx,
                                  (taskapp_data_load_fn_t) reading_show,
                                  event->data.message);
}

static result_t reading_handle(wuss_window_t      *window,
                               const wuss_event_t *event,
                               void               *task_data)
{
  reading_task_t *tcx;

  tcx = task_data;

  switch (event->kind)
  {
  case wuss_EVENT_REDRAW:
    return reading_redraw(event, task_data);

  case wuss_EVENT_MOUSE:
    if (event->data.mouse.action == wuss_MOUSE_DOWN &&
        (event->data.mouse.button & wuss_BUTTON_MENU))
      return reading_open_menu(tcx);
    return result_OK;

  case wuss_EVENT_MENU_SELECT:
    {
      const wuss_menu_t *menu;
      const char        *name;

      menu = event->data.menu_select.menu;
      name = wuss_fontmenu_selected(tcx->base.wuss, event);
      if (name != NULL)
      {
        reading_pick_family(tcx, name);

        /* ADJUST keeps the chain open, so retick the still-open font level
         * in place (a no-op once a SELECT pick has closed it). Use the
         * event's own menu, not a fresh reading_fontmenu(): that can rebuild
         * the shared menu under the open chain. */
        wuss_menu_tick_exclusive_live(tcx->base.menu_handle, menu,
                                      reading_font_row(tcx, menu));
        return result_OK;
      }
      if (menu == &tcx->top_menu &&
          event->data.menu_select.index == READING_MENU_RESET)
      {
        reading_reset(tcx);
        return result_OK;
      }
      if (textstyle_select(&tcx->style, tcx->base.menu_handle, event))
      {
        textstyle_apply(&tcx->style, &tcx->md);
        wuss_window_invalidate_visible(tcx->base.window);
      }
    }
    return result_OK;

  case wuss_EVENT_MESSAGE:
    return reading_message(tcx, window, event);

  case wuss_EVENT_PRE_SUBMENU_OPEN:
    return reading_pre_submenu_open(tcx, event);

  case wuss_EVENT_CLOSE_ADJUST:
    if (window != tcx->base.window)
      return result_OK;
    return task_close_adjust(tcx->base.wuss, tcx->base.delegate, window,
                             tcx->path, event);

  case wuss_EVENT_QUIT:
    reading_release_fonts(tcx);
    mdtext_free(&tcx->md);
    return result_OK;

  case wuss_EVENT_IDLE:
    return reading_idle(task_data);

  case wuss_EVENT_RELAYOUT:
    /* follow the system font until the user picks one: the old one may have
     * been released */
    if (window == tcx->base.window && !tcx->font_picked)
    {
      reading_default_font(tcx);
      wuss_window_invalidate_visible(window);
    }
    return result_OK;

  case wuss_EVENT_KEY:
    return result_WUSS_KEY_UNCLAIMED;

  default:
    return result_OK;
  }
}

#endif /* WUSS_APP */
