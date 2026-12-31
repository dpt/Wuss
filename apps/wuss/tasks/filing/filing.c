/* wuss/tasks/filing/filing.c -- directory display / drag-save target task */

#if defined(WUSS_APP) && defined(WUSS_ICONBAR)

#include <errno.h>
#include <limits.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#if defined(_WIN32) && !defined(PATH_MAX)
#define PATH_MAX _MAX_PATH /* MSVC's name for it */
#endif

#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#endif

#ifdef FORTIFY
#include "fortify/fortify.h"
#endif

#include "base/debug.h"
#include "base/utils.h"
#include "geom/box.h"
#include "geom/stack.h"
#include "io/dirscan.h"
#include "io/fileops.h"
#include "io/path.h"
#include "text/numfmt.h"
#include "wuss/component/dialogue.h"
#include "wuss/component/error.h"
#include "wuss/component/proginfo.h"
#include "wuss/icon-spec.h"
#include "wuss/icon.h"
#include "wuss/menu.h"
#include "wuss/message.h"

#include "filing.h"
#include "../common/common.h"

#define FILING_LABEL_CHARS 12
#define FILING_COLUMNS     4  /* initial window width, in cells */
#define FILING_MAX_ROWS    4  /* initial window height cap, in cells */
#define FILING_PROMPT_LEN  64 /* name box capacity, in characters */
#define FILING_PROMPT_SHOW 24 /* name box width, in average characters */

/* name box icons, in creation order */
enum
{
  FILING_PROMPT_FIELD,
  FILING_PROMPT_CANCEL,
  FILING_PROMPT_OK,
  FILING_PROMPT__LIMIT
};

/* name box layout items, sized from the font in filing_prompt_solve. See
 * docs/core/wuss-layout.md */
enum
{
  FILING_ST_ROOT,
  FILING_ST_FIELD_ROW,
  FILING_ST_FIELD,
  FILING_ST_BUTTONS,
  FILING_ST_SPACER,
  FILING_ST_CANCEL,
  FILING_ST_OK,
  FILING_ST__LIMIT
};

static const stack_item_t g_filing_stack[FILING_ST__LIMIT] =
{
  [FILING_ST_ROOT]      = { .kind = stack_KIND_VBOX, .parent = -1,
                            .gap = wuss_STD_GAP, .pad = wuss_STD_INSETS },

  [FILING_ST_FIELD_ROW] = STACK_HBOX(FILING_ST_ROOT, 0, wuss_STD_GAP, stack_ALIGN_START),
  [FILING_ST_FIELD]     = STACK_LEAF(FILING_ST_FIELD_ROW, 0, 0, stack_ALIGN_CENTRE),

  [FILING_ST_BUTTONS]   = STACK_HBOX(FILING_ST_ROOT, 0, wuss_STD_GAP, stack_ALIGN_END),
  [FILING_ST_SPACER]    = STACK_SPACER(FILING_ST_BUTTONS, 1), /* push the buttons right */
  [FILING_ST_CANCEL]    = STACK_LEAF(FILING_ST_BUTTONS, 0, 0, stack_ALIGN_CENTRE),
  [FILING_ST_OK]        = STACK_LEAF(FILING_ST_BUTTONS, 0, 0, stack_ALIGN_CENTRE),
};

/* the stack item laying out each name box icon */
static const int g_filing_prompt_item[FILING_PROMPT__LIMIT] =
{
  [FILING_PROMPT_FIELD]  = FILING_ST_FIELD,
  [FILING_PROMPT_CANCEL] = FILING_ST_CANCEL,
  [FILING_PROMPT_OK]     = FILING_ST_OK
};

/* the fileops access bit each Access row toggles */
static const unsigned int g_filing_access_bit[FILING_ACCESS__LIMIT] =
{
  [FILING_ACCESS_LOCKED]       = fileops_LOCKED,
  [FILING_ACCESS_OWNER_READ]   = fileops_OWNER_READ,
  [FILING_ACCESS_OWNER_WRITE]  = fileops_OWNER_WRITE,
  [FILING_ACCESS_PUBLIC_READ]  = fileops_PUBLIC_READ,
  [FILING_ACCESS_PUBLIC_WRITE] = fileops_PUBLIC_WRITE
};

static struct
{
  char             root[DPTLIB_MAXPATH];
  filing_run_fn_t  run;
  filing_editors_fn_t   editors;
  filing_open_with_fn_t open_with;
  filing_drop_shape_fn_t drop_shape;

  /* the task installed by filing_app_create, so installing it again (e.g.
   * from both the startup list and AppsFiler) does not add a second icon */
  filing_task_t   *filing;
}
g;

void filing_set_run_fn(filing_run_fn_t fn)
{
  g.run = fn;
}

void filing_set_open_with_fns(filing_editors_fn_t   editors,
                              filing_open_with_fn_t open)
{
  g.editors   = editors;
  g.open_with = open;
}

void filing_set_drop_shape_fn(filing_drop_shape_fn_t fn)
{
  g.drop_shape = fn;
}

int filing_editors_common(const filetype_t *types,
                          int               ntypes,
                          const char      **names,
                          int              *nspecific,
                          int              *ndefault)
{
  const char *dflt;
  int         n;
  int         t;
  const char *got[FILING_OPEN_WITH_MAX];
  int         gotspecific;
  const char *gotdflt;
  int         ngot;
  int         nspec;
  int         keep;
  int         i;
  int         j;

  *nspecific = 0;
  *ndefault  = 0;
  if (ntypes == 0 || g.editors == NULL)
    return 0;

  n = g.editors(types[0], names, FILING_OPEN_WITH_MAX, nspecific, &dflt);

  /* keep only the names every other type lists too, in the same order */
  for (t = 1; t < ntypes; t++)
  {
    ngot = g.editors(types[t], got, FILING_OPEN_WITH_MAX, &gotspecific,
                     &gotdflt);
    if (dflt != NULL && (gotdflt == NULL || strcmp(dflt, gotdflt) != 0))
      dflt = NULL;
    nspec      = *nspecific;
    *nspecific = 0;
    keep       = 0;
    for (i = 0; i < n; i++)
    {
      for (j = 0; j < ngot; j++)
        if (strcmp(names[i], got[j]) == 0)
          break;
      if (j == ngot)
        continue;

      if (i < nspec)
        (*nspecific)++;
      names[keep++] = names[i];
    }
    n = keep;
  }

  /* move the default to the front; the rows ahead of it shift down */
  if (dflt != NULL)
    for (i = 0; i < n; i++)
      if (strcmp(names[i], dflt) == 0)
      {
        for (j = i; j > 0; j--)
          names[j] = names[j - 1];
        names[0]  = dflt;
        *ndefault = 1;
        break;
      }

  return n;
}

int filing_open_with_add_type(filetype_t *types,
                              int        *ntypes,
                              filetype_t  type)
{
  int i;

  for (i = 0; i < *ntypes; i++)
    if (types[i].riscos == type.riscos)
      return 1;

  if (*ntypes == FILING_OPEN_WITH_TYPES)
    return 0;

  types[(*ntypes)++] = type;

  return 1;
}

int filing_open_with_fill(const filetype_t *types,
                          int               ntypes,
                          wuss_menu_item_t *items,
                          wuss_menu_t      *menu)
{
  const char *names[FILING_OPEN_WITH_MAX];
  int         nspecific;
  int         ndefault;
  int         n;
  int         i;

  n = filing_editors_common(types, ntypes, names, &nspecific, &ndefault);
  for (i = 0; i < n; i++)
    WUSS_MENU_ITEM(items, i, names[i],
                   i > 0 && (i == ndefault || i == nspecific)
                   ? wuss_MENU_ITEM_DASHED : wuss_MENU_ITEM_NONE);
  menu->nitems = n;

  return n;
}

void filing_set_root(const char *root)
{
  if (root == NULL)
  {
    g.root[0] = '\0';
    return;
  }

  snprintf(g.root, sizeof(g.root), "%s", root);
}

static const char *filing_default_root(void)
{
#ifdef __EMSCRIPTEN__
  return "/";
#elif defined(__riscos)
  return "@"; /* the current directory */
#else
  return ".";
#endif
}

const char *filing_root(void)
{
  return g.root[0] != '\0' ? g.root : filing_default_root();
}

/* report a failure, or with title set a result for information,
 * printf-style */
static void filing_report(filing_task_t *task,
                          const char    *title,
                          const char    *fmt,
                          ...)
{
  va_list args;
  char    message[256];

  va_start(args, fmt);
  vsnprintf(message, sizeof(message), fmt, args);
  va_end(args);

  (void) wuss_error_report(task->wuss, "file_dir",
                           title != NULL ? title : "Filing", message,
                           title != NULL ? wuss_ERROR_KIND_INFO
                                         : wuss_ERROR_KIND_ERROR,
                           wuss_ERROR_BUTTONS_OK, NULL, NULL);
}

/* why the last file operation failed: errno's text, if it set one */
static const char *filing_why(result_t rc)
{
  if (errno != 0)
    return strerror(errno);

  return wuss_result_string(rc);
}

/* ----------------------------------------------------------------------- */

static filing_window_t *filing_find_window(filing_task_t *task,
                                           const char    *path)
{
  int i;

  for (i = 0; i < task->nwindows; i++)
    if (task->windows[i].window != NULL &&
        strcmp(task->windows[i].path, path) == 0)
      return &task->windows[i];

  return NULL;
}

static filing_window_t *filing_find_by_window(filing_task_t       *task,
                                              const wuss_window_t *window)
{
  int i;

  for (i = 0; i < task->nwindows; i++)
    if (window != NULL && task->windows[i].window == window)
      return &task->windows[i];

  return NULL;
}

/* "." or "a/../b" as a full path, in canon (capacity DPTLIB_MAXPATH). Returns
 * path itself if it cannot be resolved or the full path does not fit. */
static const char *filing_canonicalise(const char *path, char *canon)
{
#ifdef __riscos
  NOT_USED(canon);

  return path;
#else
  char  full[PATH_MAX]; /* realpath needs this much, however short the path */
#ifdef _WIN32
  char *p;

  if (_fullpath(full, path, sizeof(full)) == NULL)
    return path;

  /* path_join uses '/', so paths compare only if these do too */
  for (p = full; *p != '\0'; p++)
    if (*p == '\\')
      *p = '/';
#else
  if (realpath(path, full) == NULL)
    return path;
#endif

  if (strlen(full) >= DPTLIB_MAXPATH)
    return path;

  strcpy(canon, full);

  return canon;
#endif
}

/* the open window on the root, or NULL. Canonicalised as filing_open_path
 * does, so "." finds the window titled with its full path. */
static filing_window_t *filing_find_root(filing_task_t *task)
{
  char canon[DPTLIB_MAXPATH];

  return filing_find_window(task, filing_canonicalise(filing_root(), canon));
}

/* The directory a drop on window, or on the icon bar icon "icon" (or NULL),
 * goes into: the window's own, or the root for task's icon. NULL if neither
 * is task's. canon (capacity DPTLIB_MAXPATH) may hold the result. */
static const char *filing_drop_dir(filing_task_t             *task,
                                   const wuss_window_t       *window,
                                   const wuss_iconbar_icon_t *icon,
                                   char                      *canon)
{
  const filing_window_t *fw;

  if (icon != NULL && icon == task->iconbar_icon)
    return filing_canonicalise(filing_root(), canon);

  fw = filing_find_by_window(task, window);

  return fw != NULL ? fw->path : NULL;
}

int filing_takes_drop(const wuss_window_t *window)
{
  char canon[DPTLIB_MAXPATH];

  return g.filing != NULL &&
         filing_drop_dir(g.filing, window,
                         wuss_get_pointer_iconbar_icon(g.filing->wuss),
                         canon) != NULL;
}

/* list fw's directory afresh. On failure the old listing stays; only Refresh
 * reports that, as the other callers have just changed the directory. */
static result_t filing_rescan(filing_window_t *fw)
{
  result_t   rc;
  dirlist_t *fresh;

  rc = dirlist_scan(NULL, fw->path, &fresh);
  if (rc != result_OK)
    return rc;

  dirlist_sort(fresh, fw->sort);
  dirlist_destroy(fw->listing);
  fw->listing = fresh;

  return wuss_gridview_set_count(fw->gridview, dirlist_count(fresh));
}

/* whether a window is open on the directory leaf within dir. Matched by
 * parent and leaf rather than by joining them, as joining onto "/" gives
 * "//leaf". */
static int filing_is_open(const filing_task_t *task,
                          const char          *dir,
                          const char          *leaf)
{
  char parent[DPTLIB_MAXPATH];
  int  i;

  for (i = 0; i < task->nwindows; i++)
    if (task->windows[i].window != NULL &&
        strcmp(path_leaf(task->windows[i].path), leaf) == 0 &&
        path_parent(task->windows[i].path, parent, sizeof(parent)) &&
        strcmp(parent, dir) == 0)
      return 1;

  return 0;
}

/* a window on path opened or closed: redraw its parent's window, if open, so
 * the directory's glyph there shows it */
static void filing_invalidate_parent(filing_task_t *task, const char *path)
{
  char             parent[DPTLIB_MAXPATH];
  filing_window_t *fw;

  if (!path_parent(path, parent, sizeof(parent)))
    return;

  fw = filing_find_window(task, parent);
  if (fw != NULL)
    wuss_window_invalidate_visible(fw->window);
}

/* wuss_gridview_item_fn_t's opaque is fw (set at wuss_gridview_create); the
 * owning task (for its shared glyphs) is reached via fw->owner. */

static const bitmap_t *filing_glyph_for(const filing_window_t *fw,
                                        const dirlist_entry_t *entry)
{
  filing_task_t *task;

  task = fw->owner;

  if (entry->is_dir && task->glyph_directory_open != NULL &&
      filing_is_open(task, fw->path, entry->leaf))
    return task->glyph_directory_open;

  if (entry->is_dir)
    return task->glyph_directory;

  return task_file_glyph(task->delegate, entry->type.riscos);
}

