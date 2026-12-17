/* wuss/tasks/common/histview.h -- a window showing an image's histogram */

#ifndef TASKS_HISTVIEW_H
#define TASKS_HISTVIEW_H

#ifdef WUSS_APP

#include "base/result.h"
#include "framebuf/bitmap.h"
#include "framebuf/effects.h"
#include "wuss/menu.h"
#include "wuss/window.h"

#include "taskapp.h"

/* the rows of the Components menu */
enum
{
  HISTVIEW_LUMA,
  HISTVIEW_RED,
  HISTVIEW_GREEN,
  HISTVIEW_BLUE,
  HISTVIEW__LIMIT
};

#define HISTVIEW_PANE_NICONS 3 /* Cumulative, Components label and arrow */

/* A window plotting the histogram of a 32bpp bitmap above a grey ramp: luma
 * by default, or any mix of luma, red, green and blue, chosen from the
 * Components menu; unticking the last shows luma again. One component is
 * drawn filled, several as outlines, all to one scale. Cumulative plots the
 * running totals instead, with lines at the quartiles. The owner opens it beside a window, calls histview_update
 * when the bitmap changes and routes its events through histview_event. */
typedef struct histview
{
  taskapp_instance_t *base;
  wuss_window_t      *window; /* NULL when closed */
  wuss_window_t      *pane;   /* under the plot; closes with it */
  wuss_icon_t        *pane_icons[HISTVIEW_PANE_NICONS];

  effects_histogram_t hist;
  unsigned short      heights[HISTVIEW__LIMIT][256]; /* plotted, by row */
  unsigned int        components; /* bit per Components row */
  int                 cumulative;

  wuss_menu_item_t    items[HISTVIEW__LIMIT];
  wuss_menu_t         menu;
}
histview_t;

/* Make the view, closed, showing luma. */
void histview_init(histview_t *hv, taskapp_instance_t *base);

/* Count bm and show it in the window, opening the window beside parent or
 * bringing it to the front. */
result_t histview_open(histview_t     *hv,
                       wuss_window_t  *parent,
                       const bitmap_t *bm);

/* Count bm again and redraw, if the window is open. */
void histview_update(histview_t *hv, const bitmap_t *bm);

/* Close the window, if open, as when its owner goes. */
void histview_close(histview_t *hv);

/* Handle event for the window, its pane and the Components menu. Return
 * non-zero when the event was the view's, with *rc set. A MENU click on the
 * window is left to the owner. */
int histview_event(histview_t         *hv,
                   wuss_window_t      *window,
                   const wuss_event_t *event,
                   result_t           *rc);

#endif /* WUSS_APP */

#endif /* TASKS_HISTVIEW_H */
