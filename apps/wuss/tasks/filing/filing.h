/* wuss/tasks/filing/filing.h -- directory display / drag-save target task */

#ifndef TASKS_FILING_H
#define TASKS_FILING_H

#if defined(WUSS_APP) && defined(WUSS_ICONBAR)

#include "base/result.h"
#include "framebuf/bitmap.h"
#include "io/dirlist.h"
#include "io/filetype.h"
#include "io/path.h"
#include "wuss/component/dialogue.h"
#include "wuss/component/info.h"
#include "wuss/component/saveas.h"
#include "wuss/gadget/gridview.h"
#include "wuss/iconbar.h"
#include "wuss/menu.h"
#include "wuss/window.h"

/* ponytail: fixed cap on the number of directory windows open at once, so
 * filing_task_t can hold them inline with no malloc bookkeeping. Raise it if
 * this ever feels cramped. */
#define FILING_MAX_WINDOWS 16

/* Filer menu rows, which act on the window the menu was opened over, laid
 * out as the RISC OS Filer's. Download only exists in the browser build, where
 * saved files otherwise stay trapped in Emscripten's in-memory filesystem. */
enum
{
  FILING_MENU_DISPLAY,
  FILING_MENU_SELECTION, /* "File 'x'", "Dir. 'x'" or "Selection" */
  FILING_MENU_SELECT_ALL,
  FILING_MENU_CLEAR_SELECTION,
  FILING_MENU_OPTIONS,
  FILING_MENU_NEW_DIRECTORY,
  FILING_MENU_OPEN_PARENT,
  FILING_MENU_REFRESH,
#ifdef __EMSCRIPTEN__
  FILING_MENU_DOWNLOAD,
#endif
  FILING_MENU__LIMIT
};

/* rows of the submenu on FILING_MENU_DISPLAY: the modes, in
 * wuss_gridview_mode_t order, then the sort orders */
enum
{
  FILING_DISPLAY_LARGE,
  FILING_DISPLAY_SMALL,
  FILING_DISPLAY_FULL,
  FILING_DISPLAY_SORT_NAME, /* sort orders, in dirlist_sort_t order */
  FILING_DISPLAY_SORT_TYPE,
  FILING_DISPLAY_SORT_SIZE,
  FILING_DISPLAY_SORT_DATE,
  FILING_DISPLAY__LIMIT
};

/* rows of the submenu on FILING_MENU_SELECTION, which act on the selection */
enum
{
  FILING_SEL_MENU_OPEN_WITH,
  FILING_SEL_MENU_COPY,
  FILING_SEL_MENU_RENAME,
  FILING_SEL_MENU_DELETE,
  FILING_SEL_MENU_ACCESS,
  FILING_SEL_MENU_COUNT,
  FILING_SEL_MENU_HELP,
  FILING_SEL_MENU_INFO,
  FILING_SEL_MENU_FIND,
  FILING_SEL_MENU_SET_TYPE,
  FILING_SEL_MENU_STAMP,
  FILING_SEL_MENU__LIMIT
};

/* rows of the submenu on FILING_SEL_MENU_ACCESS: each toggles one access bit
 * on every selected item, ticked as the first selected item has it */
enum
{
  FILING_ACCESS_LOCKED, /* RISC OS only */
  FILING_ACCESS_OWNER_READ,
  FILING_ACCESS_OWNER_WRITE,
  FILING_ACCESS_PUBLIC_READ,
  FILING_ACCESS_PUBLIC_WRITE,
  FILING_ACCESS__LIMIT
};

/* rows of the submenu on FILING_MENU_OPTIONS: task-wide toggles, each kept as
 * its row's tick. Confirm all asks before Delete and Stamp, Confirm deletes
 * before Delete. Verbose is kept for a future feature and does nothing yet:
 * no completion box. Force lets Copy replace, and Newer then replaces only
 * older files. Faster has no meaning here and stays shaded. */
enum
{
  FILING_OPTIONS_CONFIRM_ALL,
  FILING_OPTIONS_CONFIRM_DELETES,
  FILING_OPTIONS_VERBOSE,
  FILING_OPTIONS_FORCE,
  FILING_OPTIONS_NEWER,
  FILING_OPTIONS_FASTER,
  FILING_OPTIONS__LIMIT
};