/* fills fw's info strings for entry: size, type and date */
static void filing_info(filing_window_t       *fw,
                        const dirlist_entry_t *entry,
                        wuss_gridview_item_t  *out)
{
  static const char units[] = "KMG";

  long long size;
  int       u;
  char      num[numfmt_GROUPED_MAX];
  struct tm *tm;

  if (!entry->is_dir)
  {
    size = entry->size;
    if (size < 1024)
    {
      snprintf(fw->size_text, sizeof(fw->size_text), "%lld bytes", size);
    }
    else
    {
      /* rounded, as the RISC OS Filer: 1536 bytes shows as 2 Kbytes */
      for (u = 0; u < 2 && size >= 1024 * 1024; u++)
        size /= 1024;
      snprintf(fw->size_text, sizeof(fw->size_text), "%s %cbytes",
               numfmt_grouped((unsigned long long) (size + 512) / 1024, num),
               units[u]);
    }
    out->info[0] = fw->size_text;
  }

  if (entry->is_dir)
  {
    out->info[1] = "Directory";
  }
  else if (entry->type.name != NULL && entry->type.name[0] != '\0')
  {
    out->info[1] = entry->type.name;
  }
  else
  {
    snprintf(fw->type_text, sizeof(fw->type_text), "&%03X",
             entry->type.riscos & 0xFFFu);
    out->info[1] = fw->type_text;
  }

  tm = entry->mtime != 0 ? localtime(&entry->mtime) : NULL;
  if (tm != NULL && strftime(fw->date_text, sizeof(fw->date_text),
                             "%H:%M:%S %d-%b-%Y", tm) != 0)
    out->info[2] = fw->date_text;
}

static void filing_item(wuss_gridview_t      *gridview,
                        int                   index,
                        wuss_gridview_item_t *out,
                        void                 *opaque)
{
  filing_window_t       *fw;
  const dirlist_entry_t *entry;

  NOT_USED(gridview);

  fw    = opaque;
  entry = dirlist_get(fw->listing, index);
  if (entry == NULL)
    return; /* the gadget cleared out */

  out->label = entry->leaf;
  out->glyph = filing_glyph_for(fw, entry);
  if (fw->gridview != NULL &&
      wuss_gridview_get_mode(fw->gridview) == wuss_GRIDVIEW_FULL)
    filing_info(fw, entry, out);
}

static result_t filing_open_path(filing_task_t       *task,
                                 const char          *path,
                                 const wuss_window_t *parent,
                                 int                  over);

static void filing_label_hide(filing_task_t *task, int hidden)
{
  wuss_menu_item_t *item;

  task->hidden = hidden;

  item       = &task->ib_menu_items[FILING_IB_MENU_HIDE];
  item->text = hidden ? "Show" : "Hide";
  wuss_menu_set_item_text_live(task->menu_handle, &task->ib_menu,
                               FILING_IB_MENU_HIDE, item->text);
}

/* whether the windows are hidden, resynchronising the flag and the menu row
 * with the window manager: the hide keys hide a task without telling us */
static int filing_hidden(filing_task_t *task)
{
  int hidden;

  hidden = wuss_task_is_hidden(task->delegate) != 0;
  if (hidden != task->hidden)
    filing_label_hide(task, hidden);

  return task->hidden;
}

/* hide or show every window, relabelling the icon bar menu's row to match */
static result_t filing_set_hidden(filing_task_t *task, int hidden)
{
  filing_label_hide(task, hidden);

  return wuss_task_set_hidden(task->delegate, hidden);
}

/* Broadcast a recorded DataOpen for the file at path, of the given type, for
 * a running app to claim. The send's reference goes in *my_ref if my_ref is
 * non-NULL. */
static void filing_send_open(filing_task_t *task,
                             const char    *path,
                             filetype_t     type,
                             unsigned int  *my_ref)
{
  wuss_data_open_t open;

  open.filetype = type;
  snprintf(open.path, sizeof(open.path), "%s", path);

  (void) wuss_send_recorded(task->delegate, NULL,
                            wuss_MESSAGE_DATA_OPEN, &open, sizeof(open), 0,
                            my_ref);
}

/* A DataOpen that no running app claimed: start the app for its type and
 * send it once more, or, if there is none or the second send bounced too,
 * report that nothing opens the file. */
static void filing_open_bounced(filing_task_t        *task,
                                const wuss_message_t *msg)
{
  const wuss_data_open_t *open;
  char                    message[64];

  if (msg->action != wuss_MESSAGE_DATA_OPEN)
    return;

  open = (const wuss_data_open_t *) msg->data;

  if (msg->my_ref != task->open_retry && g.run != NULL &&
      g.run(open->filetype) == result_OK)
  {
    filing_send_open(task, open->path, open->filetype, &task->open_retry);
    return;
  }

  task->open_retry = 0;

  snprintf(message, sizeof(message),
           "No application to open files of type &%03X",
           open->filetype.riscos);
  (void) wuss_error_report(task->wuss, "file_dir", "Filing", message,
                           wuss_ERROR_KIND_ERROR, wuss_ERROR_BUTTONS_OK,
                           NULL, NULL);
}

static result_t filing_activate(wuss_gridview_t *gridview,
                                int              index,
                                wuss_button_t    button,
                                void            *opaque)
{
  result_t               rc;
  filing_window_t       *fw;
  const dirlist_entry_t *entry;
  char                   child[DPTLIB_MAXPATH];
  char                   canon[DPTLIB_MAXPATH];
  filing_window_t       *open;

  NOT_USED(gridview);

  fw    = opaque;
  entry = dirlist_get(fw->listing, index);
  if (entry == NULL)
    return result_OK;

  if (!path_join(fw->path, entry->leaf, child, sizeof(child)))
    return result_OK;

  /* a Shift double-click on a directory open in a viewer closes that viewer
   * and leaves this one */
  if (entry->is_dir &&
      (wuss_get_modifiers(fw->owner->wuss) & wuss_KEY_MOD_SHIFT) != 0)
  {
    open = filing_find_window(fw->owner, filing_canonicalise(child, canon));
    if (open != NULL)
    {
      (void) wuss_window_try_close(open->window);
      return result_OK;
    }
  }

  /* as RISC OS: a double ADJUST opens the child in this viewer's place and
   * closes this one. That frees fw's slot and destroys gridview; neither is
   * used after. A file is opened by whichever app claims its DataOpen, which
   * is queued, so closing this viewer straight after does not affect it. */
  rc = result_OK;
  if (entry->is_dir)
    rc = filing_open_path(fw->owner, child, fw->window,
                          button & wuss_BUTTON_ADJUST);
  else
    filing_send_open(fw->owner, child, entry->type, NULL);

  if (rc == result_OK && (button & wuss_BUTTON_ADJUST))
    (void) wuss_window_try_close(fw->window);

  return rc;
}

/* ----------------------------------------------------------------------- */

/* wuss_gridview_drag_fn_t: an item pressed and moved past the drag threshold
 * starts a core drag, and its path is remembered for filing_drop. */
static int filing_drag(wuss_gridview_t *gridview, int index, void *opaque)
{
  filing_window_t       *fw;
  const dirlist_entry_t *entry;

  NOT_USED(gridview);

  fw    = opaque;
  entry = dirlist_get(fw->listing, index);
  if (entry == NULL)
    return 0;

  if (!path_join(fw->path, entry->leaf, fw->owner->drag_path,
                 sizeof(fw->owner->drag_path)))
  {
    fw->owner->drag_path[0] = '\0';
    return 0;
  }

  fw->owner->drag_from   = fw->window;
  fw->owner->drag_type   = entry->type;
  fw->owner->drag_is_dir = entry->is_dir;

  return 1;
}

/* the pointer for a copy of the item at path into the directory dir */
static wuss_pointer_shape_t filing_copy_shape(const char *dir,
                                              const char *path)
{
  const char *leaf;
  size_t      len;
  char        dst[DPTLIB_MAXPATH];

  /* a directory cannot go inside itself */
  leaf = path_leaf(path);
  len  = strlen(path);
  if (strncmp(dir, path, len) == 0 &&
      (dir[len] == '\0' || (leaf > path && dir[len] == leaf[-1])))
    return wuss_POINTER_SHAPE_NO_ENTRY;

  /* already there */
  if (path_join(dir, leaf, dst, sizeof(dst)) && strcmp(path, dst) == 0)
    return wuss_POINTER_SHAPE_NO_ENTRY;

  return wuss_POINTER_SHAPE_COPY;
}

wuss_pointer_shape_t filing_load_shape(const wuss_window_t *window,
                                       const char          *path)
{
  const char *dir;
  char        canon[DPTLIB_MAXPATH];

  if (g.filing == NULL)
    return wuss_POINTER_SHAPE_ARROW;

  dir = filing_drop_dir(g.filing, window,
                        wuss_get_pointer_iconbar_icon(g.filing->wuss), canon);

  return dir != NULL ? filing_copy_shape(dir, path) : wuss_POINTER_SHAPE_ARROW;
}

/* Once a frame: show what a drop here would do to the dragged item. Over
 * another task's window the drop shape function says.
 * ponytail: the dragged item speaks for the rest of the selection; ask for
 * each item if mixed selections mislead */
static void filing_drag_tick(filing_task_t *task)
{
  wuss_window_t       *over;
  const char          *dir;
  char                 canon[DPTLIB_MAXPATH];
  wuss_pointer_shape_t shape;

  if (task->drag_path[0] == '\0' || !wuss_is_dragging(task->wuss))
    return;

  over  = wuss_get_pointer_window(task->wuss);
  dir   = filing_drop_dir(task, over,
                          wuss_get_pointer_iconbar_icon(task->wuss), canon);
  shape = wuss_POINTER_SHAPE_ARROW; /* the drag's own grab */
  if (over == NULL)
  {
    shape = wuss_POINTER_SHAPE_NO_ENTRY;
  }
  else if (dir != NULL && over != task->drag_from)
  {
    shape = filing_copy_shape(dir, task->drag_path);
    if (shape == wuss_POINTER_SHAPE_COPY &&
        (wuss_get_modifiers(task->wuss) & wuss_KEY_MOD_SHIFT) != 0)
      shape = wuss_POINTER_SHAPE_ARROW; /* a move */
  }
  else if (dir == NULL && g.drop_shape != NULL)
  {
    shape = g.drop_shape(over, task->drag_type, task->drag_is_dir);
  }

  wuss_window_set_pointer(task->drag_from, shape);
}

static void filing_close_under(filing_task_t *task, const char *path);
static void filing_rescan_parent(filing_task_t *task, const char *path);

/* the fileops_copy flags the Force and Newer options give */
static unsigned int filing_copy_flags(const filing_task_t *task)
{
  unsigned int flags;

  flags = 0;
  if (task->options & (1u << FILING_OPTIONS_FORCE))
    flags |= fileops_FORCE;
  if (task->options & (1u << FILING_OPTIONS_NEWER))
    flags |= fileops_NEWER;

  return flags;
}

/* whether the files a and b can be read and hold the same bytes */
static int filing_same_file(const char *a, const char *b)
{
  FILE  *fa;
  FILE  *fb;
  int    same;
  char   buf_a[4096];
  char   buf_b[4096];
  size_t na;
  size_t nb;

  fa   = fopen(a, "rb");
  fb   = fopen(b, "rb");
  same = fa != NULL && fb != NULL;
  while (same)
  {
    na   = fread(buf_a, 1, sizeof(buf_a), fa);
    nb   = fread(buf_b, 1, sizeof(buf_b), fb);
    same = na == nb && memcmp(buf_a, buf_b, na) == 0 && !ferror(fa) &&
           !ferror(fb);
    if (na < sizeof(buf_a))
      break;
  }
  if (fa != NULL)
    fclose(fa);
  if (fb != NULL)
    fclose(fb);

  return same;
}

typedef struct filing_held
{
  const char *src;
  const char *dst;
}
filing_held_t;

static int filing_is_held(const char *src, const char *dst);

static result_t filing_held_dir(const char *leaf, void *opaque)
{
  const filing_held_t *held;
  char                 src[DPTLIB_MAXPATH];
  char                 dst[DPTLIB_MAXPATH];

  held = opaque;

  if (!path_join(held->src, leaf, src, sizeof(src)) ||
      !path_join(held->dst, leaf, dst, sizeof(dst)))
    return result_BUFFER_OVERFLOW;

  /* not result_STOP_WALK, which the walk would turn into result_OK */
  return filing_is_held(src, dst) ? result_OK : result_NOT_FOUND;
}

/* dirscan_walk reports directories on some hosts too: leave those to
 * dirscan_walk_dirs */
static result_t filing_held_file(const char *leaf, void *opaque)
{
  const filing_held_t *held;
  char                 src[DPTLIB_MAXPATH];

  held = opaque;

  if (strcmp(leaf, ".") == 0 || strcmp(leaf, "..") == 0)
    return result_OK;
  if (!path_join(held->src, leaf, src, sizeof(src)))
    return result_BUFFER_OVERFLOW;
  if (path_is_dir(src))
    return result_OK;

  return filing_held_dir(leaf, opaque);
}

/* whether dst holds everything in src, so that src can be deleted */
static int filing_is_held(const char *src, const char *dst)
{
  filing_held_t held;

  if (!path_is_dir(src))
    return filing_same_file(src, dst);

  held.src = src;
  held.dst = dst;

  return path_is_dir(dst) &&
         dirscan_walk(src, filing_held_file, &held) == result_OK &&
         dirscan_walk_dirs(src, filing_held_dir, &held) == result_OK;
}

/* Copy src into the directory dir, or with move set move it there. A move
 * renames, or where that fails (as across devices) copies then deletes the
 * original. The original stays if Newer left any of it uncopied. */
static result_t filing_transfer_one(filing_task_t *task,
                                    const char    *src,
                                    const char    *dir,
                                    int            move)
{
  result_t     rc;
  char         dst[DPTLIB_MAXPATH];
  char         canon_src[DPTLIB_MAXPATH];
  char         canon_dst[DPTLIB_MAXPATH];
  unsigned int flags;

  errno = 0;
  if (path_leaf(src)[0] == '\0' ||
      !path_join(dir, path_leaf(src), dst, sizeof(dst)))
    return result_BAD_ARG;

  /* Dropped back into its own directory, perhaps by another route to it: a
   * forced copy of a file onto itself would empty it. */
  if (strcmp(filing_canonicalise(src, canon_src),
             filing_canonicalise(dst, canon_dst)) == 0)
    return result_OK;

  errno = 0;
  if (move && !path_exists(dst) && rename(src, dst) == 0)
  {
    rc = result_OK;
  }
  else
  {
    flags = filing_copy_flags(task);
    rc    = fileops_copy(src, dst, flags);
    if (rc == result_OK && move)
    {
      /* fileops_copy does not say when fileops_NEWER made it skip a file */
      if ((flags & fileops_NEWER) && !filing_is_held(src, dst))
        return result_OK;
      rc = fileops_delete(src);
    }
  }

  if (move && rc == result_OK)
    filing_close_under(task, src);

  return rc;
}

