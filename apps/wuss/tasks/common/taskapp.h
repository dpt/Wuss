/* wuss/tasks/common/taskapp.h -- icon bar app wrapper for the tasks */

#ifndef TASKS_TASKAPP_H
#define TASKS_TASKAPP_H

#ifdef WUSS_APP

#include <stdbool.h>
#include <stddef.h>

#include "base/result.h"
#include "framebuf/bitmap.h"
#include "geom/size.h"
#include "io/filetype.h"
#include "io/path.h"
#include "wuss/component/dcs.h"
#include "wuss/component/saveas.h"
#include "wuss/menu.h"
#include "wuss/message.h"
#include "wuss/task.h"
#include "wuss/window.h"
#include "wuss/wuss.h"

typedef struct taskapp_desc taskapp_desc_t;

typedef struct taskapp_instance taskapp_instance_t;

/* taskapp_instance::flags bits; private to taskapp */
enum
{
  taskapp_instance_FLAG_DISCARD          = 1u << 0, /* close without asking */
  taskapp_instance_FLAG_CLOSE_AFTER_SAVE = 1u << 1, /* Save picked in the
                                                     * prompt */
  taskapp_instance_FLAG_CLOSE_NOW        = 1u << 2, /* saved: close at the
                                                     * next idle */
  taskapp_instance_FLAG_ADJUST_CLOSE     = 1u << 3  /* the prompt came from an
                                                     * ADJUST close: close by
                                                     * ADJUST again, so the
                                                     * document's directory
                                                     * opens */
};

/* The first member of an instance block that taskapp owns: see
 * taskapp_desc_t::instance_size. Filled in by taskapp, apart from what the
 * comments say the task sets. */
struct taskapp_instance
{
  wuss_t               *wuss;
  const taskapp_desc_t *desc;
  wuss_task_t          *delegate;
  wuss_window_t        *window;      /* the main window, NULL once closed */
  wuss_menu_t           menu;        /* the task sets this, if it has a menu */
  wuss_menu_handle_t    menu_handle; /* the task sets this when opening a menu;
                                      * NULL again once it closes */
  wuss_saveas_t        *saveas;      /* see taskapp_desc_t::save_name;
                                      * destroyed with the instance */
  int                   save_row;    /* see taskapp_save_row; -1 for none */
  char                  path[DPTLIB_MAXPATH]; /* the task sets this: the
                                      * document's file, "" until loaded or
                                      * saved. The close prompt's Save writes
                                      * here, if set */

  /* for desc->modified; private to taskapp */
  taskapp_instance_t   *next;        /* every live instance */
  wuss_dcs_t           *dcs;         /* the close prompt, made when first
                                      * needed */
  unsigned int          flags;       /* taskapp_instance_FLAG_* */
};

/* Open an instance as desc->create does for a task that manages its own
 * block. Such a block is owned by its window and freed from the task's
 * wuss_EVENT_QUIT handler, so an app only ever calls create with NULL for the
 * block, which is type-compatible however the second parameter is spelt. */
typedef result_t (*taskapp_create_fn_t)(wuss_t *wuss, void **out);

/* Set up an instance whose block taskapp has allocated, its task registered
 * and its window (if it has a window_size) open. On failure, the block goes
 * through the task's wuss_EVENT_QUIT as usual, so that must cope with an
 * instance set up only in part. The parameter is the task's own block type,
 * whose first member is a taskapp_instance_t. */
typedef result_t (*taskapp_init_fn_t)(void *instance);

/* Load the file at path into an instance create has just returned. Optional
 * in a taskapp_desc: with none, a file dropped on the app's icon is not
 * acknowledged. */
typedef result_t (*taskapp_data_load_fn_t)(void *instance, const char *path);

/* Take bm, a pixelfmt_rgba8888 bitmap made by bitmap_convert, into an
 * instance, as data_load would take the file: a RAM transfer from a Save As.
 * Owns bm on success, freeing it with bitmap_destroy once done; on failure
 * leaves it alone, for the bounce of the unacknowledged message to free.
 * leafname names the document. */
