/* wuss/message.h -- inter-task messaging */

/**
 * \file message.h
 *
 * Fixed-size messages passed between tasks, RISC OS Wimp-message style.
 * Every send is queued, never delivered inline: sending never re-enters a
 * handler, and the whole queue is drained to empty whenever a public wuss
 * entry point (wuss_mouse_click, wuss_mouse_move, wuss_key, wuss_idle)
 * returns to top level. There is no public pump -- the queue is always empty
 * again by the time control returns to the frontend.
 *
 * A message may be sent plain (fire and forget), recorded (bounces back to
 * the sender as \ref wuss_EVENT_MESSAGE_BOUNCED if nobody acknowledges it
 * during its handler) or as an acknowledgement of a recorded message. Action
 * codes 0x0000-0xFFFF are reserved for core (see \ref wuss_MESSAGE_DATA_SAVE
 * and friends); tasks define their own from \ref wuss_MESSAGE_APP_BASE
 * upwards.
 */

#ifndef WUSS_MESSAGE_H
#define WUSS_MESSAGE_H

#ifdef __cplusplus
extern "C"
{
#endif

#include <stddef.h>

#include "base/result.h"
#include "framebuf/bitmap.h"
#include "geom/box.h"
#include "geom/size.h"
#include "io/filetype.h"
#include "io/path.h"

#include "wuss/wuss.h"

/* ----------------------------------------------------------------------- */

/** A message payload that would not fit in \ref wuss_MESSAGE_SIZE; the
 *  caller must shrink it rather than have it silently truncated. */
#define result_WUSS_MESSAGE_TOO_BIG (result_BASE_WUSS + 6)

/* ----------------------------------------------------------------------- */

/** Total size of a wuss_message_t block, header included. */
#define wuss_MESSAGE_SIZE 1024

/** First action code available to tasks; 0x0000-0xFFFF are reserved for
 *  core (see wuss_MESSAGE_DATA_SAVE and its neighbours). */
#define wuss_MESSAGE_APP_BASE 0x10000

/** Core transfer protocol action codes: DataSave -> DataSaveAck -> (saver
 *  writes the file) -> DataLoad -> DataLoadAck, every step a recorded
 *  send, or DataSave -> RamFetch -> RamTransmit -> DataLoadAck to pass a
 *  bitmap with no file. See docs/windowing/drag-save-plan.md. */
enum
{
  wuss_MESSAGE_DATA_SAVE,     /**< Saver -> target: offering a save. */
  wuss_MESSAGE_DATA_SAVE_ACK, /**< Target -> saver: where to write; see
                               *   wuss_data_save_ack_t. */
  wuss_MESSAGE_DATA_LOAD,     /**< Saver -> target: file has been written. */
  wuss_MESSAGE_DATA_LOAD_ACK, /**< Target -> saver: transfer complete. */
  wuss_MESSAGE_DATA_OPEN,     /**< Filer -> broadcast: a file was
                               *   double-clicked; see wuss_data_open_t. */
  wuss_MESSAGE_FILER_OPEN_DIR, /**< Any -> broadcast: Filer, open a window on
                                *   the directory whose path is the payload,
                                *   a NUL-terminated string. */
  wuss_MESSAGE_PINBOARD_PIN,   /**< Any -> broadcast: Pinboard, pin the file
                                *   whose path is the payload, a
                                *   NUL-terminated string, in the first free
                                *   cell. Bounces if no Pinboard runs. See
                                *   docs/windowing/backdrop.md. */
  /** Core -> broadcast: wuss_message_t::sender is being destroyed and is
   *  about to get its QUIT. Delivered at once, not queued, so a task can
   *  drop anything it borrowed from the sender before it is freed. Compare
   *  the sender; never call through it. No payload. */
  wuss_MESSAGE_TASK_CLOSE_DOWN,
  /** Any -> broadcast: Pinboard, set or remove an actor; see
   *  wuss_pinboard_actor_t. Send it recorded: it bounces if no Pinboard
   *  runs. */
  wuss_MESSAGE_PINBOARD_ACTOR,
  /** Pinboard -> broadcast: an actor was clicked; see
   *  wuss_pinboard_actor_click_t. */
  wuss_MESSAGE_PINBOARD_ACTOR_CLICK,
  /** Pinboard -> broadcast: an actor drag ended; see
   *  wuss_pinboard_actor_drop_t. */
  wuss_MESSAGE_PINBOARD_ACTOR_DROP,
  /** Target -> saver: in place of a DataSaveAck, take the document as a
   *  bitmap rather than a file. Sent only if the DataSave set
   *  wuss_data_save_t::ram. No payload. */
  wuss_MESSAGE_RAM_FETCH,
  /** Saver -> target: the document as a bitmap, in reply to a RAM_FETCH; see
   *  wuss_ram_transmit_t. Recorded: acknowledging it completes the transfer
   *  as a DataLoad does. */
  wuss_MESSAGE_RAM_TRANSMIT,
  /** Shutdown -> broadcast, recorded: Wuss is about to quit, as RISC OS's
   *  Message_PreQuit. A task with unsaved data objects by acknowledging it,
   *  which stops delivery and so the shutdown, then asks its user; to go on
   *  it sends wuss_MESSAGE_SHUTDOWN. Unacknowledged, it bounces to the
   *  sender, which then quits. No payload. */
  wuss_MESSAGE_PRE_QUIT,
  /** Any -> broadcast: start a shutdown, as Ctrl-Shift-F12 does on RISC OS.
   *  Whoever owns shutdown broadcasts wuss_MESSAGE_PRE_QUIT. A task that
   *  objected to a PreQuit sends this once its user has agreed to quit. No
   *  payload. */
  wuss_MESSAGE_SHUTDOWN,
  /** Filer or Pinboard -> drop target: a selection was dragged here, as RISC
   *  OS's Message_FilerSelection. Sent plain, just before the DataLoads for
   *  the selected files; see wuss_filer_selection_t. */
  wuss_MESSAGE_FILER_SELECTION
};

/** Operations for wuss_pinboard_actor_t::op. */
enum
{
  wuss_PINBOARD_ACTOR_SET,   /**< Add the actor, or update it if present. */
  wuss_PINBOARD_ACTOR_REMOVE /**< Remove the actor; only \c id is read. */
};

/**
 * Wire payload for \ref wuss_MESSAGE_PINBOARD_ACTOR. An actor is a bitmap
 * Pinboard draws on the backdrop over its pins, owned by the sending task.
 * Pinboard borrows \c bitmap: keep it alive until the actor is removed or
 * the task is destroyed (Pinboard drops a task's actors on \ref
 * wuss_MESSAGE_TASK_CLOSE_DOWN). Pinboard draws actors by \c depth, then
 * those lower down the screen (by bottom edge) over those higher up, so
 * nearer ones cover further ones; a click goes to the one drawn on top.
 */
typedef struct
{
  int             op;     /**< wuss_PINBOARD_ACTOR_SET or _REMOVE. */
  int             id;     /**< Owner-chosen, unique per owner. */
  const bitmap_t *bitmap; /**< Image, drawn whole with its alpha. */
  point_t         pos;    /**< Screen position of its top left. */
  int             depth;  /**< Layer: higher draws over lower; 0 for
                           *   ground. */
}
wuss_pinboard_actor_t;

/**
 * The actor a Pinboard broadcast is about: the first member of each actor
 * event payload. Broadcast: a recipient ignores the event unless \c owner is
 * itself.
 */
typedef struct
{
  const wuss_task_t *owner; /**< Actor's owner. */
  int                id;    /**< Actor's id. */
}
wuss_pinboard_actor_ref_t;

/**
 * Wire payload for \ref wuss_MESSAGE_PINBOARD_ACTOR_CLICK.
 */
typedef struct
{
  wuss_pinboard_actor_ref_t actor;  /**< The actor clicked. */
  wuss_button_t             button; /**< wuss_BUTTON_SELECT or _ADJUST. */
  point_t                   point;  /**< Pointer, in screen coordinates. */
}
wuss_pinboard_actor_click_t;

/**
 * Wire payload for \ref wuss_MESSAGE_PINBOARD_ACTOR_DROP. A SELECT drag
 * hides the actor and drags its image; on a drop Pinboard moves the actor to
 * \c pos, on Escape it shows it where it was.
 */
typedef struct
{
  wuss_pinboard_actor_ref_t actor;     /**< The actor dropped. */
  point_t                   pos;       /**< Actor's position now. */
  int                       cancelled; /**< Non-zero if Escape cancelled
                                        *   it. */
}
wuss_pinboard_actor_drop_t;

/**
 * Wire payload for \ref wuss_MESSAGE_DATA_SAVE (wuss_message_t::data, cast
 * from the raw bytes). \ref wuss_MESSAGE_DATA_SAVE_ACK carries a \ref
 * wuss_data_save_ack_t; \ref wuss_MESSAGE_DATA_LOAD carries the path as a
 * plain NUL-terminated string and \ref wuss_MESSAGE_DATA_LOAD_ACK carries
 * nothing.
 *
 * reply_window is the saver's own window (see wuss_saveas_window),
 * single-process-valid, so a generic recipient (e.g. Filer) can address the
 * DataSaveAck back to the saver without any task-to-window lookup in core.
 *
 * ram is non-zero if the saver can also send the document as a bitmap: a
 * target that takes one may reply \ref wuss_MESSAGE_RAM_FETCH in place of a
 * DataSaveAck, and no file is written.
 */
typedef struct
{
  filetype_t     filetype;
  char           leafname[DPTLIB_MAXPATH];
  wuss_window_t *reply_window;
  int            ram;
}
wuss_data_save_t;

/**
 * Wire payload for \ref wuss_MESSAGE_RAM_TRANSMIT. The bitmap is
 * pixelfmt_rgba8888, allocated as bitmap_convert does. A target that
 * acknowledges the message owns it and frees it with bitmap_destroy; one
 * that does not leaves it to the saver, which frees it on the bounce.
 */
typedef struct
{
  bitmap_t *bitmap;                   /**< The document. */
  char      leafname[DPTLIB_MAXPATH]; /**< Its name, as in the DataSave. */
}
wuss_ram_transmit_t;

/**
 * Wire payload for \ref wuss_MESSAGE_DATA_SAVE_ACK. A target that keeps the
 * file (a Filer) sends \c unsafe as zero and the saver may adopt \c path as
 * its document's name. A task that only loads the file sends a scrap path
 * (see path_scrap) with \c unsafe set, as RISC OS does for `<Wimp$Scrap>`:
 * the saver writes there but keeps its name, and the target deletes the file
 * once loaded.
 */
typedef struct
{
  int  unsafe;               /**< Non-zero if \c path is a scrap file. */
  char path[DPTLIB_MAXPATH]; /**< Full path to write to. */
}
wuss_data_save_ack_t;

/**
 * Wire payload for \ref wuss_MESSAGE_DATA_OPEN (wuss_message_t::data, cast
 * from the raw bytes). Sent as a recorded broadcast when a file is
 * double-clicked in a Filer window. A task that opens files of \c filetype
 * acknowledges it and loads \c path; if none does, it bounces to the Filer,
 * which may launch an app for the type and broadcast it again.
 */
typedef struct
{
  filetype_t filetype;
  char       path[DPTLIB_MAXPATH];
}
wuss_data_open_t;

/**
 * Wire payload for \ref wuss_MESSAGE_FILER_SELECTION. Describes the
 * selection whose items follow as \c count DataLoads, so that a target can
 * expect several, or lay out what it loads as the sender showed it. The box
 * and the cell range cover every selected item. Directories are sent too, as
 * on RISC OS: a target that cannot take one leaves its DataLoad to bounce.
 * Columns and rows count from 0 at the top left.
 */
typedef struct
{
  box_t    box;   /**< Selection's bounding box, screen coordinates. */
  size2d_t item;  /**< Size of one item's cell. */
  int      mode;  /**< Display mode: 0 large icons, 1 small icons, 2 full
                   *   info. */
  int      col0;  /**< Leftmost selected column. */
  int      row0;  /**< Topmost selected row. */
  int      col1;  /**< Rightmost selected column. */
  int      row1;  /**< Bottommost selected row. */
  int      count; /**< Number of DataLoads that follow. */
}
wuss_filer_selection_t;

/**
 * A message in flight: fixed size, copied by value into the queue -- no
 * per-message allocation.
 */
struct wuss_message
{
  /** Bytes actually used by \ref data, header excluded. */
  size_t         size;

  /** Sending task. Never NULL: every send is attributed. */
  wuss_task_t   *sender;

  /** Target window, or NULL for a broadcast. Delivery is to this window's
   *  owning task; the window itself is passed through to the recipient. */
  wuss_window_t *window;

  /** Target icon of \ref window, or NULL: a work-area wuss_icon_t, or an
   *  icon bar wuss_iconbar_icon_t when window is the icon bar's. See \ref
   *  wuss_msg_target_t. */
  const void    *icon;

  /** Action code: a wuss_MESSAGE_* core code, or a task-defined code from
   *  \ref wuss_MESSAGE_APP_BASE upwards. */
  int            action;

  /** Non-zero reference assigned by the sender (see wuss_send /
   *  wuss_send_recorded), from a global counter that skips 0 on wrap. */
  unsigned int   my_ref;

  /** 0 for a fresh send. Set to the message being acknowledged/replied to
   *  by wuss_acknowledge, or by a plain/recorded send made from within a
   *  handler that is itself replying to one. */
  unsigned int   your_ref;

  /** Non-zero if this send bounces back to the sender as \ref
   *  wuss_EVENT_MESSAGE_BOUNCED when nobody acknowledges it, or if the
   *  window has gone by delivery time. */
  int            recorded;

  /** Payload, up to \ref wuss_MESSAGE_DATA_SIZE bytes; only the first \c
   *  size bytes are meaningful. \c data is placed after the header's four
   *  4-byte fields (action/my_ref/your_ref/recorded) so it lands on an
   *  8-byte boundary on a 64-bit ABI -- a payload type containing a pointer
   *  (e.g. \ref wuss_data_save_t) can then be cast from it safely. Keep the
   *  header's pointer fields grouped before the int-sized ones if this
   *  struct is ever reordered again. */
  unsigned char  data[wuss_MESSAGE_SIZE - sizeof(size_t) - sizeof(int) -
                       sizeof(wuss_task_t *) - sizeof(wuss_window_t *) -
                       sizeof(const void *) -
                       2 * sizeof(unsigned int) - sizeof(int)];
};

/** Size of a message's payload area (wuss_message_t::data). Defined after
 *  the struct so it can be measured directly rather than duplicating the
 *  header's field sizes (which \ref data's own bound above must still do,
 *  being inside the struct that defines it). */
#define wuss_MESSAGE_DATA_SIZE \
  (sizeof(((wuss_message_t *) 0)->data))

/**
 * Send a plain, fire-and-forget message. Queued; delivered no earlier than
 * the current entry point's queue drain (see the file overview).
 *
 * \param[in] sender   Sending task. Must not be NULL.
 * \param[in] window   Target window, or NULL to broadcast to every other
 *                     task, in registration order.
 * \param[in] action   Action code.
 * \param[in] data     Payload, copied in, or NULL if \p size is 0.
 * \param[in] size     Payload size in bytes.
 * \param[in] your_ref 0 for a fresh send, or the my_ref of a message this
 *                     one replies to (counts as acknowledging it if sent
 *                     from within that message's own handler).
 * \return \ref result_OK on success, \ref result_WUSS_MESSAGE_TOO_BIG if \p
 *         size exceeds \ref wuss_MESSAGE_DATA_SIZE, \ref result_OOM if the
 *         queue could not grow to hold it.
 */
result_t wuss_send(wuss_task_t   *sender,
                   wuss_window_t *window,
                   int            action,
                   const void    *data,
                   size_t         size,
                   unsigned int   your_ref);

/**
 * Send a recorded message: bounces back to the sender as \ref
 * wuss_EVENT_MESSAGE_BOUNCED, with the original message's fields, if the
 * recipient's handler does not acknowledge it (see wuss_acknowledge, or a
 * wuss_send/wuss_send_recorded made from within the handler with your_ref
 * set to *my_ref).
 *
 * \param[in]  sender   Sending task. Must not be NULL.
 * \param[in]  window   Target window, or NULL to broadcast; for a recorded
 *                      broadcast the first acknowledgement stops further
 *                      delivery.
 * \param[in]  action   Action code.
 * \param[in]  data     Payload, copied in, or NULL if \p size is 0.
 * \param[in]  size     Payload size in bytes.
 * \param[in]  your_ref 0 for a fresh send, or the my_ref of a message this
 *                      one replies to.
 * \param[out] my_ref   Filled with the reference assigned to this send, for
 *                      matching a later wuss_EVENT_MESSAGE_BOUNCED or reply
 *                      against it. May be NULL if not needed.
 * \return \ref result_OK on success, \ref result_WUSS_MESSAGE_TOO_BIG if \p
 *         size exceeds \ref wuss_MESSAGE_DATA_SIZE, \ref result_OOM if the
 *         queue could not grow to hold it.
 */
result_t wuss_send_recorded(wuss_task_t   *sender,
                            wuss_window_t *window,
                            int            action,
                            const void    *data,
                            size_t         size,
                            unsigned int   your_ref,
                            unsigned int  *my_ref);

/**
 * Where a message goes: a window, optionally narrowed to one of its icons.
 * The same shape as a RISC OS Wimp (window, icon) pair. Zero-initialise,
 * then set what applies:
 *
 *  - window only: as the \p window of wuss_send (NULL broadcasts); - window
 *  and icon: the window's task, with the icon in wuss_message::icon. The
 *  icon must belong to the window.
 *
 * An icon bar icon is addressed the same way: the window is the icon bar's
 * (as reported by wuss_EVENT_DRAG_END's drop) and the icon is its
 * wuss_iconbar_icon_t. It is delivered to the icon's owning task with window
 * == NULL, as for a task-view wuss_EVENT_ICON.
 *
 * An icon without a window is \ref result_BAD_ARG.
 */
typedef struct wuss_msg_target
{
  wuss_window_t *window;
  const void    *icon; /* a wuss_icon_t, or wuss_iconbar_icon_t on the bar */
}
wuss_msg_target_t;

/**
 * As \ref wuss_send, to a \ref wuss_msg_target_t. A message to an icon that
 * is deleted (or whose window closes) before delivery is dropped, and a
 * recorded one bounces.
 *
 * \param[in] target Destination; see \ref wuss_msg_target_t.
 * \return As wuss_send, or \ref result_BAD_ARG for a bad \p target.
 */
result_t wuss_send_to(wuss_task_t             *sender,
                      const wuss_msg_target_t *target,
                      int                      action,
                      const void              *data,
                      size_t                   size,
                      unsigned int             your_ref);

/**
 * As \ref wuss_send_recorded, to a \ref wuss_msg_target_t. Bounces to the
 * sender if the recipient does not acknowledge it, or if the window or icon
 * has gone by delivery time.
 *
 * \param[in] target Destination; see \ref wuss_msg_target_t.
 * \return As wuss_send_recorded, or \ref result_BAD_ARG for a bad \p target.
 */
result_t wuss_send_recorded_to(wuss_task_t             *sender,
                               const wuss_msg_target_t *target,
                               int                      action,
                               const void              *data,
                               size_t                   size,
                               unsigned int             your_ref,
                               unsigned int            *my_ref);

/**
 * Acknowledge a recorded message from within its own \ref wuss_EVENT_MESSAGE
 * handler, without sending any payload or reply of your own. Marks \p msg as
 * acknowledged so it is not bounced once the handler returns; sends nothing
 * and is never itself observed by any task. Calling this outside the handler
 * for \p msg has no defined effect -- the bounce decision is made when the
 * handler returns.
 *
 * \param[in] recipient Task acknowledging (must be the message's recipient).
 * \param[in] msg       The message being acknowledged.
 * \return \ref result_OK always.
 */
result_t wuss_acknowledge(wuss_task_t *recipient, const wuss_message_t *msg);

#ifdef __cplusplus
}
#endif

#endif /* WUSS_MESSAGE_H */