/* whether the dragged item path is selected in from (or NULL), so that the
 * drag takes the rest of from's selection with it */
static int filing_drag_is_selected(const filing_window_t *from,
                                   const char            *path)
{
  const dirlist_entry_t *entry;
  int                    i;

  for (i = 0; from != NULL && i < dirlist_count(from->listing); i++)
  {
    entry = dirlist_get(from->listing, i);
    if (entry != NULL && strcmp(entry->leaf, path_leaf(path)) == 0)
      return wuss_gridview_is_selected(from->gridview, i);
  }

  return 0;
}

/* As RISC OS, an item dragged from one directory display to another is
 * copied there, or with Shift held moved. A dragged item that is selected
 * in from takes the rest of from's selection with it. path is the dragged
 * item; from is the window it came from, or NULL; dir is the full path of the
 * directory it goes to, which need not have a window open. Reports the first
 * failure, and returns the number of items that failed. */
static int filing_transfer(filing_task_t   *task,
                           const char      *path,
                           filing_window_t *from,
                           const char      *dir)
{
  result_t               rc;
  int                    move;
  int                    all;
  int                    i;
  const dirlist_entry_t *entry;
  char                   src[DPTLIB_MAXPATH];
  int                    failed;
  char                   message[256];
  filing_window_t       *to;

  move = (wuss_get_modifiers(task->wuss) & wuss_KEY_MOD_SHIFT) != 0;
  all  = filing_drag_is_selected(from, path);

  wuss_hourglass_on(task->wuss);

  failed = 0;
  if (!all)
  {
    rc     = filing_transfer_one(task, path, dir, move);
    failed = rc != result_OK;
    if (failed)
      snprintf(message, sizeof(message), "Cannot %s '%s': %s",
               move ? "move" : "copy", path_leaf(path), filing_why(rc));
  }
  else
  {
    /* from's listing stays as it was until the rescan below */
    for (i = 0; i < dirlist_count(from->listing); i++)
    {
      entry = dirlist_get(from->listing, i);
      if (entry == NULL || !wuss_gridview_is_selected(from->gridview, i) ||
          !path_join(from->path, entry->leaf, src, sizeof(src)))
        continue;

      rc = filing_transfer_one(task, src, dir, move);
      if (rc != result_OK && failed++ == 0)
        snprintf(message, sizeof(message), "Cannot %s '%s': %s",
                 move ? "move" : "copy", entry->leaf, filing_why(rc));
    }
  }

  if (move)
    filing_rescan_parent(task, path);

  to = filing_find_window(task, dir);
  if (to != NULL)
  {
    wuss_gridview_clear_selection(to->gridview);
    filing_rescan(to);
  }

  wuss_hourglass_off(task->wuss);

  if (failed)
    filing_report(task, NULL, "%s", message);

  return failed;
}

/* A DataLoad of path arrived for the directory dir (a full path). A save has
 * already written its file there, so that only needs a rescan. Anything else,
 * such as a pin from the Pinboard, is copied in. Reports a failure. */
static result_t filing_load(filing_task_t *task,
                            const char    *path,
                            const char    *dir)
{
  result_t         rc;
  filing_window_t *to;

  wuss_hourglass_on(task->wuss);

  rc = filing_transfer_one(task, path, dir, 0);
  if (rc != result_OK)
    filing_report(task, NULL, "Cannot copy '%s': %s", path_leaf(path),
                  filing_why(rc));

  to = filing_find_window(task, dir);
  if (to != NULL)
    filing_rescan(to);

  wuss_hourglass_off(task->wuss);

  return rc;
}

/* Offer path to target as a DataLoad. As RISC OS, a directory is offered
 * too: a target that cannot take one leaves it to bounce. Sets *ref to the
 * message's reference, or leaves it alone. */
static void filing_offer(filing_task_t           *task,
                         const wuss_msg_target_t *target,
                         const char              *path,
                         unsigned int            *ref)
{
  unsigned int sent;

  if (wuss_send_recorded_to(task->delegate, target,
                            wuss_MESSAGE_DATA_LOAD, path,
                            strlen(path) + 1, 0, &sent) == result_OK)
    *ref = sent;
}

/* Describe fw's selection for a wuss_MESSAGE_FILER_SELECTION: its screen
 * box and cell range, and in count the items it holds. */
static void filing_describe_selection(const filing_window_t  *fw,
                                      wuss_filer_selection_t *sel)
{
  box_t                  content;
  point_t                scroll;
  int                    columns;
  int                    i;
  const dirlist_entry_t *entry;
  box_t                  cell;

  wuss_window_get_content_bounds(fw->window, &content);
  wuss_window_get_scroll(fw->window, &scroll);
  columns = MAX(1, wuss_gridview_get_columns(fw->gridview));

  memset(sel, 0, sizeof(*sel));
  box_reset(&sel->box);
  wuss_gridview_get_cell_size(fw->gridview, &sel->item);
  sel->mode = (int) wuss_gridview_get_mode(fw->gridview);
  sel->col0 = INT_MAX;
  sel->row0 = INT_MAX;
  sel->col1 = -1;
  sel->row1 = -1;

  for (i = 0; i < dirlist_count(fw->listing); i++)
  {
    entry = dirlist_get(fw->listing, i);
    if (entry == NULL || !wuss_gridview_is_selected(fw->gridview, i))
      continue;

    wuss_gridview_cell_box(fw->gridview, i, &cell);
    box_union(&sel->box, &cell, &sel->box);
    sel->col0 = MIN(sel->col0, i % columns);
    sel->row0 = MIN(sel->row0, i / columns);
    sel->col1 = MAX(sel->col1, i % columns);
    sel->row1 = MAX(sel->row1, i / columns);
    sel->count++;
  }

  box_translated(&sel->box, content.x0 - scroll.x, content.y0 - scroll.y,
                 &sel->box);
}

/* The drag from window ended. On another Filer window, or on the Filer's icon
 * bar icon for the root, copy or move the item there (see filing_transfer).
 * Else offer each item to the window or icon bar icon it was dropped on,
 * directories included: a dragged item that is selected takes the rest of the
 * selection with it, as filing_transfer, and a wuss_MESSAGE_FILER_SELECTION
 * goes first. Drops on nothing, on window itself or after Escape do nothing.
 * As RISC OS, an ADJUST drag closes window once the transfer completes; window
 * stays open if any item fails. */
static void filing_drop(filing_task_t      *task,
                        wuss_window_t      *window,
                        const wuss_event_t *event)
{
  char                   path[DPTLIB_MAXPATH];
  filing_window_t       *from;
  const char            *dir;
  char                   canon[DPTLIB_MAXPATH];
  wuss_msg_target_t      target = { NULL, NULL };
  unsigned int           ref;
  wuss_filer_selection_t sel;
  int                    i;
  const dirlist_entry_t *entry;
  char                   src[DPTLIB_MAXPATH];

  if (task->drag_path[0] == '\0')
    return;

  wuss_window_set_pointer(window, wuss_POINTER_SHAPE_ARROW);

  memcpy(path, task->drag_path, sizeof(path));
  task->drag_path[0] = '\0';

  if (event->data.drag_end.cancelled || event->data.drag_end.drop == NULL)
    return;

  from = filing_find_by_window(task, window);

  dir = filing_drop_dir(task, event->data.drag_end.drop,
                        event->data.drag_end.drop_icon, canon);
  if (dir != NULL)
  {
    if (from != NULL && strcmp(from->path, dir) == 0)
      return;

    if (filing_transfer(task, path, from, dir) == 0 &&
        (event->data.drag_end.button & wuss_BUTTON_ADJUST))
      (void) wuss_window_try_close(window);
    return;
  }

  target.window = event->data.drag_end.drop;
  target.icon   = event->data.drag_end.drop_icon;

  /* the last DataLoad's reference: its acknowledgement closes window */
  ref = 0;
  if (!filing_drag_is_selected(from, path))
  {
    filing_offer(task, &target, path, &ref);
  }
  else
  {
    filing_describe_selection(from, &sel);
    if (sel.count > 0)
      (void) wuss_send_to(task->delegate, &target,
                          wuss_MESSAGE_FILER_SELECTION, &sel, sizeof(sel), 0);

    for (i = 0; i < dirlist_count(from->listing); i++)
    {
      entry = dirlist_get(from->listing, i);
      if (entry == NULL || !wuss_gridview_is_selected(from->gridview, i) ||
          !path_join(from->path, entry->leaf, src, sizeof(src)))
        continue;

      filing_offer(task, &target, src, &ref);
    }
  }

  if (ref == 0 || (event->data.drag_end.button & wuss_BUTTON_ADJUST) == 0)
    return;

  task->load_ref   = ref;
  task->load_close = window;
}

/* ----------------------------------------------------------------------- */

/* Opens a viewer on path, or brings an open one to the front. A new viewer
 * cascades from parent, or with over set takes parent's place (top-left) for
 * a parent that is about to close. */
static result_t filing_open_path(filing_task_t       *task,
                                 const char          *path,
                                 const wuss_window_t *parent,
                                 int                  over)
{
  result_t         rc;
  char             canon[DPTLIB_MAXPATH];
  filing_window_t *fw;
  int              slot;
  dirlist_t       *listing;
  filing_window_t *from;
  wuss_place_t     place;
  wuss_window_t   *window;

  /* the full path, for the title and so that the same directory reached two
   * ways finds its existing window */
  path = filing_canonicalise(path, canon);

  if (filing_hidden(task))
    (void) filing_set_hidden(task, 0);

  fw = filing_find_window(task, path);
  if (fw != NULL)
  {
    wuss_window_restack(fw->window, wuss_ZORDER_FRONT);
    task_focus_over(task->wuss, fw->window, parent, over);
    return result_OK;
  }

  /* Reuse a slot freed by a CLOSE, else append. Slots never move: each one's
   * address is its gridview's opaque. */
  for (slot = 0; slot < task->nwindows; slot++)
    if (task->windows[slot].window == NULL)
      break;

  if (slot >= FILING_MAX_WINDOWS)
  {
    logf_error("filing: too many windows open, cannot open \"%s\"", path);
    return result_OOM;
  }

  rc = dirlist_scan(NULL, path, &listing);
  if (rc != result_OK)
    return rc;

  /* a new window sorts as the window it was opened from */
  from = filing_find_by_window(task, parent);

  fw           = &task->windows[slot];
  fw->owner    = task;
  fw->sort     = from != NULL ? from->sort : dirlist_SORT_NAME;
  dirlist_sort(listing, fw->sort);
  fw->gridview = NULL; /* so filing_item sees no stale one while measuring */
  fw->listing  = listing; /* wuss_gridview_create measures through filing_item */
  snprintf(fw->path, sizeof(fw->path), "%s", path);

  place = task_place_from(parent);
  if (over)
    place.offset = POINT(0, 0);

  rc = wuss_gridview_window_create(task->delegate, &place, path,
                                   dirlist_count(listing), filing_item,
                                   FILING_LABEL_CHARS, filing_activate, fw,
                                   0, &fw->gridview, &window);
  if (rc != result_OK)
  {
    dirlist_destroy(listing);
    fw->listing = NULL;
    return rc;
  }

  wuss_gridview_set_drag(fw->gridview, filing_drag);

  /* and shows its contents as that window does */
  if (from != NULL)
    wuss_gridview_set_mode(fw->gridview,
                           wuss_gridview_get_mode(from->gridview));

  fw->window = window;
  if (slot == task->nwindows)
    task->nwindows++;

  /* filing_find_by_window must find this slot before this call: it fires
   * wuss_EVENT_OPEN synchronously, and filing_handle's OPEN case looks the
   * window up to forward the event to wuss_gridview_handle_event, which is
   * what actually reflows the grid to the new width. */
  wuss_gridview_fit_window(fw->gridview, FILING_COLUMNS, FILING_MAX_ROWS,
                           &place);
  task_focus_over(task->wuss, window, parent, over);

  filing_invalidate_parent(task, fw->path);

  return result_OK;
}

/* ----------------------------------------------------------------------- */

static const bitmap_t *filing_find_glyph(const wuss_task_t *task,
                                         const char        *name)
{
  const bitmap_t *bm;

  bm = wuss_task_iconpool_find(task, name);
  if (bm == NULL)
    logf_warning("filing: glyph '%s' unavailable; cells show label only",
                 name);

  return bm;
}

