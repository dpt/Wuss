/* wuss/component/saveas.h -- RISC OS-style drag-and-drop Save As dialogue */

/**
 * \file saveas.h
 *
 * A wuss component: a hidden dialogue with a DRAGGABLE file icon, an
 * editable leafname, Cancel/Save buttons and a status line, driving the core
 * DataSave transfer protocol (wuss_MESSAGE_DATA_SAVE and friends, see
 * wuss/message.h) against whatever window the icon is dragged onto -- a
 * Filer directory display in practice. Built on top of wuss_dialogue, as
 * with wuss_info/wuss_proginfo.
 *
 * A wuss_t has one Save As dialogue, shared by every handle: only one shows
 * at a time. Each handle keeps its own file type, leafname, labels and
 * option, and the dialogue shows the handle it opens for. The first
 * wuss_saveas_create makes the dialogue and the last wuss_saveas_destroy
 * frees it.
 *
 * Attach the dialogue to a menu as a submenu with wuss_saveas_attach, and
 * the dialogue opens on hover like any other submenu. A save or a SELECT
 * click on Cancel then closes the whole menu chain, not just the dialogue.
 * An ADJUST click on Cancel or Save, or a save by an ADJUST drag, leaves it
 * open. To show it standalone (e.g. from a keyboard shortcut) call
 * wuss_saveas_open, which opens it as a menu of its own.
 *
 * The dialogue runs on a task of its own, which forwards every event for the
 * dialogue's window (see wuss_saveas_window) through
 * wuss_saveas_handle_event, including wuss_EVENT_DRAG_END (the DRAGGABLE
 * icon starts its own core drag) and wuss_EVENT_MESSAGE (the DataSaveAck /
 * RamFetch / DataLoadAck replies). Callers need not forward anything.
 *
 * v1 is save-only: there is no load side, and the icon starts a fresh
 * transfer only when none is already in progress.
 *
 * Built only when WUSS_COMPONENTS is defined.
 */

#ifndef WUSS_COMPONENT_SAVEAS_H
#define WUSS_COMPONENT_SAVEAS_H

