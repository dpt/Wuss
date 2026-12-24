/* wuss/tasks/framing/framing-arrange.h -- Framing's Arrange dialogue */

#ifndef TASKS_FRAMING_ARRANGE_H
#define TASKS_FRAMING_ARRANGE_H

#ifdef WUSS_APP

#include "base/result.h"
#include "wuss/component/dialogue.h"
#include "wuss/icon.h"
#include "wuss/window.h"

#include "../common/taskapp.h"

/* how to arrange images along one axis of the page */
typedef enum framing_arrange
{
  framing_ARRANGE_NONE,   /* leave them */
  framing_ARRANGE_START,  /* against the page's left or top */
  framing_ARRANGE_END,    /* against its right or bottom */
  framing_ARRANGE_CENTRE, /* centred on the page */
  framing_ARRANGE_SPREAD, /* one after another, spacing apart */
  framing_ARRANGE__LIMIT
}
framing_arrange_t;

#define framing_SPACING_EVEN (-1) /* spread them over the whole page */

typedef struct framing_axis
{
  framing_arrange_t arrange;
  int               spacing; /* pixels, or framing_SPACING_EVEN. Used only by
                              * framing_ARRANGE_SPREAD */
}
framing_axis_t;

/* an image's extent along an axis */
typedef struct framing_span
{
  int pos, size;
  int to; /* set by framing_arrange_spans: the new pos */
}
framing_span_t;

/* Work out where n spans go along an axis of a page of size page. A spread
 * keeps the spans' order along the axis. Given a spacing it starts from the
 * first span; an even one runs from edge to edge of the page, and overlaps the
 * spans if they do not fit. */
void framing_arrange_spans(const framing_axis_t *axis,
                           int                   page,
                           framing_span_t       *spans,
                           int                   n);

/* The multiple of grid nearest to pos that is in lo to hi inclusive, or pos
 * limited to that range if it holds none */
int framing_snap(int pos, int grid, int lo, int hi);

/* Called on Apply, before the menu closes. The parameter is the task's own
 * block type. */
typedef result_t (framing_arrange_fn_t)(void                 *instance,
                                        const framing_axis_t *horizontal,
                                        const framing_axis_t *vertical);

#define FRAMING_ARRANGE_ICONS 18

typedef struct framing_arrangedlg
{
  wuss_dialogue_t      *dialogue;
  taskapp_instance_t   *instance;
  framing_arrange_fn_t *apply;
  framing_axis_t        axes[2]; /* last applied: horizontal, vertical */
  wuss_icon_t          *icons[FRAMING_ARRANGE_ICONS];
}
framing_arrangedlg_t;

/* Build the hidden dialogue. Use wuss_dialogue_window(dlg->dialogue) as a menu
 * row's window, with wuss_MENU_ITEM_PRE_OPEN. */
result_t framing_arrangedlg_create(framing_arrangedlg_t *dlg,
                                   taskapp_instance_t   *instance,
                                   framing_arrange_fn_t *apply);

/* Free the dialogue. Safe to call again. */
void framing_arrangedlg_destroy(framing_arrangedlg_t *dlg);

/* Handle an event on the dialogue's window */
result_t framing_arrangedlg_event(framing_arrangedlg_t *dlg,
                                  const wuss_event_t   *event);

#endif /* WUSS_APP */

#endif /* TASKS_FRAMING_ARRANGE_H */