result_t filing_create(wuss_t *wuss, filing_task_t **out)
{
  result_t                 rc;
  filing_task_t           *task;
  wuss_task_desc_t         delegate_desc;
  wuss_iconbar_icon_spec_t spec;

  task = calloc(1, sizeof(*task));
  if (task == NULL)
    return result_OOM;

  task->wuss     = wuss;
  task->nwindows = 0;

  /* MSVC rejects an #ifdef within a macro's arguments */
#ifdef __riscos
  WUSS_MENU_ITEM(task->access_menu_items, FILING_ACCESS_LOCKED, "Locked",
                 wuss_MENU_ITEM_NONE);
#else
  WUSS_MENU_ITEM(task->access_menu_items, FILING_ACCESS_LOCKED, "Locked",
                 wuss_MENU_ITEM_DISABLED); /* no such bit here */
#endif
  WUSS_MENU_ITEM(task->access_menu_items, FILING_ACCESS_OWNER_READ,
                 "Owner read", wuss_MENU_ITEM_DASHED);
  WUSS_MENU_ITEM(task->access_menu_items, FILING_ACCESS_OWNER_WRITE,
                 "Owner write", wuss_MENU_ITEM_NONE);
  WUSS_MENU_ITEM(task->access_menu_items, FILING_ACCESS_PUBLIC_READ,
                 "Public read", wuss_MENU_ITEM_DASHED);
  WUSS_MENU_ITEM(task->access_menu_items, FILING_ACCESS_PUBLIC_WRITE,
                 "Public write", wuss_MENU_ITEM_NONE);
  WUSS_MENU_TITLE(task->access_menu, "Access", task->access_menu_items,
                  NELEMS(task->access_menu_items));

  /* the name box, Copy and Info rows get their windows from
   * filing_prompt_create. Copy's Save As box is filled by filing_menu_update,
   * as its own task never sees PRE_SHOW. Open with's rows are filled by
   * filing_menu_update too. */
  WUSS_MENU_TITLE(task->open_with_menu, "Open with", task->open_with_items,
                  0);
  WUSS_MENU_ITEM_MENU(task->sel_menu_items, FILING_SEL_MENU_OPEN_WITH,
                      "Open with", wuss_MENU_ITEM_NONE,
                      &task->open_with_menu);
  WUSS_MENU_ITEM_WINDOW(task->sel_menu_items, FILING_SEL_MENU_COPY, "Copy",
                        wuss_MENU_ITEM_NONE, NULL);
  task->sel_menu_items[FILING_SEL_MENU_COPY].shortcut = "^C";
  WUSS_MENU_ITEM_WINDOW(task->sel_menu_items, FILING_SEL_MENU_RENAME,
                        "Rename", wuss_MENU_ITEM_PRE_OPEN, NULL);
  task->sel_menu_items[FILING_SEL_MENU_RENAME].shortcut = "^R";
  WUSS_MENU_ITEM_SHORTCUT(task->sel_menu_items, FILING_SEL_MENU_DELETE,
                          "Delete", wuss_MENU_ITEM_NONE, "DEL"); /* or ^X */
  WUSS_MENU_ITEM_MENU(task->sel_menu_items, FILING_SEL_MENU_ACCESS, "Access",
                      wuss_MENU_ITEM_NONE, &task->access_menu);
  WUSS_MENU_ITEM_SHORTCUT(task->sel_menu_items, FILING_SEL_MENU_COUNT,
                          "Count", wuss_MENU_ITEM_NONE, "^N");
  WUSS_MENU_ITEM_SHORTCUT(task->sel_menu_items, FILING_SEL_MENU_HELP, "Help",
                          wuss_MENU_ITEM_NONE, "F1"); /* or BackSpace */
  WUSS_MENU_ITEM_WINDOW(task->sel_menu_items, FILING_SEL_MENU_INFO, "Info",
                        wuss_MENU_ITEM_PRE_OPEN, NULL);
  task->sel_menu_items[FILING_SEL_MENU_INFO].shortcut = "^I";
  WUSS_MENU_ITEM_WINDOW(task->sel_menu_items, FILING_SEL_MENU_FIND, "Find",
                        wuss_MENU_ITEM_PRE_OPEN, NULL);
  task->sel_menu_items[FILING_SEL_MENU_FIND].shortcut = "^F";
  WUSS_MENU_ITEM_WINDOW(task->sel_menu_items, FILING_SEL_MENU_SET_TYPE,
                        "Set type", wuss_MENU_ITEM_PRE_OPEN, NULL);
  task->sel_menu_items[FILING_SEL_MENU_SET_TYPE].shortcut = "^T";
  WUSS_MENU_ITEM_SHORTCUT(task->sel_menu_items, FILING_SEL_MENU_STAMP,
                          "Stamp", wuss_MENU_ITEM_NONE, "^S");
  WUSS_MENU_TITLE(task->sel_menu, "Selection", task->sel_menu_items,
                  NELEMS(task->sel_menu_items));

  WUSS_MENU_ITEM_SHORTCUT(task->display_menu_items, FILING_DISPLAY_LARGE,
                          "Large icons", wuss_MENU_ITEM_NONE, "F2");
  WUSS_MENU_ITEM_SHORTCUT(task->display_menu_items, FILING_DISPLAY_SMALL,
                          "Small icons", wuss_MENU_ITEM_NONE, "F3");
  WUSS_MENU_ITEM_SHORTCUT(task->display_menu_items, FILING_DISPLAY_FULL,
                          "Full info", wuss_MENU_ITEM_NONE, "F4");
  WUSS_MENU_ITEM_SHORTCUT(task->display_menu_items, FILING_DISPLAY_SORT_NAME,
                          "Sort by name", wuss_MENU_ITEM_DASHED,
                          WUSS_MENU_SHIFT "F1");
  WUSS_MENU_ITEM_SHORTCUT(task->display_menu_items, FILING_DISPLAY_SORT_TYPE,
                          "Sort by type", wuss_MENU_ITEM_NONE,
                          WUSS_MENU_SHIFT "F2");
  WUSS_MENU_ITEM_SHORTCUT(task->display_menu_items, FILING_DISPLAY_SORT_SIZE,
                          "Sort by size", wuss_MENU_ITEM_NONE,
                          WUSS_MENU_SHIFT "F3");
  WUSS_MENU_ITEM_SHORTCUT(task->display_menu_items, FILING_DISPLAY_SORT_DATE,
                          "Sort by date", wuss_MENU_ITEM_NONE,
                          WUSS_MENU_SHIFT "F4");
  WUSS_MENU_TITLE(task->display_menu, "Display", task->display_menu_items,
                  NELEMS(task->display_menu_items));

  /* the RISC OS Filer's defaults; filing_menu_update ticks them */
  task->options = (1u << FILING_OPTIONS_CONFIRM_DELETES) |
                  (1u << FILING_OPTIONS_VERBOSE);
  /* Force (F7) and Faster (F10) have no key: system chords shadow both */
  WUSS_MENU_ITEM_SHORTCUT(task->options_menu_items,
                          FILING_OPTIONS_CONFIRM_ALL, "Confirm all",
                          wuss_MENU_ITEM_NONE, "F5");
  WUSS_MENU_ITEM_SHORTCUT(task->options_menu_items,
                          FILING_OPTIONS_CONFIRM_DELETES, "Confirm deletes",
                          wuss_MENU_ITEM_NONE, "F9");
  WUSS_MENU_ITEM_SHORTCUT(task->options_menu_items, FILING_OPTIONS_VERBOSE,
                          "Verbose", wuss_MENU_ITEM_DASHED, "F6");
  WUSS_MENU_ITEM(task->options_menu_items, FILING_OPTIONS_FORCE, "Force",
                 wuss_MENU_ITEM_NONE);
  WUSS_MENU_ITEM_SHORTCUT(task->options_menu_items, FILING_OPTIONS_NEWER,
                          "Newer", wuss_MENU_ITEM_NONE, "F8");
  WUSS_MENU_ITEM(task->options_menu_items, FILING_OPTIONS_FASTER, "Faster",
                 wuss_MENU_ITEM_DISABLED);
  WUSS_MENU_TITLE(task->options_menu, "Options", task->options_menu_items,
                  NELEMS(task->options_menu_items));

  WUSS_MENU_ITEM_MENU(task->menu_items, FILING_MENU_DISPLAY, "Display",
                      wuss_MENU_ITEM_NONE, &task->display_menu);
  WUSS_MENU_ITEM_MENU(task->menu_items, FILING_MENU_SELECTION, task->sel_text,
                      wuss_MENU_ITEM_NONE, &task->sel_menu);
  WUSS_MENU_ITEM_SHORTCUT(task->menu_items, FILING_MENU_SELECT_ALL,
                          "Select all", wuss_MENU_ITEM_NONE, "^A");
  WUSS_MENU_ITEM_SHORTCUT(task->menu_items, FILING_MENU_CLEAR_SELECTION,
                          "Clear selection", wuss_MENU_ITEM_NONE, "^Z");
  WUSS_MENU_ITEM_MENU(task->menu_items, FILING_MENU_OPTIONS, "Options",
                      wuss_MENU_ITEM_NONE, &task->options_menu);
  WUSS_MENU_ITEM_WINDOW(task->menu_items, FILING_MENU_NEW_DIRECTORY,
                        "New directory", wuss_MENU_ITEM_PRE_OPEN, NULL);
  task->menu_items[FILING_MENU_NEW_DIRECTORY].shortcut = "INS"; /* or ^D */
  WUSS_MENU_ITEM_SHORTCUT(task->menu_items, FILING_MENU_OPEN_PARENT,
                          "Open parent", wuss_MENU_ITEM_NONE, "^B");
  /* no key: Filing already has F5, for Confirm all */
  WUSS_MENU_ITEM(task->menu_items, FILING_MENU_REFRESH, "Refresh",
                 wuss_MENU_ITEM_NONE);
#ifdef __EMSCRIPTEN__
  WUSS_MENU_ITEM(task->menu_items, FILING_MENU_DOWNLOAD, "Download",
                 wuss_MENU_ITEM_NONE);
#endif
  WUSS_MENU_TITLE(task->menu, "Filing", task->menu_items,
                 NELEMS(task->menu_items));

  WUSS_MENU_ITEM_WINDOW(task->ib_menu_items, FILING_IB_MENU_INFO, "Info",
                        wuss_MENU_ITEM_BORROWED_SUBMENU |
                        wuss_MENU_ITEM_PRE_OPEN,
                        NULL); /* retargeted at the shared proginfo
                                * singleton when the menu opens */
  WUSS_MENU_ITEM(task->ib_menu_items, FILING_IB_MENU_OPEN_ROOT, "Open root",
                 wuss_MENU_ITEM_NONE);
#ifdef __EMSCRIPTEN__
  WUSS_MENU_ITEM(task->ib_menu_items, FILING_IB_MENU_OPEN_FILEDROP,
                 "Open filedrop", wuss_MENU_ITEM_NONE);
#endif
  WUSS_MENU_ITEM(task->ib_menu_items, FILING_IB_MENU_CLOSE_ALL, "Close all",
                 wuss_MENU_ITEM_NONE);
  WUSS_MENU_ITEM_SHORTCUT(task->ib_menu_items, FILING_IB_MENU_HIDE, "Hide",
                          wuss_MENU_ITEM_NONE, "^H");
  WUSS_MENU_TITLE(task->ib_menu, "Filing", task->ib_menu_items,
                  NELEMS(task->ib_menu_items));

  delegate_desc.handle    = filing_handle;
  delegate_desc.task_data = task;
  delegate_desc.name      = "Filing";
  rc = wuss_task_create(wuss, &delegate_desc, &task->delegate);
  if (rc != result_OK)
  {
    free(task); /* nothing registered yet; the spawner will not free it */
    return rc;
  }

  task->glyph_directory      = filing_find_glyph(task->delegate, "file_dir");
  task->glyph_directory_open = filing_find_glyph(task->delegate, "file_diro");

  memset(&spec, 0, sizeof(spec));
  spec.text     = "Filing";
  spec.side     = wuss_ICONBAR_LEFT;
  spec.priority = 0x60000000; /* outermost */
  spec.image = task->glyph_directory;
  rc = wuss_iconbar_icon_create(task->delegate, &spec, &task->iconbar_icon);
  if (rc != result_OK)
  {
    wuss_task_destroy(task->delegate); /* unregister; its QUIT frees the
                                        * task block */
    return rc;
  }

  if (out)
    *out = task;

  return result_OK;
}

result_t filing_app_create(wuss_t *wuss)
{
  if (g.filing != NULL)
    return result_OK;

  return filing_create(wuss, &g.filing);
}

void filing_destroy(filing_task_t *task)
{
  int i;

  if (g.filing == task)
    g.filing = NULL;

  for (i = 0; i < task->nwindows; i++)
  {
    wuss_gridview_destroy(task->windows[i].gridview);
    dirlist_destroy(task->windows[i].listing);
  }

  /* whichever QUIT comes last frees the block. During wuss_destroy the name
   * box's task is already being reaped, so its QUIT may come before or
   * after. */
  task->delegate = NULL;
  if (task->prompt_task != NULL)
    wuss_task_destroy(task->prompt_task); /* no-op while reaping */
  else
    free(task);
}

/* ----------------------------------------------------------------------- */

#ifdef __EMSCRIPTEN__
/* Hands the file at path, in Emscripten's in-memory filesystem, to the
 * browser as a download named after its leaf. */
EM_JS(void, filing_web_download, (const char *path),
{
  var p = UTF8ToString(path);
  var a;

  try
  {
    a          = document.createElement('a');
    a.href     = URL.createObjectURL(new Blob([FS.readFile(p)],
                                              { type: 'application/octet-stream' }));
    a.download = p.split('/').pop();
    a.click();
    setTimeout(function () { URL.revokeObjectURL(a.href); }, 0);
  }
  catch (e)
  {
    console.error('filing: cannot download ' + p + ': ' + e);
  }
});

/* Downloads every selected file in fw, or with download zero just counts
 * them. Directories are skipped. Returns the number of files. */
static int filing_download_selection(const filing_window_t *fw, int download)
{
  const dirlist_entry_t *entry;
  char                   path[DPTLIB_MAXPATH];
  int                    n;
  int                    i;

  n = 0;
  for (i = 0; i < dirlist_count(fw->listing); i++)
  {
    if (!wuss_gridview_is_selected(fw->gridview, i))
      continue;

    entry = dirlist_get(fw->listing, i);
    if (entry == NULL || entry->is_dir)
      continue;

    n++;
    if (!download)
      continue;

    if (!path_join(fw->path, entry->leaf, path, sizeof(path)))
      continue;

    filing_web_download(path);
  }

  return n;
}
#endif

/* shade or unshade a menu row, on screen too if the menu is open */
static void filing_menu_enable(filing_task_t *task, int row, int enabled)
{
  wuss_menu_disable_item_live(task->menu_handle, &task->menu, row, !enabled);
}

/* label the selection row for what is selected in fw: "File 'leaf'" or
 * "Dir. 'leaf'" for a single item, else "Selection" */
static void filing_label_selection(filing_task_t         *task,
                                   const filing_window_t *fw,
                                   int                    selected)
{
  const dirlist_entry_t *entry;
  int                    i;

  entry = NULL;
  if (selected == 1)
    for (i = 0; entry == NULL && i < dirlist_count(fw->listing); i++)
      if (wuss_gridview_is_selected(fw->gridview, i))
        entry = dirlist_get(fw->listing, i);

  if (entry != NULL)
    snprintf(task->sel_text, sizeof(task->sel_text), "%s '%s'",
             entry->is_dir ? "Dir." : "File", entry->leaf);
  else
    snprintf(task->sel_text, sizeof(task->sel_text), "Selection");

  wuss_menu_set_item_text_live(task->menu_handle, &task->menu,
                               FILING_MENU_SELECTION, task->sel_text);
}