typedef result_t (*taskapp_data_load_bitmap_fn_t)(void       *instance,
                                                  bitmap_t   *bm,
                                                  const char *leafname);

/* Size of the buffers for an image's name, as task_image_name gives */
#define TASKAPP_IMAGE_NAME_MAX 64

/* Show next, a pixelfmt_rgba8888 bitmap whose pixels it takes, even on
 * failure. path names the document and name is its leafname without the
 * extension, shorter than TASKAPP_IMAGE_NAME_MAX. The first parameter is the
 * task's own block type, whose first member is a taskapp_instance_t. */
typedef result_t (*taskapp_take_image_fn_t)(void           *instance,
                                            const bitmap_t *next,
                                            const char     *path,
                                            const char     *name);

/* Open the app's "new instance" dialogue. Optional in a taskapp_desc: with
 * one, SELECT on the icon of the app with no windows and the "New..." row in
 * its menu call it in place of create. The dialogue opens an instance
 * itself, once the user accepts it, through taskapp_spawn. */
typedef result_t (*taskapp_new_fn_t)(wuss_t *wuss);

/* Make an instance as create does, but from fn with the caller's param; see
 * taskapp_spawn */
typedef result_t (*taskapp_spawn_fn_t)(wuss_t *wuss, void *param, void **out);

/* taskapp_desc::flags bits */
enum
{
  taskapp_desc_FLAG_DROP_ONLY   = 1u << 0, /* SELECT on the icon opens nothing
                                            * and the menu has no "New" row */
  taskapp_desc_FLAG_SINGLETON   = 1u << 1, /* one instance only: the menu has
                                            * no "New" row */
  taskapp_desc_FLAG_NO_QUIT     = 1u << 2, /* the menu has no "Quit" row: a
                                            * system app that stays on the icon
                                            * bar */
  taskapp_desc_FLAG_ALL_WINDOWS = 1u << 3, /* pass handle wuss_EVENT_MOUSE,
                                            * wuss_EVENT_SCROLL and
                                            * wuss_EVENT_KEY for every
                                            * window */
  taskapp_desc_FLAG_EDITS_ANY   = 1u << 4  /* "Open with" offers this app for
                                            * every filetype; needs
                                            * data_load */
};

/* A task's description of its app. Each task keeps one as a static const and
 * passes it to taskapp_install from its X_app_create. */
struct taskapp_desc
{
  const char          *name;    /* icon label, menu title, proginfo name */
  const char          *purpose; /* proginfo "Purpose" row */
  taskapp_create_fn_t  create;  /* opens an instance of the main window; NULL
                                 * for taskapp_instance_create to do so */
  taskapp_data_load_fn_t data_load; /* optional: file dropped on the icon */
  unsigned int         flags;        /* taskapp_desc_FLAG_* */
  taskapp_new_fn_t     new_dialogue; /* optional: see taskapp_new_fn_t */
  taskapp_create_fn_t  adjust;      /* optional: the menu gets a row for
                                      * each of create and adjust, labelled
                                      * create_label and adjust_label */
  const char          *create_label; /* menu row for create, if adjust */
  const char          *adjust_label; /* menu row for adjust, if adjust */
  const unsigned short *opens;       /* optional: 0-terminated RISC OS
                                      * filetypes this app claims from a
                                      * wuss_MESSAGE_DATA_OPEN; needs
                                      * data_load */
  int                  iconbar_priority; /* icon bar placement on the right;
                                          * higher is further outward, and
                                          * ordinary apps leave it 0 */
  bool               (*claims)(const char *path); /* optional: with opens,
                                      * claim only the paths this accepts,
                                      * leaving the rest to other apps */
  const char          *open_label;   /* optional: the menu gets a row of this
                                      * label after "New", whose submenu
                                      * open_menu gives each time it opens */
  const wuss_menu_t *(*open_menu)(wuss_t *wuss);
  result_t           (*open_select)(wuss_t             *wuss,
                                    const wuss_event_t *event); /* a pick in
                                      * open_menu's submenu */