/* icon bar menu rows */
enum
{
  FILING_IB_MENU_INFO,
  FILING_IB_MENU_OPEN_ROOT,
#ifdef __EMSCRIPTEN__
  FILING_IB_MENU_OPEN_FILEDROP,
#endif
  FILING_IB_MENU_CLOSE_ALL,
  FILING_IB_MENU_HIDE,
  FILING_IB_MENU__LIMIT
};

/* Set the directory a Filer's icon bar icon/System menu row opens, applied
 * the next time a Filer task is created (see filing_create). Not retroactive:
 * a Filer already running keeps the windows it has open. Call before
 * spawning the first Filer; the default is "." (the current directory), or
 * "/" when built for Emscripten.
 *
 * \param[in] root Directory path; copied. NULL restores the default. */
void filing_set_root(const char *root);

/* The directory that Filer's "Open root" opens: the filing_set_root path, or
 * the default.
 *
 * \return Directory path. Valid until the next filing_set_root. */
const char *filing_root(void);

/* Start the app that opens files of type, for a DataOpen nobody claimed.
 * Returns result_OK once the app is installed, or result_NOT_FOUND if no app
 * opens that type. */
typedef result_t (*filing_run_fn_t)(filetype_t type);

/* Set the function a Filer calls when the DataOpen for a double-clicked file
 * bounces: the RISC OS Alias$@RunType_XXX equivalent. With none set, or if
 * it fails, the Filer reports that no application opens the file's type.
 *
 * \param[in] fn Run function, or NULL for none. */
void filing_set_run_fn(filing_run_fn_t fn);

/* Fill names (capacity max) with the names of the apps that can open files
 * of type: first those that list the type, in name order, then those that
 * take any type. Sets *nspecific to the number of the former, and *dflt to
 * the app that a double-click opens the type with (one of names), or NULL
 * if there is none. Returns the number of names. */
typedef int (*filing_editors_fn_t)(filetype_t   type,
                                   const char **names,
                                   int          max,
                                   int         *nspecific,
                                   const char **dflt);

/* Open the file at path in a new instance of the app called name, starting
 * the app first if need be. */
typedef result_t (*filing_open_with_fn_t)(const char *name,
                                          const char *path);

/* Set the functions behind the Selection menu's "Open with" submenu. With
 * none set, the row stays shaded.
 *
 * \param[in] editors Lists the apps for a filetype, or NULL for none.
 * \param[in] open    Opens a file in a named app, or NULL for none. */
void filing_set_open_with_fns(filing_editors_fn_t   editors,
                              filing_open_with_fn_t open);

/* The pointer for a drag of an item over window, which is another task's:
 * wuss_POINTER_SHAPE_COPY if it takes the item, wuss_POINTER_SHAPE_NO_ENTRY if
 * it does not, or wuss_POINTER_SHAPE_ARROW, for a plain grab, if that is not
 * known. type is the item's filetype, for a file. */
typedef wuss_pointer_shape_t (*filing_drop_shape_fn_t)(const wuss_window_t *window,
                                                       filetype_t type,
                                                       int        is_dir);

/* Set the function a Filer calls during a drag over other tasks' windows.
 * With none set, the pointer stays a grab there.
 *
 * \param[in] fn Drop shape function, or NULL for none. */
void filing_set_drop_shape_fn(filing_drop_shape_fn_t fn);

/* Whether the installed Filer takes a drop on window, the window under the
 * pointer: it is a directory window, or the icon bar with the pointer over the
 * Filer's icon. */
int filing_takes_drop(const wuss_window_t *window);

/* The pointer for another task's drag of the item at path over window, the
 * window under the pointer. A drop sends a wuss_MESSAGE_DATA_LOAD, which
 * copies the item into the window's directory, or into the root for the icon
 * bar icon: wuss_POINTER_SHAPE_COPY, or wuss_POINTER_SHAPE_NO_ENTRY if the
 * item is already there or is a directory that would go inside itself. It is
 * wuss_POINTER_SHAPE_ARROW where filing_takes_drop is 0. */
wuss_pointer_shape_t filing_load_shape(const wuss_window_t *window,
                                       const char          *path);

/* The most rows the "Open with" submenu shows */
#define FILING_OPEN_WITH_MAX 16

