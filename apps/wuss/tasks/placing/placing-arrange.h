/* wuss/tasks/placing/placing-arrange.h -- Placing's Arrange dialogue */

#ifndef TASKS_PLACING_ARRANGE_H
#define TASKS_PLACING_ARRANGE_H

#ifdef WUSS_APP

#include "base/result.h"
#include "wuss/component/dialogue.h"
#include "wuss/icon.h"
#include "wuss/window.h"

#include "../common/taskapp.h"

/* how to arrange images along one axis of the page */
typedef enum placing_arrange
{
  placing_ARRANGE_NONE,   /* leave them */
  placing_ARRANGE_START,  /* against the page's left or top */
  placing_ARRANGE_END,    /* against its right or bottom */
  placing_ARRANGE_CENTRE, /* centred on the page */
  placing_ARRANGE_SPREAD, /* one after another, spacing apart */
  placing_ARRANGE__LIMIT
}
placing_arrange_t;

#define placing_SPACING_EVEN (-1) /* spread them over the whole page */

typedef struct placing_axis
{
  placing_arrange_t arrange;
  int               spacing; /* pixels, or placing_SPACING_EVEN. Used only by
                              * placing_ARRANGE_SPREAD */
}
placing_axis_t;

/* an image's extent along an axis */
typedef struct placing_span
{
  int pos, size;
  int to; /* set by placing_arrange_spans: the new pos */
}
placing_span_t;

/* Work out where n spans go along an axis of a page of size page. A spread
 * keeps the spans' order along the axis. Given a spacing it starts from the
 * first span; an even one runs from edge to edge of the page, and overlaps the
 * spans if they do not fit. */
void placing_arrange_spans(const placing_axis_t *axis,
                           int                   page,
                           placing_span_t       *spans,
                           int                   n);

/* Called on Apply, before the menu closes. The parameter is the task's own
 * block type. */
typedef result_t (placing_arrange_fn_t)(void                 *instance,
                                        const placing_axis_t *horizontal,
                                        const placing_axis_t *vertical);

#define PLACING_ARRANGE_ICONS 18

typedef struct placing_arrangedlg
{
  wuss_dialogue_t      *dialogue;
  taskapp_instance_t   *instance;
  placing_arrange_fn_t *apply;
  placing_axis_t        axes[2]; /* last applied: horizontal, vertical */
  wuss_icon_t          *icons[PLACING_ARRANGE_ICONS];
}
placing_arrangedlg_t;

/* Build the hidden dialogue. Use wuss_dialogue_window(dlg->dialogue) as a menu
 * row's window, with wuss_MENU_ITEM_PRE_OPEN. */
result_t placing_arrangedlg_create(placing_arrangedlg_t *dlg,
                                   taskapp_instance_t   *instance,
                                   placing_arrange_fn_t *apply);

/* Free the dialogue. Safe to call again. */
void placing_arrangedlg_destroy(placing_arrangedlg_t *dlg);

/* Handle an event on the dialogue's window */
result_t placing_arrangedlg_event(placing_arrangedlg_t *dlg,
                                  const wuss_event_t   *event);

#endif /* WUSS_APP */

#endif /* TASKS_PLACING_ARRANGE_H */