  /* for taskapp_instance_create: */
  size_t               instance_size; /* bytes in the task's block, whose first
                                       * member is a taskapp_instance_t */
  size2d_t             window_size;  /* of the main window; zero for init to
                                      * open its own */
  const char          *window_title; /* optional: name if NULL */
  taskapp_init_fn_t    init;         /* optional: see taskapp_init_fn_t */
  wuss_window_fn_t    *handle;       /* the task's events; see
                                      * taskapp_instance_create */
  const char          *save_name;    /* Save As's initial leafname; with this
                                      * or save, the instance gets a PNG saveas
                                      * before init runs */
  wuss_saveas_save_fn_t *save;       /* optional: writes the file, its opaque
                                      * the block; if NULL, a snapshot of the
                                      * main window through handle */
  const bitmap_t    *(*bitmap)(void *instance); /* optional, with save: the
                                      * document's own bitmap, or NULL if there
                                      * is none now, which taskapp copies for a
                                      * RAM transfer; a snapshot is always
                                      * offered */
  wuss_saveas_bitmap_fn_t *save_bitmap; /* optional, with save: as bitmap, for
                                      * a document that must be rendered */
  taskapp_data_load_bitmap_fn_t data_load_bitmap; /* optional, with
                                      * data_load: takes a RAM transfer in
                                      * place of a scrap file */
  taskapp_take_image_fn_t take_image; /* for data_load_bitmap of
                                      * taskapp_take_bitmap */
  bool               (*modified)(void *instance); /* optional, with save:
                                      * whether the document has unsaved
                                      * changes; see taskapp_instance_create
                                      * and taskapp_quit */
  const unsigned short *edits;       /* optional: 0-terminated RISC OS
                                      * filetypes that a Filer's "Open with"
                                      * offers this app for, besides those
                                      * in opens; needs data_load */
  const char          *author;       /* optional: proginfo "Author" row, in
                                      * place of the Wuss contributors */
};

/* The image filetypes DPTLib's bitmap_load reads: PNG, JPEG and GIF,
 * 0-terminated. For opens or edits. */
extern const unsigned short taskapp_image_types[];

/* As taskapp_image_types, plus ZX Spectrum screens if built with WUSS_ZXGAME:
 * for apps that also load through zxscreen_load. */
extern const unsigned short taskapp_image_zx_types[];

/* Whether a Filer's "Open with" offers desc's app for files of RISC OS
 * filetype type: taskapp_desc_FLAG_EDITS_ANY, or the type is in desc->opens or
 * desc->edits. Never without desc->data_load. */
bool taskapp_edits(const taskapp_desc_t *desc, unsigned short type);

/* A filing_drop_shape_fn_t: what an instance's main window does with a file of
 * the given type, or a directory, dropped on it. wuss_POINTER_SHAPE_COPY if
 * taskapp_edits lists the type, wuss_POINTER_SHAPE_NO_ENTRY for a directory or
 * an app without desc->data_load, else wuss_POINTER_SHAPE_ARROW: not known, as
 * for any other window. Over the icon bar, the app whose icon is under the
 * pointer answers; the rest of the bar is wuss_POINTER_SHAPE_NO_ENTRY. Filing's
 * icon takes files too, so ask Filing first. */
wuss_pointer_shape_t taskapp_drop_shape(const wuss_window_t *window,
                                        filetype_t           type,
                                        int                  is_dir);

/* As taskapp_drop_shape, for a Save As of the given type rather than a file:
 * also wuss_POINTER_SHAPE_NO_ENTRY for a type that desc->opens leaves out, as
 * the app refuses the DataSave. */
wuss_pointer_shape_t taskapp_save_shape(const wuss_window_t *window,
                                        filetype_t           type);

#ifdef WUSS_ICONBAR
/* As taskapp_save_shape, for an app's icon bar icon. An icon that is not an
 * app's is wuss_POINTER_SHAPE_NO_ENTRY: of the others only Filing's takes
 * saves, so ask filing_takes_drop first. */