/* The apps that can open files of every one of the ntypes types, as the
 * editors function lists them for one type, in names (capacity
 * FILING_OPEN_WITH_MAX). When every type has the same default app, that app
 * comes first and *ndefault is 1; otherwise *ndefault is 0. Sets *nspecific
 * to the number of apps that list a type (the default included), ahead of
 * those that take any. Returns the number of names: 0 when ntypes is 0 or
 * there is no editors function. Exposed for the tests.
 *
 * \param[in]  types     Filetypes; repeats are allowed.
 * \param[in]  ntypes    Number of types.
 * \param[out] names     The apps' names.
 * \param[out] nspecific Number of names that list a type.
 * \param[out] ndefault  1 if names[0] is the default app, else 0.
 * \return Number of names. */
int filing_editors_common(const filetype_t *types,
                          int               ntypes,
                          const char      **names,
                          int              *nspecific,
                          int              *ndefault);

/* ponytail: a selection of more distinct filetypes than this shades Open
 * with. Raise it if that ever bites */
#define FILING_OPEN_WITH_TYPES 16

/* Add type to the *ntypes distinct types in types (capacity
 * FILING_OPEN_WITH_TYPES), if it is not there yet. Returns 0 if types is
 * full, else 1. */
int filing_open_with_add_type(filetype_t *types,
                              int        *ntypes,
                              filetype_t  type);

/* Fill items (capacity FILING_OPEN_WITH_MAX), the rows of the "Open with"
 * submenu menu, with the apps that can open every one of the ntypes types.
 * Each row's text is the app's name. Dividers set the default app (first)
 * and the apps that take any type (last) apart from the rest. Returns the
 * number of rows. */
int filing_open_with_fill(const filetype_t *types,
                          int               ntypes,
                          wuss_menu_item_t *items,
                          wuss_menu_t      *menu);

/* window D's task: a RISC OS-style Filer. A System menu row and an icon bar
 * icon both open (or, if already open, bring to the front) a window on the
 * root directory (see filing_set_root); each subsequent window is opened by
 * double-clicking a directory entry in an existing window, one window per
 * path, never duplicated. Double-clicking a file broadcasts a recorded
 * wuss_MESSAGE_DATA_OPEN (see wuss_data_open_t) for a running app to claim;
 * if it bounces, the Filer starts the app for the file's type through the
 * run function (see filing_set_run_fn) and broadcasts it once more, then
 * reports an error if that bounces too. A double ADJUST click on a file also
 * closes its window, as for a directory. Dragging an
 * item out of a window starts a core drag. When it ends over another Filer
 * window the item is copied into that directory, or with Shift held moved;
 * a selected item takes the rest of the selection with it, and an ADJUST
 * drag closes the window it came from. The icon bar icon takes drops for the
 * root directory in the same way, whether or not its window is open.
 * When a file's drag ends over a window of another task, the Filer sends
 * that window a wuss_MESSAGE_DATA_LOAD whose payload is the file's full path
 * as a NUL-terminated string.
 *
 * Every window is a wuss_gridview_t over an io/dirlist listing of its
 * directory, titled with the directory's full path. As a DataSave drop
 * target (see wuss/message.h) it validates the dropped leafname, treats an
 * over-long resulting path as an error, overwrites an existing file of the
 * same name silently, and rescans its listing on DataLoad and whenever a
 * window opens. A DataLoad of an item from elsewhere, such as a pin, copies
 * it into the directory, as a drag between windows does. The drop point
 * within the window is ignored, so a file always lands in that window's own
 * directory regardless of where it was dropped. */
typedef struct filing_task filing_task_t;

typedef struct filing_window
{
  filing_task_t    *owner; /* for the shared glyphs, from wuss_gridview's
                           * opaque callbacks (filing_item/filing_activate) */
  wuss_window_t   *window;
  wuss_gridview_t *gridview;
  dirlist_t       *listing;
  dirlist_sort_t   sort;
  char             path[DPTLIB_MAXPATH];
  /* filing_item's info strings for wuss_GRIDVIEW_FULL, each valid until its
   * next call */
  char             size_text[16];
  char             type_text[8];
  char             date_text[24];
}
filing_window_t;

struct filing_task
{
  wuss_t                *wuss;
  wuss_task_t           *delegate;
  wuss_iconbar_icon_t   *iconbar_icon;

  filing_window_t         windows[FILING_MAX_WINDOWS];

