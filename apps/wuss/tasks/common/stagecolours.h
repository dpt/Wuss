/* wuss/tasks/common/stagecolours.h -- a stage's colours and their submenu */

#ifndef TASKS_STAGECOLOURS_H
#define TASKS_STAGECOLOURS_H

#include "base/utils.h"
#include "framebuf/colour.h"
#include "geom/stage.h"
#include "wuss/component/colourmenu.h"
#include "wuss/wuss.h"

/* the colours of a stage_generate stage, for a task to embed, and a "Colours"
 * submenu over them. Route events to list, as for any wuss_colourlist_t */
typedef struct stagecolours
{
  colour_t          pasteboard; /* outside the page */
  colour_t         *paper;      /* borrowed: the task's own field */
  colour_t          shadow;
  colour_t          border;
  wuss_colourlist_t list;
}
stagecolours_t;

/* set sc's colours, and *paper, to the usual ones and build its submenu. Both
 * must stay at a fixed address */
static inline void stagecolours_init(stagecolours_t *sc,
                                     const wuss_t   *wuss,
                                     colour_t       *paper)
{
  static const char *const names[] =
  {
    "Pasteboard", "Paper", "Shadow", "Border"
  };

  colour_t *fields[NELEMS(names)];

  sc->pasteboard = colour_rgb(192, 192, 192); /* light grey */
  sc->paper      = paper;
  *paper         = colour_rgb(255, 255, 255);
  sc->shadow     = colour_rgb(96, 96, 96); /* dark grey */
  sc->border     = colour_rgb(0, 0, 0);

  fields[0] = &sc->pasteboard;
  fields[1] = sc->paper;
  fields[2] = &sc->shadow;
  fields[3] = &sc->border;
  (void) wuss_colourlist_init(&sc->list, wuss, NELEMS(names), fields, names);
}

/* the colour of a stage box of this kind */
static inline colour_t stagecolours_get(const stagecolours_t *sc,
                                        stageboxkind_t        kind)
{
  switch (kind)
  {
  case stageboxkind_STROKE:
    return sc->border;

  case stageboxkind_SHADOW:
    return sc->shadow;

  case stageboxkind_CONTENT:
  case stageboxkind_MARGIN:
    return *sc->paper;

  default:
    return sc->pasteboard;
  }
}

#endif /* TASKS_STAGECOLOURS_H */