/* the first selected item in fw, or NULL */
static const dirlist_entry_t *filing_first_selected(const filing_window_t *fw)
{
  int i;

  for (i = 0; i < dirlist_count(fw->listing); i++)
    if (wuss_gridview_is_selected(fw->gridview, i))
      return dirlist_get(fw->listing, i);

  return NULL;
}

/* close every window open on path or on a directory inside it, as one that
 * is deleted or renamed */
static void filing_close_under(filing_task_t *task, const char *path)
{
#ifdef __riscos
  static const char sep = '.';
#else
  static const char sep = '/'; /* a '.' starts an extension */
#endif

  size_t      len;
  int         i;
  const char *open;

  len = strlen(path);
  for (i = 0; i < task->nwindows; i++)
  {
    if (task->windows[i].window == NULL)
      continue;

    open = task->windows[i].path;
    if (strncmp(open, path, len) == 0 &&
        (open[len] == '\0' || open[len] == sep))
      (void) wuss_window_try_close(task->windows[i].window);
  }
}

/* rescan the window open on the directory holding path, if any. Its
 * selection goes, as items may have moved. */
static void filing_rescan_parent(filing_task_t *task, const char *path)
{
  char             parent[DPTLIB_MAXPATH];
  filing_window_t *fw;

  if (!path_parent(path, parent, sizeof(parent)))
    return;

  fw = filing_find_window(task, parent);
  if (fw == NULL)
    return;

  wuss_gridview_clear_selection(fw->gridview);
  filing_rescan(fw);
}

/* Do op (a FILING_SEL_MENU_x row) to every selected item in fw: Delete,
 * Stamp, Count or, with bit, toggle one access bit as the first item has it.
 * Then rescan, and report the first failure or the count. A success is
 * silent. */
static void filing_selection_op(filing_task_t   *task,
                                filing_window_t *fw,
                                int              op,
                                unsigned int     bit)
{
  result_t               rc;
  const char            *verb;
  int                    set;
  const dirlist_entry_t *entry;
  char                   path[DPTLIB_MAXPATH];
  unsigned int           access;
  fileops_count_t        total;
  fileops_count_t        one;
  int                    failed;
  char                   message[256];
  int                    i;

  verb = op == FILING_SEL_MENU_DELETE ? "delete" :
         op == FILING_SEL_MENU_STAMP  ? "stamp"  :
         op == FILING_SEL_MENU_COUNT  ? "count"  : "set access of";

  /* every item takes the bit's new state from the first */
  set   = 0;
  entry = filing_first_selected(fw);
  if (op == FILING_SEL_MENU_ACCESS && entry != NULL &&
      path_join(fw->path, entry->leaf, path, sizeof(path)) &&
      fileops_get_access(path, &access) == result_OK)
    set = (access & bit) == 0;

  wuss_hourglass_on(task->wuss);

  memset(&total, 0, sizeof(total));
  failed = 0;
  for (i = 0; i < dirlist_count(fw->listing); i++)
  {
    if (!wuss_gridview_is_selected(fw->gridview, i))
      continue;

    entry = dirlist_get(fw->listing, i);
    if (entry == NULL ||
        !path_join(fw->path, entry->leaf, path, sizeof(path)))
      continue;

    errno = 0;
    switch (op)
    {
    case FILING_SEL_MENU_DELETE:
      rc = fileops_delete(path);
      break;

    case FILING_SEL_MENU_STAMP:
      rc = fileops_stamp(path);
      break;

    case FILING_SEL_MENU_COUNT:
      rc = fileops_count(path, &one);
      if (rc == result_OK)
      {
        total.files += one.files;
        total.dirs  += one.dirs;
        total.bytes += one.bytes;
      }
      break;

    default: /* FILING_SEL_MENU_ACCESS */
      rc = fileops_get_access(path, &access);
      if (rc == result_OK)
        rc = fileops_set_access(path, set ? access | bit : access & ~bit);
      break;
    }

    if (rc != result_OK)
    {
      if (failed++ == 0)
        snprintf(message, sizeof(message), "Cannot %s '%s': %s", verb,
                 entry->leaf, filing_why(rc));
      continue;
    }

    if (op == FILING_SEL_MENU_DELETE)
      filing_close_under(task, path);
  }

  if (op != FILING_SEL_MENU_COUNT)
  {
    /* selection is by index, which a rescan may move */
    if (op == FILING_SEL_MENU_DELETE ||
        (op == FILING_SEL_MENU_STAMP && fw->sort == dirlist_SORT_DATE))
      wuss_gridview_clear_selection(fw->gridview);
    filing_rescan(fw);
  }

  wuss_hourglass_off(task->wuss);

  if (failed)
    filing_report(task, NULL, "%s", message);
  else if (op == FILING_SEL_MENU_COUNT)
    filing_report(task, "Count", "%lld files, %lld directories, %lld bytes",
                  total.files, total.dirs, total.bytes);
}

/* error box choice: run the Delete or Stamp that waited for it */
static result_t filing_confirmed(wuss_error_choice_t choice, void *opaque)
{
  filing_task_t   *task;
  filing_window_t *fw;

  task = opaque;
  fw   = filing_find_by_window(task, task->confirm_window);

  task->confirm_window = NULL;
  if (choice == wuss_ERROR_OK && fw != NULL)
    filing_selection_op(task, fw, task->confirm_op, 0);

  return result_OK;
}

/* Delete or Stamp the selection in fw, first asking if the options say to.
 * ponytail: the box's callback holds the task block, which lives as long as
 * the app does. */
static void filing_confirm(filing_task_t *task, filing_window_t *fw, int op)
{
  unsigned int           ask;
  const dirlist_entry_t *entry;
  int                    n;
  char                   message[256];
  char                   num[numfmt_GROUPED_MAX];

  ask =1u << FILING_OPTIONS_CONFIRM_ALL;
  if (op == FILING_SEL_MENU_DELETE)
    ask |= 1u << FILING_OPTIONS_CONFIRM_DELETES;
  if ((task->options & ask) == 0)
  {
    filing_selection_op(task, fw, op, 0);
    return;
  }

  entry = filing_first_selected(fw);
  n     = wuss_gridview_selected_count(fw->gridview);
  if (entry == NULL)
    return;

  if (n == 1)
    snprintf(message, sizeof(message), "%s '%s'?",
             op == FILING_SEL_MENU_DELETE ? "Delete" : "Stamp", entry->leaf);
  else
    snprintf(message, sizeof(message), "%s %s items?",
             op == FILING_SEL_MENU_DELETE ? "Delete" : "Stamp",
             numfmt_grouped((unsigned long long) n, num));

  /* the box answers after the gridview would undo a menu click's selection */
  wuss_gridview_keep_menu_selection(fw->gridview);

  task->confirm_window = fw->window;
  task->confirm_op     = op;
  (void) wuss_error_confirm(task->wuss, "file_dir", "Filing", message,
                            op == FILING_SEL_MENU_DELETE ? "Delete" : "Stamp",
                            filing_confirmed, task);
}

/* Point Copy's Save As box at entry in fw. It shows the leaf. Save copies
 * into fw's directory, a drag copies where the icon is dropped. */
static void filing_copy_fill(filing_task_t         *task,
                             filing_window_t       *fw,
                             const dirlist_entry_t *entry)
{
  if (entry == NULL ||
      !path_join(fw->path, entry->leaf, task->copy_src,
                 sizeof(task->copy_src)))
    return;

  wuss_saveas_set_filetype(task->copy, &entry->type);
  wuss_saveas_set_leafname(task->copy, entry->leaf);
  wuss_saveas_set_dir(task->copy, fw->path);
}

/* fill the Info box with the first selected item's name, type, size, access
 * and date */
static result_t filing_info_fill(filing_task_t *task, filing_window_t *fw)
{
  enum
  {
    FILING_INFO_NAME,
    FILING_INFO_TYPE,
    FILING_INFO_SIZE,
    FILING_INFO_ACCESS,
    FILING_INFO_DATE,
    FILING_INFO__LIMIT
  };

  const dirlist_entry_t *entry;
  char                   path[DPTLIB_MAXPATH];
  unsigned int           a;
  char                   type[32];
  char                   num[numfmt_GROUPED_MAX];
  char                   size[numfmt_GROUPED_MAX + 6];
  char                   access[8];
  char                   date[24];
  wuss_info_row_t        rows[FILING_INFO__LIMIT];

  entry = filing_first_selected(fw);
  if (entry == NULL ||
      !path_join(fw->path, entry->leaf, path, sizeof(path)))
    return result_OK;

  if (fileops_get_access(path, &a) != result_OK)
    a = 0;

  if (entry->is_dir)
    snprintf(type, sizeof(type), "Directory");
  else if (entry->type.name != NULL && entry->type.name[0] != '\0')
    snprintf(type, sizeof(type), "%s (&%03X)", entry->type.name,
             entry->type.riscos & 0xFFFu);
  else
    snprintf(type, sizeof(type), "&%03X", entry->type.riscos & 0xFFFu);

  snprintf(size, sizeof(size), "%s bytes",
           numfmt_grouped((unsigned long long) entry->size, num));

  /* access as the RISC OS Filer shows it: LWR/wr */
  snprintf(access, sizeof(access), "%s%s%s/%s%s",
           (a & fileops_LOCKED)       ? "L" : "",
           (a & fileops_OWNER_WRITE)  ? "W" : "",
           (a & fileops_OWNER_READ)   ? "R" : "",
           (a & fileops_PUBLIC_WRITE) ? "w" : "",
           (a & fileops_PUBLIC_READ)  ? "r" : "");

  snprintf(date, sizeof(date), "Unknown");
  if (entry->mtime != 0)
    strftime(date, sizeof(date), "%H:%M:%S %d-%b-%Y",
             localtime(&entry->mtime));

  rows[FILING_INFO_NAME].label   = "Name";
  rows[FILING_INFO_NAME].value   = entry->leaf;
  rows[FILING_INFO_TYPE].label   = "Type";
  rows[FILING_INFO_TYPE].value   = type;
  rows[FILING_INFO_SIZE].label   = "Size";
  rows[FILING_INFO_SIZE].value   = size;
  rows[FILING_INFO_ACCESS].label = "Access";
  rows[FILING_INFO_ACCESS].value = access;
  rows[FILING_INFO_DATE].label   = "Date";
  rows[FILING_INFO_DATE].value   = date;

  return wuss_info_set_rows(task->info, rows, FILING_INFO__LIMIT);
}

/* Find the help file of the directory entry in fw, as RISC OS runs an
 * application's !Help. Fills path (capacity DPTLIB_MAXPATH) and type and
 * returns 1 if there is one, else returns 0. */
static int filing_help_path(const filing_window_t *fw,
                            const dirlist_entry_t *entry,
                            char                  *path,
                            filetype_t            *type)
{
  static const struct
  {
    const char    *leaf;
    unsigned short type;
  }
  helps[] =
  {
    { "!Help",     filetype_RISCOS_TEXT     },
    { "README.md", filetype_RISCOS_MARKDOWN },
    { "README",    filetype_RISCOS_TEXT     }
  };

  char   dir[DPTLIB_MAXPATH];
  size_t i;

  if (entry == NULL || !entry->is_dir ||
      !path_join(fw->path, entry->leaf, dir, sizeof(dir)))
    return 0;

  for (i = 0; i < NELEMS(helps); i++)
    if (path_join(dir, helps[i].leaf, path, DPTLIB_MAXPATH) &&
        path_exists(path))
    {
      *type = filetype_from_riscos(helps[i].type);
      return 1;
    }

  return 0;
}

/* open the first selected directory's help file. The menu shades Help when
 * there is none. */
static void filing_show_help(filing_task_t *task, filing_window_t *fw)
{
  char       path[DPTLIB_MAXPATH];
  filetype_t type;

  if (filing_help_path(fw, filing_first_selected(fw), path, &type))
    filing_send_open(task, path, type, NULL);
}

/* ----------------------------------------------------------------------- */

/* the name box's prompt_row for New directory, which is not a selection row */
#define FILING_PROMPT_NEW_DIRECTORY FILING_SEL_MENU__LIMIT

static void filing_menu_update(filing_task_t *task);
static result_t filing_prompt_fill(filing_task_t   *task,
                                   filing_window_t *fw,
                                   int              row);

/* lay the name box out for the current desktop font */
static result_t filing_prompt_solve(const wuss_t *wuss,
                                    size2d_t     *size,
                                    box_t         boxes[FILING_ST__LIMIT])
{
  result_t     rc;
  stack_item_t items[FILING_ST__LIMIT];
  int          field_h;
  int          primary_h;
  int          secondary_h;
  box_t        root;

  memcpy(items, g_filing_stack, sizeof(items));

  field_h     = wuss_std_height(wuss, wuss_STD_FIELD);
  primary_h   = wuss_std_height(wuss, wuss_STD_PRIMARY_BUTTON);
  secondary_h = wuss_std_height(wuss, wuss_STD_SECONDARY_BUTTON);

  items[FILING_ST_FIELD_ROW].axis_size = field_h;
  items[FILING_ST_FIELD].axis_size     = FILING_PROMPT_SHOW *
                                         task_text_width(wuss, "n");
  items[FILING_ST_FIELD].cross_size    = field_h;
  items[FILING_ST_BUTTONS].axis_size   = primary_h;
  items[FILING_ST_CANCEL].axis_size    =
    task_button_width(wuss, "Cancel", wuss_STD_SECONDARY_BUTTON_BORDER);
  items[FILING_ST_CANCEL].cross_size   = secondary_h;
  /* wide enough for the longest verb filing_prompt_fill gives it */
  items[FILING_ST_OK].axis_size        =
    MAX(task_button_width(wuss, "Create", wuss_STD_PRIMARY_BUTTON_BORDER),
        task_button_width(wuss, "Rename", wuss_STD_PRIMARY_BUTTON_BORDER));
  items[FILING_ST_OK].cross_size       = primary_h;

  rc = stack_smallest(items, NELEMS(items), size);
  if (rc != result_OK)
    return rc;

  root = (box_t) BOX_POS_SIZE(0, 0, size->w, size->h);
  return stack_solve(items, NELEMS(items), &root, boxes);
}