  const bitmap_t        *glyph_directory; /* borrowed from the icon pool */
  const bitmap_t        *glyph_directory_open; /* for a directory with a
                                                * window open on it */

  char                   drag_path[DPTLIB_MAXPATH]; /* file being dragged,
                                       * or "" */
  wuss_window_t         *drag_from; /* window drag_path is dragged from */
  filetype_t             drag_type; /* of the file at drag_path */
  int                    drag_is_dir; /* non-zero if drag_path is a directory */
  wuss_window_t         *load_close; /* window to close once load_ref is
                                      * acknowledged */

  wuss_menu_handle_t     menu_handle;
  wuss_window_t         *menu_window; /* Filer window the menu was opened
                                       * over, or NULL */
  wuss_menu_item_t       menu_items[FILING_MENU__LIMIT];
  wuss_menu_t            menu;
  wuss_menu_item_t       display_menu_items[FILING_DISPLAY__LIMIT];
  wuss_menu_t            display_menu;
  wuss_menu_item_t       options_menu_items[FILING_OPTIONS__LIMIT];
  wuss_menu_t            options_menu;
  char                   sel_text[64]; /* FILING_MENU_SELECTION's label */
  wuss_menu_item_t       sel_menu_items[FILING_SEL_MENU__LIMIT];
  wuss_menu_t            sel_menu;
  wuss_menu_item_t       ib_menu_items[FILING_IB_MENU__LIMIT];
  wuss_menu_t            ib_menu;

  wuss_menu_item_t       access_menu_items[FILING_ACCESS__LIMIT];
  wuss_menu_t            access_menu;
  /* the submenu on FILING_SEL_MENU_OPEN_WITH: one row per app that can open
   * every selected file, rebuilt by filing_menu_update */
  wuss_menu_item_t       open_with_items[FILING_OPEN_WITH_MAX];
  wuss_menu_t            open_with_menu;
  wuss_window_t         *confirm_window; /* window a Delete or Stamp awaits
                                          * confirmation for, or NULL */

  /* the name box, made as the menu first opens on a task of its own (a
   * dialogue cannot live on a task with other windows to hide), shown as the
   * submenu of the rows that ask for a name: New directory, Rename, Find and
   * Set type. The Info box lives on the same task. Copy has a Save As box
   * instead, made at the same time, whose icon drags to another window. */
  wuss_task_t           *prompt_task;
  wuss_dialogue_t       *prompt;
  wuss_icon_t           *prompt_icons[3]; /* field, Cancel, OK */
  wuss_info_t           *info;            /* Info's submenu */
  wuss_saveas_t         *copy;            /* Copy's submenu */
  wuss_window_t         *prompt_window;   /* the Filer window it acts on */
  char                   copy_src[DPTLIB_MAXPATH]; /* item Copy copies */
  char                   prompt_leaf[256]; /* selected leaf it acts on */

  /* ints gathered here so they pack without padding */
  int                    nwindows; /* slots used so far; a closed window's
                                    * slot stays, window NULL, for reuse */
  unsigned int           load_ref; /* my_ref of an ADJUST-drag's DataLoad,
                                    * or 0 */
  unsigned int           open_retry; /* my_ref of the DataOpen re-sent after
                                      * starting an app for it, or 0 */
  int                    hidden; /* windows hidden by Hide */
  unsigned int           options; /* 1 << FILING_OPTIONS_x for each ticked */
  int                    confirm_op;     /* FILING_SEL_MENU_DELETE or
                                          * _STAMP */
  int                    prompt_row;      /* the prompt's row that showed it */
};

wuss_window_fn_t filing_handle;

/* create the Filer task against the given wuss instance: an icon bar icon
 * and a System menu row, neither yet showing a window (see filing_set_root
 * for where the first window, opened on demand, points). if out is non-NULL,
 * the task block is also returned through it. */
result_t filing_create(wuss_t *wuss, filing_task_t **out);

/* create the Filer: it keeps its own icon bar icon, so there is nothing to
 * wrap and no window opens until the icon is clicked */
result_t filing_app_create(wuss_t *wuss);

/* free a task block allocated by filing_create; normally called by the
 * task's wuss_EVENT_QUIT handler, not by callers directly */
void filing_destroy(filing_task_t *task);

#endif /* WUSS_APP && WUSS_ICONBAR */

#endif /* TASKS_FILING_H */