wuss_pointer_shape_t taskapp_save_icon_shape(const wuss_iconbar_icon_t *icon,
                                             filetype_t                 type);
#endif

/* Install the app for desc: a task with an icon bar icon (labelled name,
 * drawn with the application glyph) and a menu of Info, New (unless
 * taskapp_desc_FLAG_SINGLETON or taskapp_desc_FLAG_DROP_ONLY),
 * desc->open_label (if set), Hide and Quit (unless
 * taskapp_desc_FLAG_NO_QUIT).
 * SELECT or ADJUST on
 * the icon of a hidden app shows it again. Otherwise SELECT brings every
 * window of the app to the front or, when it has none, calls desc->create
 * for an instance of the main window and focuses it, each instance a child
 * task of the app's, so no window opens until asked for; ADJUST does
 * nothing.
 * Quit asks Discard or Cancel first when any instance is modified (see
 * desc->modified). So does a wuss_MESSAGE_PRE_QUIT, which the app then
 * objects to; Discard quits the app and sends wuss_MESSAGE_SHUTDOWN to start
 * the shutdown again.
 * A wuss_MESSAGE_DATA_LOAD sent to the icon (a file dropped on it) opens an
 * instance the same way and passes it the path through desc->data_load; it
 * is acknowledged only if that returns result_OK. A wuss_MESSAGE_DATA_OPEN
 * broadcast (a file double-clicked in a Filer) whose filetype is in
 * desc->opens is acknowledged at once and then opened the same way; a load
 * that fails is left for desc->data_load to report. A file that does not
 * exist (a stale pin) is acknowledged too, but opens no instance: the app
 * reports it. A Save As icon dropped
 * on the icon, or on an instance's main window, gets a
 * wuss_MESSAGE_DATA_SAVE_ACK naming an unsafe scrap file (path_scrap) if
 * desc->data_load is set and, when desc->opens is, the type is in it; the
 * scrap file is deleted once loaded. If desc->data_load_bitmap is set and
 * the Save As offers one, it gets a wuss_MESSAGE_RAM_FETCH instead and the
 * bitmap arrives in a wuss_MESSAGE_RAM_TRANSMIT. With taskapp_desc_FLAG_DROP_ONLY, SELECT does
 * nothing, so a drop is the only way to open an instance.
 * Does nothing, returning result_OK, if desc is already installed. Without
 * the icon bar, calls desc->create at once instead. */
result_t taskapp_install(wuss_t *wuss, const taskapp_desc_t *desc);

/* Launch the installed app called name again, as SELECT on its icon does:
 * reveal it if hidden, else bring its windows to the front, else open a new
 * instance. With fresh, open a new instance anyway, unless
 * taskapp_desc_FLAG_SINGLETON.
 * Returns result_NOT_FOUND if no app by that name is installed, or always
 * without the icon bar. */
result_t taskapp_reopen(const char *name, bool fresh);

/* Open the file at path in a new instance of the installed app called name,
 * through its desc->data_load, as a file dropped on its icon. The app
 * reports its own load errors, so a load that fails still returns
 * result_OK. Returns result_NOT_FOUND if no app by that name is installed or
 * it has no data_load, or always without the icon bar. */
result_t taskapp_open(const char *name, const char *path);

/* Allocate a zeroed block of desc->instance_size, register its task, open its
 * main window, which reaps the task when it closes, create its saveas if it
 * has one, then call desc->init. desc->handle receives the block as task_data,
 * and every event except wuss_EVENT_MOUSE, wuss_EVENT_SCROLL and
 * wuss_EVENT_KEY on a window other than the main one, unless
 * taskapp_desc_FLAG_ALL_WINDOWS, and the selection of a row made by taskapp_save_row,
 * which opens the saveas instead.
 * taskapp clears menu_handle on wuss_EVENT_MENU_CLOSED first and, after handle
 * returns, clears window on its wuss_EVENT_CLOSE and destroys saveas and frees
 * the block on wuss_EVENT_QUIT.
 * With desc->modified, closing the main window of a modified instance asks
 * Discard, Cancel or Save first, vetoing the close. Discard closes it; Save
 * opens the Save As and closes it once saved. The task shows the modified
 * state itself, as an asterisk in the title (see task_set_doc_title). */