/* close the menu chain the name box hangs off */
static void filing_prompt_dismiss(filing_task_t *task)
{
  wuss_menu_close(task->menu_handle);
  task->menu_handle = NULL;
}

static result_t filing_prompt_cancel(wuss_button_t button, void *opaque)
{
  filing_task_t *task;

  task = opaque;

  /* ADJUST leaves the box open, as on RISC OS */
  if (!(button & wuss_BUTTON_ADJUST))
    filing_prompt_dismiss(task);

  return result_OK;
}

/* the entry named leaf in fw's listing, or NULL */
static const dirlist_entry_t *filing_find_entry(const filing_window_t *fw,
                                                const char            *leaf)
{
  const dirlist_entry_t *entry;
  int                    i;

  for (i = 0; i < dirlist_count(fw->listing); i++)
  {
    entry = dirlist_get(fw->listing, i);
    if (entry != NULL && strcmp(entry->leaf, leaf) == 0)
      return entry;
  }

  return NULL;
}

/* Set the type of the file at src, which fw lists as entry, from text: a
 * RISC OS number ("&FFF") or an extension ("txt"). Off RISC OS the type is
 * the extension, so the file is renamed and dst is set to its new path. */
static result_t filing_set_type(const filing_window_t *fw,
                                const dirlist_entry_t *entry,
                                const char            *src,
                                const char            *text,
                                char                  *dst,
                                size_t                 cap)
{
  filetype_t type;
#ifndef __riscos
  char dotted[16];
  char stem[256];
  char leaf[256];
#endif

  if (text[0] == '&')
    type = filetype_from_riscos((unsigned short) strtoul(text + 1, NULL, 16));
  else
    type = filetype_from_ext(text);

  snprintf(dst, cap, "%s", src);

#ifdef __riscos
  NOT_USED(fw);
  NOT_USED(entry);

  return filetype_set(src, type);
#else
  if (type.ext == NULL || type.ext[0] == '\0')
    return result_BAD_ARG; /* nothing to name it with */

  /* the old extension goes, if the leaf has it */
  snprintf(dotted, sizeof(dotted), ".%s",
           entry->type.ext != NULL ? entry->type.ext : "");
  if (dotted[1] == '\0' ||
      !path_leaf_strip_ext(entry->leaf, dotted, stem, sizeof(stem)))
    snprintf(stem, sizeof(stem), "%s", entry->leaf);

  if (snprintf(leaf, sizeof(leaf), "%s.%s", stem, type.ext) >=
      (int) sizeof(leaf) ||
      !path_join(fw->path, leaf, dst, cap))
    return result_BAD_ARG;

  if (strcmp(dst, src) == 0)
    return result_OK;
  if (path_exists(dst))
    return result_EXISTS;

  return rename(src, dst) == 0 ? result_OK : result_BAD_ARG;
#endif
}

/* Find text below dir: open the window on the first match's directory and
 * select it there, or report that nothing matched. */
static void filing_find(filing_task_t   *task,
                        filing_window_t *fw,
                        const char      *dir,
                        const char      *text)
{
  result_t               rc;
  char                   found[DPTLIB_MAXPATH];
  char                   parent[DPTLIB_MAXPATH];
  filing_window_t       *at;
  const dirlist_entry_t *entry;
  int                    i;

  errno = 0;
  rc    = fileops_find(dir, text, found, sizeof(found));
  if (rc == result_NOT_FOUND)
  {
    filing_report(task, "Find", "'%s' not found", text);
    return;
  }
  if (rc != result_OK)
  {
    filing_report(task, NULL, "Cannot find '%s': %s", text, filing_why(rc));
    return;
  }

  if (!path_parent(found, parent, sizeof(parent)) ||
      filing_open_path(task, parent, fw->window, 0) != result_OK)
    return;

  at = filing_find_window(task, parent);
  if (at == NULL)
    return;

  for (i = 0; i < dirlist_count(at->listing); i++)
  {
    entry = dirlist_get(at->listing, i);
    if (entry != NULL && strcmp(entry->leaf, path_leaf(found)) == 0)
    {
      wuss_gridview_select(at->gridview, i);
      break;
    }
  }
}

/* run the row the name box was shown for, on the name typed */
static void filing_prompt_run(filing_task_t *task, const char *text)
{
  result_t               rc;
  filing_window_t       *fw;
  char                   src[DPTLIB_MAXPATH];
  char                   dst[DPTLIB_MAXPATH];
  const dirlist_entry_t *entry;
  const char            *verb;

  fw = filing_find_by_window(task, task->prompt_window);
  if (fw == NULL || text == NULL || text[0] == '\0')
    return;

  if (!path_join(fw->path, task->prompt_leaf, src, sizeof(src)))
    return;

  if (task->prompt_row == FILING_SEL_MENU_FIND)
  {
    filing_find(task, fw, task->prompt_leaf[0] != '\0' ? src : fw->path,
                text);
    return;
  }

  /* a full path names the destination, else a leaf in this directory */
  if (path_is_full(text))
    snprintf(dst, sizeof(dst), "%s", text);
  else if (!path_join(fw->path, text, dst, sizeof(dst)))
    return;

  errno = 0;
  switch (task->prompt_row)
  {
  case FILING_PROMPT_NEW_DIRECTORY:
    verb = "create";
    rc   = fileops_mkdir(dst);
    break;

  case FILING_SEL_MENU_RENAME:
    verb = "rename";
    if (path_exists(dst))
      rc = result_EXISTS;
    else
      rc = rename(src, dst) == 0 ? result_OK : result_BAD_ARG;
    if (rc == result_OK)
      filing_close_under(task, src);
    break;

  default: /* FILING_SEL_MENU_SET_TYPE */
    verb  = "set type of";
    entry = filing_find_entry(fw, task->prompt_leaf);
    rc    = entry != NULL ? filing_set_type(fw, entry, src, text, dst,
                                            sizeof(dst))
                          : result_FILE_NOT_FOUND;
    break;
  }

  if (rc != result_OK)
    filing_report(task, NULL, "Cannot %s '%s': %s", verb,
                  task->prompt_row == FILING_PROMPT_NEW_DIRECTORY ?
                  text : task->prompt_leaf, filing_why(rc));

  wuss_gridview_clear_selection(fw->gridview);
  filing_rescan(fw);
  filing_rescan_parent(task, dst); /* a destination elsewhere */
}

static result_t filing_prompt_ok(wuss_button_t button, void *opaque)
{
  filing_task_t *task;
  const char    *field;
  char           text[FILING_PROMPT_LEN + 1];

  task  = opaque;
  field = wuss_icon_get_text(task->prompt_icons[FILING_PROMPT_FIELD]);

  /* copied: the run may rescan and the box be dismissed */
  snprintf(text, sizeof(text), "%s", field != NULL ? field : "");

  if (!(button & wuss_BUTTON_ADJUST))
    filing_prompt_dismiss(task);

  filing_prompt_run(task, text);
  filing_menu_update(task); /* ADJUST left the menu up; the run cleared the
                             * selection */

  return result_OK;
}

static result_t filing_prompt_relayout(filing_task_t *task)
{
  result_t       rc;
  size2d_t       size;
  box_t          boxes[FILING_ST__LIMIT];
  wuss_window_t *window;
  int            i;

  rc = filing_prompt_solve(task->wuss, &size, boxes);
  if (rc != result_OK)
    return rc;

  window = wuss_dialogue_window(task->prompt);

  rc = task_fit_window(window, size);
  if (rc != result_OK)
    return rc;

  for (i = 0; i < FILING_PROMPT__LIMIT; i++)
    wuss_icon_set_bbox(window, task->prompt_icons[i],
                       &boxes[g_filing_prompt_item[i]]);

  return result_OK;
}

/* the name box and Info box's own task. Its QUIT frees both, and the task
 * block too if the Filer's QUIT has already run. */
static result_t filing_prompt_handle(wuss_window_t      *window,
                                     const wuss_event_t *event,
                                     void               *task_data)
{
  result_t         rc;
  filing_task_t   *task;
  filing_window_t *fw;
  int              row;

  task = task_data;

  switch (event->kind)
  {
  case wuss_EVENT_ICON:
    rc = result_OK;
    (void) wuss_dialogue_handle_icon(task->prompt, event, &rc);
    return rc;

  case wuss_EVENT_KEY:
    rc = result_WUSS_KEY_UNCLAIMED;
    (void) wuss_dialogue_handle_key(task->prompt, event, &rc);
    return rc;

  case wuss_EVENT_CLOSE:
    wuss_dialogue_handle_close(task->prompt, window);
    return result_OK;

  case wuss_EVENT_PRE_SHOW:
    if (event->data.pre_show.handle == NULL)
      return result_OK;
    fw = filing_find_by_window(task, task->menu_window);
    if (fw == NULL)
      return result_OK; /* nothing to act on: the row stays inert */
    /* filing_menu_update fills the Info box */
    if (window == wuss_dialogue_window(task->prompt))
    {
      /* the name box hangs off New directory in the main menu and off
       * selection rows, whose indices never equal New directory's */
      row = event->data.pre_show.index;
      if (row == FILING_MENU_NEW_DIRECTORY)
        row = FILING_PROMPT_NEW_DIRECTORY;
      rc = filing_prompt_fill(task, fw, row);
      if (rc != result_OK)
        return rc;
    }
    return wuss_menu_open_window_now(event->data.pre_show.handle,
                                     event->data.pre_show.index);

  case wuss_EVENT_SHOW:
    /* not on PRE_SHOW: a still-hidden window cannot take the focus */
    if (window == wuss_dialogue_window(task->prompt))
      (void) wuss_icon_set_caret(window,
                                 task->prompt_icons[FILING_PROMPT_FIELD], -1);
    return result_OK;

  case wuss_EVENT_RELAYOUT:
    if (window != wuss_dialogue_window(task->prompt))
      return result_OK; /* the Info box resizes as it next fills */
    return filing_prompt_relayout(task);

  case wuss_EVENT_QUIT:
    wuss_dialogue_destroy(task->prompt);
    wuss_info_destroy(task->info);
    wuss_saveas_destroy(task->copy);
    task->copy        = NULL;
    task->info        = NULL;
    task->prompt      = NULL;
    task->prompt_task = NULL;
    if (task->delegate == NULL)
      free(task); /* the Filer's QUIT came first and left the block to us */
    return result_OK;

  default:
    return result_OK;
  }
}

/* wuss_saveas_save_fn_t: copy the item Copy was opened for to path, which a
 * drag onto a Filer window or a full path typed in the box gives. opaque is
 * the filing_task_t. */
static result_t filing_copy_save(const char *path, void *opaque)
{
  result_t       rc;
  filing_task_t *task;

  task = opaque;

  rc = fileops_copy(task->copy_src, path, filing_copy_flags(task));
  if (rc == result_OK)
    filing_rescan_parent(task, path);

  return rc;
}

static result_t filing_prompt_create(filing_task_t *task)
{
  result_t               rc;
  wuss_task_desc_t       desc;
  size2d_t               size;
  box_t                  boxes[FILING_ST__LIMIT];
  wuss_icon_spec_t       specs[FILING_PROMPT__LIMIT];
  wuss_dialogue_action_t actions[2];
  wuss_info_row_t        row;
  filetype_t             type;
  wuss_window_t         *window;

  row.label = "Name";
  row.value = "";

  desc.handle    = filing_prompt_handle;
  desc.task_data = task;
  desc.name      = "Filing-Name";
  wuss_set_task_parent(task->wuss, task->delegate);
  rc = wuss_task_create(task->wuss, &desc, &task->prompt_task);
  wuss_set_task_parent(task->wuss, NULL);
  if (rc != result_OK)
    return rc;

  rc = filing_prompt_solve(task->wuss, &size, boxes);
  if (rc != result_OK)
    return rc;

  rc = wuss_dialogue_create(task->prompt_task, size, "Name", NULL, task,
                            &task->prompt);
  if (rc != result_OK)
    return rc;

  wuss_icon_spec_writable(&specs[FILING_PROMPT_FIELD],
                          boxes[FILING_ST_FIELD], "", FILING_PROMPT_LEN,
                          wuss_ICON_FLAGS_JUSTIFY_LEFT);
  wuss_icon_spec_action(&specs[FILING_PROMPT_CANCEL],
                        boxes[FILING_ST_CANCEL], "Cancel", 0);
  wuss_icon_spec_action(&specs[FILING_PROMPT_OK], boxes[FILING_ST_OK], "",
                        1);
  rc = wuss_icon_create_array(wuss_dialogue_window(task->prompt), specs,
                              FILING_PROMPT__LIMIT, task->prompt_icons);
  if (rc != result_OK)
    return rc;

  actions[0].icon = task->prompt_icons[FILING_PROMPT_CANCEL];
  actions[0].fn   = filing_prompt_cancel;
  actions[1].icon = task->prompt_icons[FILING_PROMPT_OK];
  actions[1].fn   = filing_prompt_ok;
  wuss_dialogue_set_cancel(task->prompt,
                           task->prompt_icons[FILING_PROMPT_CANCEL]);

  rc = wuss_dialogue_set_actions(task->prompt, actions, 2);
  if (rc != result_OK)
    return rc;

  /* filled for the selection as it shows */
  rc = wuss_info_create(task->prompt_task, "Info", &row, 1, &task->info);
  if (rc != result_OK)
    return rc;

  /* filled with the item's type and path as the menu opens */
  type = filetype_from_ext("");
  rc   = wuss_saveas_create(task->wuss, &type, NULL, filing_copy_save, task,
                            &task->copy);
  if (rc != result_OK)
    return rc;
  wuss_saveas_set_title(task->copy, "Copy as");
  rc = wuss_saveas_set_save_text(task->copy, "Copy");
  if (rc != result_OK)
    return rc;

  window = wuss_dialogue_window(task->prompt);
  task->menu_items[FILING_MENU_NEW_DIRECTORY].window  = window;
  wuss_saveas_attach(task->copy, &task->sel_menu_items[FILING_SEL_MENU_COPY]);
  task->sel_menu_items[FILING_SEL_MENU_RENAME].window   = window;
  task->sel_menu_items[FILING_SEL_MENU_FIND].window     = window;
  task->sel_menu_items[FILING_SEL_MENU_SET_TYPE].window = window;
  task->sel_menu_items[FILING_SEL_MENU_INFO].window     =
    wuss_info_window(task->info);

  return result_OK;
}