#ifdef __cplusplus
extern "C"
{
#endif

#include "base/result.h"
#include "framebuf/bitmap.h"
#include "io/filetype.h"

#include "wuss/menu.h"
#include "wuss/task.h"
#include "wuss/window.h"
#include "wuss/wuss.h"

/* ----------------------------------------------------------------------- */

/** Opaque handle: one caller's document, shown in the shared dialogue. */
typedef struct wuss_saveas wuss_saveas_t;

/**
 * Save callback: write the caller's data to \p path. Called by
 * wuss_saveas_handle_event once the target has offered a full path, either
 * straight away (the writable already held one) or after a DataSaveAck.
 *
 * \param[in] path   Full path to write to.
 * \param[in] opaque As passed to wuss_saveas_create.
 * \return \ref result_OK on success. On failure the transfer is abandoned
 *         silently, as for a bounce; the status line is left showing the
 *         path that failed.
 */
typedef result_t (wuss_saveas_save_fn_t)(const char *path, void *opaque);

/**
 * Bitmap callback, for a RAM transfer: make a copy of the caller's document
 * as a new bitmap. Called once the target has replied wuss_MESSAGE_RAM_FETCH
 * to the DataSave. See wuss_saveas_set_bitmap_fn.
 *
 * \param[out] out    Filled with a pixelfmt_rgba8888 bitmap made by
 *                    bitmap_convert. The dialogue passes it on to the
 *                    target, or frees it if the target refuses it.
 * \param[in]  opaque As passed to wuss_saveas_create.
 * \return \ref result_OK on success. On failure the transfer is abandoned
 *         silently, as for a bounce.
 */
typedef result_t (wuss_saveas_bitmap_fn_t)(bitmap_t **out, void *opaque);

/**
 * Drop shape callback: the pointer for a drag of the file icon over a
 * window. See wuss_saveas_set_drop_shape_fn.
 *
 * \param[in] window   Window under the pointer, never the dialogue's own.
 * \param[in] icon     Icon bar icon under the pointer, or NULL if window is
 *                     not the icon bar.
 * \param[in] filetype File type of the document.
 * \return wuss_POINTER_SHAPE_COPY if a drop there saves the document,
 *         wuss_POINTER_SHAPE_NO_ENTRY if the window refuses it, or
 *         wuss_POINTER_SHAPE_ARROW, for a plain grab, if that is not known.
 */
typedef wuss_pointer_shape_t
  (wuss_saveas_drop_shape_fn_t)(const wuss_window_t       *window,
                                const wuss_iconbar_icon_t *icon,
                                filetype_t                 filetype);

/* ----------------------------------------------------------------------- */

/**
 * Set the function that the dialogue calls on each wuss_EVENT_IDLE during a
 * drag of its file icon. With none set, the pointer stays a grab over every
 * window. Over no window, or the icon bar away from its icons, it is
 * wuss_POINTER_SHAPE_NO_ENTRY either way.
 *
 * \param[in] wuss Window manager. The function serves every handle.
 * \param[in] fn   Drop shape callback, or NULL for none (the default).
 */
void wuss_saveas_set_drop_shape_fn(wuss_t                      *wuss,
                                   wuss_saveas_drop_shape_fn_t *fn);

/**
 * Create a Save As handle. The first handle also makes the wuss_t's shared
 * dialogue: a hidden window on a task of its own, laid out with a DRAGGABLE
 * file icon, a leafname writable, and Cancel and Save buttons. The dialogue
 * shows the first handle until another opens.
 *
 * \param[in]  wuss     Window manager.
 * \param[in]  filetype File type offered in the DataSave protocol; copied.
 *                      Also picks the file icon: the icon-set entry
 *                      "file_<type>" (three lowercase hex digits), else
 *                      "file_xxx", else none.
 * \param[in]  leafname Initial leafname; copied. NULL means "" (a caller
 *                      normally passes a name already carrying the
 *                      platform's extension, e.g. from filetype_from_ext).
 * \param[in]  save_fn  Called to write the file once a path is known; must
 *                      not be NULL.
 * \param[in]  opaque   Passed back to \p save_fn.
 * \param[out] out      Filled with the new handle on success, untouched on
 *                      failure.
 * \return \ref result_OK on success, \ref result_OOM, \ref result_NULL_ARG
 *         if \p out, \p wuss or \p save_fn is NULL, or a
 *         wuss_task_create/wuss_dialogue_create/wuss_icon_create code.
 */
result_t wuss_saveas_create(wuss_t                *wuss,
                            const filetype_t      *filetype,
                            const char            *leafname,
                            wuss_saveas_save_fn_t *save_fn,
                            void                  *opaque,
                            wuss_saveas_t        **out);

/**
 * Free a Save As handle. The dialogue closes if it shows this handle, and
 * any transfer from it is abandoned. The last handle frees the dialogue.
 * Safe to pass NULL.
 *
 * \param[in] doomed Handle to free, or NULL.
 */
void wuss_saveas_destroy(wuss_saveas_t *doomed);

/**
 * Replace the leafname shown in the writable, as if the user had retyped it.
 * Ignored while a transfer is in progress.
 *
 * \param[in] saveas   Handle.
 * \param[in] leafname New leafname; copied. NULL means "".
 */
void wuss_saveas_set_leafname(wuss_saveas_t *saveas, const char *leafname);

/**
 * Set the directory that Save (a click or Return) puts a bare leafname in.
 * With none set, Save does nothing for a bare leafname, and the user must
 * drag the icon. A full path in the writable ignores this directory. A drag
 * ignores it too.
 *
 * \param[in] saveas Handle.
 * \param[in] dir    Directory, with the host separator; copied. NULL or ""
 *                   means none (the default).
 */
void wuss_saveas_set_dir(wuss_saveas_t *saveas, const char *dir);

/**
 * Replace the Save button's label, e.g. with "Copy". The button keeps the
 * width it has for "Save", so use a label no longer than that.
 *
 * \param[in] saveas Handle.
 * \param[in] text   New label; copied. NULL means "Save".
 * \return \ref result_OK, or a wuss_icon_set_text code.
 */
result_t wuss_saveas_set_save_text(wuss_saveas_t *saveas, const char *text);

/**
 * Replace the dialogue's title while it shows this handle, e.g. with "Copy
 * as".
 *
 * \param[in] saveas Handle.
 * \param[in] title  New title; copied. NULL means "Save As".
 */
void wuss_saveas_set_title(wuss_saveas_t *saveas, const char *title);

/**
 * Replace the file type offered in the DataSave protocol, and redraw the
 * file icon to match (see wuss_saveas_create).
 *
 * \param[in] saveas   Handle.
 * \param[in] filetype New file type; copied.
 */
void wuss_saveas_set_filetype(wuss_saveas_t    *saveas,
                              const filetype_t *filetype);

/**
 * Let a drag send the document as a bitmap to a target that takes one (a RAM
 * transfer), so no file is written. A target that does not still gets a file
 * through \c save_fn. The leafname is kept, as for a scrap file.
 *
 * \param[in] saveas    Handle.
 * \param[in] bitmap_fn Makes the bitmap, passed the \c opaque given to
 *                      wuss_saveas_create; NULL for files only (the
 *                      default).
 */
void wuss_saveas_set_bitmap_fn(wuss_saveas_t           *saveas,
                               wuss_saveas_bitmap_fn_t *bitmap_fn);

/**
 * Add an option button below the writable, e.g. "Transparent", and refit the
 * dialogue to hold it. It starts off. Read its state with
 * wuss_saveas_get_option in \c save_fn. A dialogue has at most one option: a
 * second call relabels it.
 *
 * \param[in] saveas Handle.
 * \param[in] label  The option's label; copied.
 * \return \ref result_OK, or an icon or layout code.
 */
result_t wuss_saveas_set_option(wuss_saveas_t *saveas, const char *label);

/**
 * Shade or unshade the option button, e.g. while it does not apply. Can be
 * called while the dialogue is open. A shaded option ignores clicks but
 * keeps its state, which wuss_saveas_get_option still returns.
 *
 * \param[in] saveas   Handle.
 * \param[in] disabled Non-zero to shade the option, zero to unshade it.
 */
void wuss_saveas_set_option_disabled(wuss_saveas_t *saveas, int disabled);

/**
 * Whether the option button is on, shaded or not.
 *
 * \param[in] saveas Handle.
 * \return Non-zero if on; zero if off or if there is no option.
 */
int wuss_saveas_get_option(const wuss_saveas_t *saveas);

/**
 * The writable's current text, for the caller to seed a fresh dialogue or
 * check the last-saved path.
 *
 * \param[in] saveas Handle.
 * \return The writable's text, never NULL (may be ""). Owned by the
 *         dialogue; valid until the next call into it.
 */
const char *wuss_saveas_get_path(const wuss_saveas_t *saveas);

/**
 * Whether the save in progress writes a scrap file for another task to load
 * and delete. Such a file is not the document's new home, so \c save_fn
 * should write it but not adopt its path or mark the document saved.
 *
 * \param[in] saveas Handle.
 * \return Non-zero if so; zero for any other save, or outside \c save_fn.
 */
int wuss_saveas_is_unsafe(const wuss_saveas_t *saveas);

/**
 * Dispatch an event, as the dialogue's own task does: a click on
 * Cancel/Save, a DataSaveAck/DataLoadAck/bounce addressed to this dialogue's
 * window, or the wuss_EVENT_DRAG_END from dragging the file icon. Everything
 * else is left unconsumed.
 *
 * Save with the writable already holding a full path (see
 * io/path.h:path_is_full), or a bare leafname with a directory set by
 * wuss_saveas_set_dir, calls \c save_fn directly. Otherwise dragging the
 * icon onto another window starts the DataSave protocol against it; on
 * success the writable is updated to the full path it was saved to and the
 * dialogue is dismissed -- its menu chain closed when shown as a menu leaf,
 * else hidden (as wuss_dialogue_hide) -- matching a real Save As's "closes
 * on completion". A bounce at any stage abandons the transfer silently. A
 * failed \c save_fn (or message send) abandons the transfer too, keeps the
 * dialogue open and is returned in \p out_result; the dialogue's own task
 * reports it with wuss_error_report.
 *
 * \param[in]  saveas     Handle.
 * \param[in]  window     The event's window, exactly as delivered to a
 *                        task's handler (NULL for a broadcast message).
 * \param[in]  event      The event.
 * \param[out] out_result Receives \ref result_OK, or the failure of the save
 *                        the event triggered.
 * \return 1 if the event was this dialogue's and was consumed, else 0.
 */
int wuss_saveas_handle_event(wuss_saveas_t      *saveas,
                             wuss_window_t      *window,
                             const wuss_event_t *event,
                             result_t           *out_result);

/**
 * Show the dialogue on its own, as a menu opened from a key press would be:
 * centred on the pointer, on the top window layer, and dismissed by a click
 * anywhere outside it. Opening it closes any menu already open. See
 * wuss_menu_open_window.
 *
 * \param[in] saveas Handle.
 * \return \ref result_OK, or a wuss_menu_open_window code.
 */
result_t wuss_saveas_open(wuss_saveas_t *saveas);

/**
 * The shared dialogue's window. To show it from a menu row, use
 * wuss_saveas_attach, so that it shows this handle. Borrowed; valid until
 * wuss_saveas_destroy.
 *
 * \param[in] saveas Handle.
 * \return The window, or NULL if \p saveas is NULL.
 */
wuss_window_t *wuss_saveas_window(const wuss_saveas_t *saveas);

/**
 * Make a menu row open the dialogue for this handle: sets the row's window
 * to the dialogue and flags it wuss_MENU_ITEM_PRE_OPEN, so that the dialogue
 * switches to this handle as the row opens. The row must stay at the same
 * address while the handle lives. One row per handle.
 *
 * \param[in] saveas Handle.
 * \param[in] item   The menu row.
 */
void wuss_saveas_attach(wuss_saveas_t *saveas, wuss_menu_item_t *item);

#ifdef __cplusplus
}
#endif

#endif /* WUSS_COMPONENT_SAVEAS_H */