result_t taskapp_instance_create(wuss_t               *wuss,
                                 const taskapp_desc_t *desc,
                                 void                **out);

/* Make row of items, the rows of instance->menu, the standard Save row:
 * hovering opens the Save As dialogue as a submenu, and selecting it or F3
 * shows the dialogue standalone. */
void taskapp_save_row(taskapp_instance_t    *instance,
                      wuss_menu_item_t      *items,
                      int                    row,
                      wuss_menu_item_flags_t flags);

/* The document is now the file at path. Save As gets the full path, so its
 * Save button writes back over the file without a drag. */
void taskapp_set_path(taskapp_instance_t *instance, const char *path);

/* Open an instance of desc's app by calling fn(wuss, param, out), as create
 * would be called: the instance becomes a child task of the app's, so Quit
 * takes it too, and it takes the focus. For a "new instance" dialogue to
 * call once accepted. Fails with result_NOT_FOUND if desc is not installed.
 * Without the icon bar, just calls fn. */
result_t taskapp_spawn(wuss_t               *wuss,
                       const taskapp_desc_t *desc,
                       taskapp_spawn_fn_t    fn,
                       void                 *param,
                       void                **out);

/* A DataLoad on an instance's window: load the file it names through load
 * and acknowledge it. A file that will not load is not acknowledged, so the
 * send bounces to the sender. A RamTransmit goes the same way through the
 * instance's desc->data_load_bitmap. Messages of any other action are
 * ignored. Call
 * it from the instance's wuss_EVENT_MESSAGE handler, after checking the
 * message is for the instance's main window. */
result_t taskapp_window_data_load(wuss_t                *wuss,
                                  wuss_task_t           *delegate,
                                  void                  *instance,
                                  taskapp_data_load_fn_t load,
                                  const wuss_message_t  *msg);

/* A taskapp_data_load_bitmap_fn_t for a task that shows one image: passes the
 * bitmap to the instance's desc->take_image. result_BAD_ARG if leafname has no
 * image extension. */
result_t taskapp_take_bitmap(void       *instance,
                             bitmap_t   *bm,
                             const char *leafname);

/* Size of the buffer taskapp_glyph_name fills. */
#define TASKAPP_GLYPH_NAME_MAX 32

/* The icon pool entry name for the app called name: "app_" plus name
 * lowercased, keeping only its letters and digits ("Chase H.Q." gives
 * "app_chasehq"). */
void taskapp_glyph_name(const char *name, char leaf[TASKAPP_GLYPH_NAME_MAX]);

/* The glyph for the app called name: "app_" plus name lowercased, keeping
 * only its letters and digits ("Chase H.Q." finds "app_chasehq"), else the
 * generic "file_app". Looked up through task's pools; NULL if neither is
 * there. Icon bar builds only. */
const bitmap_t *taskapp_glyph(const wuss_task_t *task, const char *name);

/* Show message in an error box with an OK button, titled name and drawn with
 * the glyph of the app called name. */
void taskapp_report(wuss_t *wuss, const char *name, const char *message);

/* Quit the app that task belongs to, as its menu's Quit row does: when any of
 * its instances is modified (see taskapp_desc_t::modified), ask first. A task
 * of no app, or of one that cannot quit, just has its windows closed, as
 * wuss_task_close_windows does. Always the latter without the icon bar. */
result_t taskapp_quit(wuss_t *wuss, wuss_task_t *task);

/* Destroy every app whose Quit was picked, with its instances. Call it after
 * wuss_idle, never from inside it: destroying an app takes its child tasks
 * with it, so it cannot happen while wuss_idle walks the task list. */
void taskapp_reap(void);

#endif /* WUSS_APP */

#endif /* TASKS_TASKAPP_H */