/* Fill the name box for row (a FILING_SEL_MENU_x row, or
 * FILING_PROMPT_NEW_DIRECTORY), acting on fw and its first selected item,
 * before it shows as that row's submenu. */
static result_t filing_prompt_fill(filing_task_t   *task,
                                   filing_window_t *fw,
                                   int              row)
{
  result_t               rc;
  const dirlist_entry_t *entry;
  const char            *title;
  const char            *verb;
  char                   text[FILING_PROMPT_LEN + 1];
  wuss_window_t         *win;

  entry = filing_first_selected(fw);

  task->prompt_row     = row;
  task->prompt_window  = fw->window;
  task->prompt_leaf[0] = '\0';
  /* Find searches a selected directory, else the window's */
  if (entry != NULL && row != FILING_PROMPT_NEW_DIRECTORY &&
      (row != FILING_SEL_MENU_FIND || entry->is_dir))
    snprintf(task->prompt_leaf, sizeof(task->prompt_leaf), "%s",
             entry->leaf);

  text[0] = '\0';
  switch (row)
  {
  case FILING_PROMPT_NEW_DIRECTORY:
    title = "New directory";
    verb  = "Create";
    snprintf(text, sizeof(text), "Directory");
    break;

  case FILING_SEL_MENU_RENAME:
    title = "Rename as";
    verb  = "Rename";
    snprintf(text, sizeof(text), "%s", task->prompt_leaf);
    break;

  case FILING_SEL_MENU_FIND:
    title = "Find";
    verb  = "Find";
    break;

  default: /* FILING_SEL_MENU_SET_TYPE */
    title = "Set type";
    verb  = "Set";
    if (entry == NULL)
      break;
    if (entry->type.ext != NULL && entry->type.ext[0] != '\0')
      snprintf(text, sizeof(text), "%s", entry->type.ext);
    else
      snprintf(text, sizeof(text), "&%03X", entry->type.riscos & 0xFFFu);
    break;
  }

  win = wuss_dialogue_window(task->prompt);
  wuss_window_set_title(win, title);

  rc = wuss_icon_set_text(win, task->prompt_icons[FILING_PROMPT_OK], verb);
  if (rc != result_OK)
    return rc;

  return wuss_icon_set_text(win, task->prompt_icons[FILING_PROMPT_FIELD],
                            text);
}

/* ----------------------------------------------------------------------- */

/* Fill types (capacity FILING_OPEN_WITH_TYPES) with the distinct filetypes of
 * the files selected in fw; directories are skipped. Returns their number,
 * or 0 if there are too many. */
static int filing_selected_types(const filing_window_t *fw,
                                 filetype_t            *types)
{
  int                    n;
  int                    i;
  const dirlist_entry_t *entry;

  n = 0;
  for (i = 0; i < dirlist_count(fw->listing); i++)
  {
    if (!wuss_gridview_is_selected(fw->gridview, i))
      continue;

    entry = dirlist_get(fw->listing, i);
    if (entry == NULL || entry->is_dir)
      continue;

    if (!filing_open_with_add_type(types, &n, entry->type))
      return 0;
  }

  return n;
}

/* fill the Open with submenu with a row for each app that can open every
 * file selected in fw, and shade its row when there is none */
static void filing_open_with_update(filing_task_t         *task,
                                    const filing_window_t *fw)
{
  filetype_t types[FILING_OPEN_WITH_TYPES];
  int        ntypes;
  int        n;

  ntypes = fw != NULL ? filing_selected_types(fw, types) : 0;
  n      = filing_open_with_fill(types, ntypes, task->open_with_items,
                                 &task->open_with_menu);

  wuss_menu_disable_item_live(task->menu_handle, &task->sel_menu,
                              FILING_SEL_MENU_OPEN_WITH, n == 0);
}

/* open every file selected in fw in the app on Open with's row */
static void filing_open_with(filing_task_t         *task,
                             const filing_window_t *fw,
                             int                    row)
{
  const char            *name;
  int                    i;
  const dirlist_entry_t *entry;
  char                   path[DPTLIB_MAXPATH];

  if (g.open_with == NULL || row < 0 ||
      row >= task->open_with_menu.nitems)
    return;

  name = task->open_with_items[row].text;
  for (i = 0; i < dirlist_count(fw->listing); i++)
  {
    if (!wuss_gridview_is_selected(fw->gridview, i))
      continue;

    entry = dirlist_get(fw->listing, i);
    if (entry == NULL || entry->is_dir ||
        !path_join(fw->path, entry->leaf, path, sizeof(path)))
      continue;

    (void) g.open_with(name, path);
  }
}

/* set which rows apply to the window the menu was opened over, from its
 * listing and selection. Called as the menu opens and again after a pick that
 * leaves it open (ADJUST) and changes the selection. */
static void filing_menu_update(filing_task_t *task)
{
  filing_window_t       *fw;
  char                   parent[DPTLIB_MAXPATH];
  int                    count;
  int                    selected;
  int                    mode;
  int                    sort;
  const dirlist_entry_t *first;
  unsigned int           access;
  char                   path[DPTLIB_MAXPATH];
  char                   help[DPTLIB_MAXPATH];
  filetype_t             help_type;
  int                    i;

  fw       = filing_find_by_window(task, task->menu_window);
  count    = fw != NULL ? dirlist_count(fw->listing) : 0;
  selected = fw != NULL ? wuss_gridview_selected_count(fw->gridview) : 0;
  mode     = fw != NULL ? (int) wuss_gridview_get_mode(fw->gridview) : -1;
  sort     = fw != NULL ? FILING_DISPLAY_SORT_NAME + (int) fw->sort : -1;
  first    = selected > 0 ? filing_first_selected(fw) : NULL;

  /* the Access ticks show the first selected item's bits */
  access = 0;
  if (first != NULL &&
      path_join(fw->path, first->leaf, path, sizeof(path)) &&
      fileops_get_access(path, &access) != result_OK)
    access = 0;

  filing_label_selection(task, fw, selected);
  filing_menu_enable(task, FILING_MENU_DISPLAY, fw != NULL);
  /* tick the mode and the sort order */
  for (i = 0; i < FILING_DISPLAY__LIMIT; i++)
    wuss_menu_tick_item_live(task->menu_handle, &task->display_menu, i,
                             i == mode || i == sort);
  filing_menu_enable(task, FILING_MENU_SELECTION, selected > 0);
  filing_open_with_update(task, fw);
  /* rows that act on one item, or that name one */
  wuss_menu_disable_item_live(task->menu_handle, &task->sel_menu,
                              FILING_SEL_MENU_COPY, selected != 1);
  wuss_menu_disable_item_live(task->menu_handle, &task->sel_menu,
                              FILING_SEL_MENU_RENAME, selected != 1);
  wuss_menu_disable_item_live(task->menu_handle, &task->sel_menu,
                              FILING_SEL_MENU_HELP,
                              selected != 1 ||
                              !filing_help_path(fw, first, help, &help_type));
  wuss_menu_disable_item_live(task->menu_handle, &task->sel_menu,
                              FILING_SEL_MENU_INFO, selected != 1);
  /* filled now, not on PRE_SHOW: wuss places the box by its size before
   * PRE_SHOW, so a box that grows there runs off the screen */
  if (selected == 1 && task->info != NULL)
    (void) filing_info_fill(task, fw);
  if (selected == 1 && task->copy != NULL)
    filing_copy_fill(task, fw, first);
  wuss_menu_disable_item_live(task->menu_handle, &task->sel_menu,
                              FILING_SEL_MENU_SET_TYPE,
                              selected != 1 || first == NULL || first->is_dir);
  for (i = 0; i < FILING_ACCESS__LIMIT; i++)
    wuss_menu_tick_item_live(task->menu_handle, &task->access_menu, i,
                             (access & g_filing_access_bit[i]) != 0);
  for (i = 0; i < FILING_OPTIONS__LIMIT; i++)
    wuss_menu_tick_item_live(task->menu_handle, &task->options_menu, i,
                             (task->options & (1u << i)) != 0);
  /* Newer only narrows Force */
  wuss_menu_disable_item_live(task->menu_handle, &task->options_menu,
                              FILING_OPTIONS_NEWER,
                              !(task->options & (1u << FILING_OPTIONS_FORCE)));
  filing_menu_enable(task, FILING_MENU_SELECT_ALL, selected < count);
  filing_menu_enable(task, FILING_MENU_CLEAR_SELECTION, selected > 0);
  filing_menu_enable(task, FILING_MENU_NEW_DIRECTORY, fw != NULL);
  filing_menu_enable(task, FILING_MENU_OPEN_PARENT,
                    fw != NULL &&
                    path_parent(fw->path, parent, sizeof(parent)));
  filing_menu_enable(task, FILING_MENU_REFRESH, fw != NULL);
#ifdef __EMSCRIPTEN__
  filing_menu_enable(task, FILING_MENU_DOWNLOAD,
                    fw != NULL && filing_download_selection(fw, 0) > 0);
#endif
}

/* the menu's Refresh: show what is in fw's directory now. Its selection goes,
 * as items may have moved. */
static void filing_refresh(filing_task_t *task, filing_window_t *fw)
{
  result_t rc;

  errno = 0;
  rc = filing_rescan(fw);
  if (rc != result_OK)
  {
    filing_report(task, NULL, "Cannot refresh '%s': %s", path_leaf(fw->path),
                  filing_why(rc));
    return;
  }

  wuss_gridview_clear_selection(fw->gridview);
  filing_menu_update(task);
}

/* Set the icon bar menu's label and shading from the windows, for the next
 * open and in place on any level now open, as an ADJUST pick leaves the menu
 * open. Close all and Hide have nothing to do with no windows. */
static void filing_ib_menu_update(filing_task_t *task)
{
  int none;

  (void) filing_hidden(task);

  none = !wuss_task_has_windows(task->delegate);
  wuss_menu_disable_item_live(task->menu_handle, &task->ib_menu,
                              FILING_IB_MENU_CLOSE_ALL, none);
  wuss_menu_disable_item_live(task->menu_handle, &task->ib_menu,
                              FILING_IB_MENU_HIDE, none);
}

static result_t filing_iconbar_menu_open(filing_task_t *task)
{
  const wuss_proginfo_desc_t desc =
    TASK_PROGINFO_DESC("Filing", "Directory display and file save target",
                       wuss_task_iconpool_find(task->delegate, "app_filing"));

  task->ib_menu_items[FILING_IB_MENU_INFO].window =
    wuss_proginfo_window(task->delegate, &desc);
  filing_ib_menu_update(task);

  return wuss_iconbar_open_menu(task->delegate, &task->ib_menu,
                                &task->menu_handle);
}

/* A shortcut picked a row that opens a window (row: a FILING_SEL_MENU_x row,
 * or FILING_PROMPT_NEW_DIRECTORY). Show that window on its own, centred on
 * the pointer, as a menu leaf would. filing_menu_update has already filled
 * the Copy and Info boxes. */
static result_t filing_row_window_open(filing_task_t   *task,
                                       filing_window_t *fw,
                                       int              row)
{
  result_t       rc;
  wuss_window_t *window;
  box_t          content;
  point_t        at;

  /* the shared Save As must show this task's copy */
  if (row == FILING_SEL_MENU_COPY)
    return wuss_saveas_open(task->copy);

  if (row == FILING_PROMPT_NEW_DIRECTORY)
    window = task->menu_items[FILING_MENU_NEW_DIRECTORY].window;
  else
    window = task->sel_menu_items[row].window;

  if (window == wuss_dialogue_window(task->prompt))
  {
    rc = filing_prompt_fill(task, fw, row);
    if (rc != result_OK)
      return rc;
  }

  wuss_window_get_content_bounds(window, &content);
  wuss_get_pointer(task->wuss, &at);
  at.x -= (content.x1 - content.x0) / 2;
  at.y -= (content.y1 - content.y0) / 2;

  return wuss_menu_open_window(task->delegate, window, at,
                               &task->menu_handle);
}

/* Turn a second key for a menu row into the key its label shows: Ctrl-D
 * into Insert (New directory), Ctrl-X into Delete and Backspace into F1
 * (Help). */
static void filing_key_alias(wuss_event_t *key)
{
  int code;
  int ctrl;

  code = key->data.key.code;
  ctrl = (key->data.key.modifiers & wuss_KEY_MOD_CTRL) != 0;

  if (key->data.key.modifiers & (wuss_KEY_MOD_ALT | wuss_KEY_MOD_SHIFT))
    return;

  if (ctrl && (code == 'd' || code == 'D'))
    code = wuss_KEY_INSERT;
  else if (ctrl && (code == 'x' || code == 'X'))
    code = wuss_KEY_DELETE;
  else if (!ctrl && code == wuss_KEY_BACKSPACE)
    code = wuss_KEY_F1;
  else
    return;

  key->data.key.code      = code;
  key->data.key.modifiers = wuss_KEY_MOD_NONE;
}

static result_t filing_menu_open(filing_task_t *task, wuss_window_t *window)
{
  result_t rc;

  if (task->prompt == NULL)
  {
    rc = filing_prompt_create(task); /* the windows some rows open */
    if (rc != result_OK)
      return rc;
  }

  task->menu_window = window;
  filing_menu_update(task);

  return wuss_menu_open_at_pointer(task->delegate, &task->menu,
                                   &task->menu_handle);
}

/* validates the dropped leafname and, on success, fills 'path' (capacity
 * DPTLIB_MAXPATH) with dir plus that leaf. returns result_OK, or a code
 * describing why the save cannot proceed (bad leafname, or the resulting
 * path too long) -- either way the caller must not acknowledge the
 * DataSave, so the transfer bounces. */
static result_t filing_build_save_path(const char *dir,
                                       const char *leaf,
                                       char       *path,
                                       size_t      cap)
{
  if (!path_leaf_valid(leaf))
    return result_BAD_ARG;

  if (!path_join(dir, leaf, path, cap))
    return result_BAD_ARG;

  return result_OK;
}

