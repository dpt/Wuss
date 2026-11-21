/* wuss/tasks/common/toneedit.h -- tone map editing dialogue */

#ifndef TASKS_TONEEDIT_H
#define TASKS_TONEEDIT_H

#ifdef WUSS_APP

#include "base/result.h"
#include "framebuf/tonemap.h"
#include "wuss/component/dialogue.h"
#include "wuss/wuss.h"

/* A dialogue that edits a tonemap_t: channel radios, a plot of the curve,
 * sliders for gamma, brightness, contrast, bias and gain, Invert and Reflect
 * options, and Reset. It edits the map set by toneedit_set_map in place and
 * tells the owner of every change.
 *
 * The dialogue's window is on the owner's task, hidden, with no close icon:
 * show it as a menu leaf or with wuss_menu_open_window. The owner sends
 * wuss_EVENT_PRE_SHOW to wuss_dialogue_handle_pre_show, which refills it
 * from the map, wuss_EVENT_ICON to toneedit_icon and wuss_EVENT_CLOSE to
 * wuss_dialogue_handle_close. */

typedef struct toneedit toneedit_t;

/* the map has changed */
typedef void (toneedit_changed_fn_t)(void *opaque);

/* make the dialogue, hidden, on task. fn may be NULL */
result_t toneedit_create(wuss_t                *wuss,
                         wuss_task_t           *task,
                         toneedit_changed_fn_t *fn,
                         void                  *opaque,
                         toneedit_t           **out);

/* free the dialogue; safe to pass NULL */
void toneedit_destroy(toneedit_t *edit);

/* the map to edit, borrowed, or NULL for none. refills nothing: the next
 * wuss_EVENT_PRE_SHOW does */
void toneedit_set_map(toneedit_t *edit, tonemap_t *map);

/* the dialogue, for its window and the events above */
wuss_dialogue_t *toneedit_dialogue(const toneedit_t *edit);

/* a wuss_EVENT_ICON on the dialogue's window */
result_t toneedit_icon(toneedit_t *edit, const wuss_event_t *event);

#endif /* WUSS_APP */

#endif /* TASKS_TONEEDIT_H */