static result_t filing_message(filing_task_t      *task,
                               wuss_window_t      *window,
                               const wuss_event_t *event)
{
  const wuss_message_t *msg;
  filing_window_t      *fw;

  msg = event->data.message;

  if (msg->action == wuss_MESSAGE_FILER_OPEN_DIR)
    return filing_open_path(task, (const char *) msg->data, NULL, 0);

  if (msg->action == wuss_MESSAGE_DATA_SAVE)
  {
    const wuss_data_save_t *payload;
    const char             *dir;
    wuss_data_save_ack_t    ack;

    /* a save to the icon bar icon goes to the root, as RISC OS */
    if (msg->icon != NULL && msg->icon == task->iconbar_icon)
    {
      dir = filing_root();
    }
    else
    {
      fw = filing_find_by_window(task, window);
      if (fw == NULL)
        return result_OK; /* not one of ours; leave it to bounce */
      dir = fw->path;
    }

    payload = (const wuss_data_save_t *) msg->data;
    if (filing_build_save_path(dir, payload->leafname, ack.path,
                               sizeof(ack.path)) != result_OK)
      return result_OK; /* invalid leaf or path too long: never
                         * acknowledged, so the send bounces naturally */

    ack.unsafe = 0;
    (void) wuss_send(task->delegate, payload->reply_window,
                     wuss_MESSAGE_DATA_SAVE_ACK, &ack, sizeof(ack),
                     msg->my_ref);
    return result_OK;
  }

  if (msg->action == wuss_MESSAGE_DATA_LOAD)
  {
    const char *dir;
    char        canon[DPTLIB_MAXPATH];

    dir = filing_drop_dir(task, window, msg->icon, canon);
    if (dir == NULL)
      return result_OK;

    /* no state is kept between DataSaveAck and this DataLoad: the path tells
     * a finished save from a file to copy. A failed copy is left to bounce */
    if (filing_load(task, (const char *) msg->data, dir) == result_OK)
      (void) wuss_acknowledge(task->delegate, msg);
    return result_OK;
  }

  /* an ADJUST-drag's transfer completed: close the window it came from, if
   * it is still open */
  if (msg->action == wuss_MESSAGE_DATA_LOAD_ACK && task->load_ref != 0 &&
      msg->your_ref == task->load_ref)
  {
    fw = filing_find_by_window(task, task->load_close);
    task->load_ref   = 0;
    task->load_close = NULL;
    if (fw != NULL)
      return wuss_window_try_close(fw->window);
  }

  return result_OK;
}

result_t filing_handle(wuss_window_t      *window,
                       const wuss_event_t *event,
                       void               *task_data)
{
  result_t       rc;
  filing_task_t *task;

  task = task_data;

  switch (event->kind)
  {
  case wuss_EVENT_REDRAW:
  case wuss_EVENT_MOUSE:
  case wuss_EVENT_OPEN:
  case wuss_EVENT_PALETTE:
  case wuss_EVENT_POINTER_EXIT:
  case wuss_EVENT_RELAYOUT:
  {
    filing_window_t *fw;

    rc = result_OK;
    fw = filing_find_by_window(task, window);
    if (fw != NULL)
      (void) wuss_gridview_handle_event(fw->gridview, event, &rc);
    if (rc == result_OK && event->kind == wuss_EVENT_MOUSE &&
        (event->data.mouse.action == wuss_MOUSE_DOWN) &&
        (event->data.mouse.button & wuss_BUTTON_MENU))
      return filing_menu_open(task, window);
    return rc;
  }

  case wuss_EVENT_ICON:
  {
    filing_window_t *fw;

    if (window != NULL)
      return result_OK; /* not the icon bar icon */
    if (event->data.iconbar_icon.button & wuss_BUTTON_MENU) /* opens on press */
      return event->data.iconbar_icon.action == wuss_MOUSE_DOWN ?
             filing_iconbar_menu_open(task) : result_OK;
    if (event->data.iconbar_icon.action != wuss_MOUSE_UP)
      return result_OK;
    if (filing_hidden(task)) /* the click only reveals; it opens nothing new */
      return filing_set_hidden(task, 0);
    if ((event->data.iconbar_icon.button & wuss_BUTTON_SELECT) == 0)
      return result_OK;
    /* as the RISC OS Filer: open the root, or bring it forward, whatever
     * other directory displays are open. With the root already in front,
     * bring every display forward. */
    fw = filing_find_root(task);
    if (fw != NULL && wuss_window_is_front(fw->window))
    {
      (void) wuss_task_front(task->delegate);
      return result_OK;
    }
    rc = filing_open_path(task, filing_root(), NULL, 0);
    if (rc == result_OK) /* focus the root's window */
      (void) wuss_task_focus_front(task->delegate);
    return rc;
  }

  case wuss_EVENT_MENU_SELECT:
  {
    filing_window_t *fw;
    char             parent[DPTLIB_MAXPATH];

    if (event->data.menu_select.menu == &task->ib_menu)
    {
      if (event->data.menu_select.index == FILING_IB_MENU_OPEN_ROOT)
        return filing_open_path(task, filing_root(), NULL, 0);
#ifdef __EMSCRIPTEN__
      if (event->data.menu_select.index == FILING_IB_MENU_OPEN_FILEDROP)
        return filing_open_path(task, "/tmp/filedrop", NULL, 0);
#endif
      if (event->data.menu_select.index == FILING_IB_MENU_CLOSE_ALL)
      {
        int i;

        for (i = 0; i < task->nwindows; i++)
          if (task->windows[i].window != NULL)
            (void) wuss_window_try_close(task->windows[i].window);
        filing_ib_menu_update(task);
        return result_OK;
      }
      if (event->data.menu_select.index == FILING_IB_MENU_HIDE)
      {
        return filing_set_hidden(task, !filing_hidden(task));
      }
      return result_OK;
    }
    if (event->data.menu_select.menu == &task->options_menu)
    {
      task->options ^= 1u << event->data.menu_select.index;
      filing_menu_update(task);
      return result_OK;
    }
    fw = filing_find_by_window(task, task->menu_window);
    if (event->data.menu_select.menu == &task->access_menu)
    {
      if (fw != NULL)
      {
        filing_selection_op(task, fw, FILING_SEL_MENU_ACCESS,
                            g_filing_access_bit[event->data.menu_select.index]);
        filing_menu_update(task);
      }
      return result_OK;
    }
    if (event->data.menu_select.menu == &task->open_with_menu)
    {
      if (fw != NULL)
        filing_open_with(task, fw, event->data.menu_select.index);
      return result_OK;
    }
    if (event->data.menu_select.menu == &task->sel_menu)
    {
      if (fw == NULL)
        return result_OK;

      switch (event->data.menu_select.index)
      {
      case FILING_SEL_MENU_DELETE:
      case FILING_SEL_MENU_STAMP:
        filing_confirm(task, fw, event->data.menu_select.index);
        break;

      case FILING_SEL_MENU_COUNT:
        filing_selection_op(task, fw, FILING_SEL_MENU_COUNT, 0);
        break;

      case FILING_SEL_MENU_HELP:
        filing_show_help(task, fw);
        break;

      case FILING_SEL_MENU_COPY:
      case FILING_SEL_MENU_RENAME:
      case FILING_SEL_MENU_INFO:
      case FILING_SEL_MENU_FIND:
      case FILING_SEL_MENU_SET_TYPE:
        /* only a shortcut picks a window row; a click opens it */
        return filing_row_window_open(task, fw,
                                      event->data.menu_select.index);

      default:
        break;
      }
      filing_menu_update(task);
      return result_OK;
    }
    if (event->data.menu_select.menu == &task->display_menu &&
        event->data.menu_select.index < FILING_DISPLAY_SORT_NAME)
    {
      fw = filing_find_by_window(task, task->menu_window);
      if (fw != NULL)
      {
        /* rows are in wuss_gridview_mode_t order */
        wuss_gridview_set_mode(fw->gridview, (wuss_gridview_mode_t)
                               event->data.menu_select.index);
        wuss_gridview_fit_window(fw->gridview, FILING_COLUMNS,
                                 FILING_MAX_ROWS, NULL);
        filing_menu_update(task);
      }
      return result_OK;
    }
    if (event->data.menu_select.menu == &task->display_menu)
    {
      fw = filing_find_by_window(task, task->menu_window);
      if (fw != NULL)
      {
        /* rows are in dirlist_sort_t order. Selection is by index, so it
         * would land on other items. */
        fw->sort = (dirlist_sort_t) (event->data.menu_select.index -
                                     FILING_DISPLAY_SORT_NAME);
        dirlist_sort(fw->listing, fw->sort);
        wuss_gridview_clear_selection(fw->gridview);
        wuss_window_invalidate_visible(fw->window);
        filing_menu_update(task);
      }
      return result_OK;
    }
    if (event->data.menu_select.menu != &task->menu)
      return result_OK;

    switch (event->data.menu_select.index)
    {
    case FILING_MENU_SELECT_ALL:
      if (fw != NULL)
      {
        wuss_gridview_select_all(fw->gridview);
        filing_menu_update(task);
      }
      return result_OK;

    case FILING_MENU_CLEAR_SELECTION:
      if (fw != NULL)
      {
        wuss_gridview_clear_selection(fw->gridview);
        filing_menu_update(task);
      }
      return result_OK;

    case FILING_MENU_NEW_DIRECTORY: /* only a shortcut picks it */
      if (fw != NULL)
        return filing_row_window_open(task, fw, FILING_PROMPT_NEW_DIRECTORY);
      return result_OK;

    case FILING_MENU_OPEN_PARENT:
      if (fw != NULL && path_parent(fw->path, parent, sizeof(parent)))
        return filing_open_path(task, parent, fw->window, 0);
      return result_OK;

    case FILING_MENU_REFRESH:
      if (fw != NULL)
        filing_refresh(task, fw);
      return result_OK;

#ifdef __EMSCRIPTEN__
    case FILING_MENU_DOWNLOAD:
      if (fw != NULL)
        (void) filing_download_selection(fw, 1);
      return result_OK;
#endif

    default:
      return result_OK;
    }
  }

  case wuss_EVENT_PRE_SHOW:
  {
    result_t rc;

    if (window == task->ib_menu_items[FILING_IB_MENU_INFO].window)
      rc = wuss_proginfo_handle_pre_show(task->delegate);
    else
      rc = result_OK;
    if (rc != result_OK || event->data.pre_show.handle == NULL)
      return rc;

    return wuss_menu_open_window_now(event->data.pre_show.handle,
                                     event->data.pre_show.index);
  }

  case wuss_EVENT_MENU_CLOSED:
  {
    int i;

    /* MENU_CLOSED calls no activate, so nothing to fail */
    task->menu_handle = NULL;
    for (i = 0; i < task->nwindows; i++)
    {
      if (task->windows[i].gridview != NULL)
        (void) wuss_gridview_handle_event(task->windows[i].gridview, event,
                                          &rc);
    }

    return result_OK;
  }

  case wuss_EVENT_MESSAGE:
    return filing_message(task, window, event);

  case wuss_EVENT_MESSAGE_BOUNCED:
    filing_open_bounced(task, event->data.message);
    return result_OK;

  case wuss_EVENT_DRAG_END:
    filing_drop(task, window, event);
    return result_OK;

  case wuss_EVENT_CLOSE_ADJUST:
  {
    filing_window_t *fw;
    int              keep;
    char             parent[DPTLIB_MAXPATH];

    /* as RISC OS: open the parent in this viewer's place and close this one
     * -- or, with Shift held, cascade the parent and keep this one. The
     * close frees fw's slot, so fw is not used after it. */
    fw = filing_find_by_window(task, window);
    if (fw == NULL)
      return result_OK;

    keep = (event->data.close_adjust.modifiers & wuss_KEY_MOD_SHIFT) != 0;
    if (path_parent(fw->path, parent, sizeof(parent)))
      (void) filing_open_path(task, parent, fw->window, !keep);
    if (!keep)
      return wuss_window_try_close(window);
    return result_OK;
  }

  case wuss_EVENT_CLOSE:
  {
    filing_window_t *fw;

    fw = filing_find_by_window(task, window);
    if (fw == NULL)
      return result_OK;

    /* a drag from the window ends with it, and no DRAG_END comes */
    if (window == task->drag_from)
      task->drag_path[0] = '\0';

    wuss_gridview_destroy(fw->gridview);
    dirlist_destroy(fw->listing);

    /* Free the slot in place: moving another into it would leave that one's
     * gridview opaque pointing at its old address. */
    fw->window   = NULL;
    fw->gridview = NULL;
    fw->listing  = NULL;

    filing_invalidate_parent(task, fw->path);
    return result_OK;
  }

  case wuss_EVENT_IDLE:
  {
    int i;

    /* a rubber band scrolls its window while held outside it; IDLE calls no
     * activate, so nothing to fail */
    for (i = 0; i < task->nwindows; i++)
    {
      if (task->windows[i].gridview != NULL)
        (void) wuss_gridview_handle_event(task->windows[i].gridview, event,
                                          &rc);
    }

    filing_drag_tick(task);

    return result_OK;
  }

  case wuss_EVENT_QUIT:
    wuss_proginfo_destroy(task->delegate);
    filing_destroy(task);
    return result_OK;

  case wuss_EVENT_KEY:
  {
    filing_window_t *fw;
    wuss_event_t     key;

    fw = filing_find_by_window(task, window);
    if (fw != NULL && wuss_gridview_handle_event(fw->gridview, event, &rc))
    {
      filing_menu_update(task); /* an arrow or Return moves the selection */
      return rc;
    }

    if (fw != NULL && task_scroll_key(fw->window, event))
      return result_OK;

    if (task->prompt == NULL)
    {
      rc = filing_prompt_create(task); /* the windows some shortcuts open */
      if (rc != result_OK)
        return rc;
    }

    task->menu_window = window;
    filing_menu_update(task);
    key = *event;
    filing_key_alias(&key);
    return wuss_menu_dispatch_shortcut(task->delegate, &task->menu, &key);
  }

  default:
    return result_OK;
  }
}

#endif /* WUSS_APP && WUSS_ICONBAR */
