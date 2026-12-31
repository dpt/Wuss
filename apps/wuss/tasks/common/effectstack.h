/* wuss/tasks/common/effectstack.h -- an editable stack of bitmap effects */

#ifndef TASKS_EFFECTSTACK_H
#define TASKS_EFFECTSTACK_H

#include "base/result.h"
#include "framebuf/bitmap.h"
#include "framebuf/colour.h"
#include "framebuf/effects.h"
#include "framebuf/tonemap.h"

/* The elements are outside the guard, as Texturing's wuss-free sources save
 * and load them and its test runs them. */

#define EFFECTSTACK_LEVEL_MIN (-100)
#define EFFECTSTACK_LEVEL_MAX 200

/* the kinds of element in the stack; also the rows of the Add submenu */
typedef enum effectstack_type
{
  EFFECTSTACK_CLEAR,
  EFFECTSTACK_TONE,
  EFFECTSTACK_GREY,
  EFFECTSTACK_BLUR,
  EFFECTSTACK_SHARPEN,
  EFFECTSTACK_EXPAND,
  EFFECTSTACK_EQUALISE,
  EFFECTSTACK_HUE,
  EFFECTSTACK_INVERT,
  EFFECTSTACK_MEDIAN,
  EFFECTSTACK_ERODE,
  EFFECTSTACK_DILATE,
  EFFECTSTACK_EDGES,
  EFFECTSTACK__LIMIT
}
effectstack_type_t;

/* Hue's settings, as effects_hue_apply takes them */
typedef struct effectstack_hue
{
  int hue;        /* -180 to 180 */
  int saturation; /* 0 to effects_hue_MAX_SATURATION; 100 is no change */
  int lightness;  /* -100 to 100 */
}
effectstack_hue_t;

/* one effect in the stack */
typedef struct effectstack_element
{
  effectstack_type_t type;
  union
  {
    colour_t clear;
    struct
    {
      effects_blur_method_t method;
      int                   amount;
    }
    blur;
    effectstack_hue_t hue;
    int               radius;   /* of Median, Erode and Dilate */
    int               strength; /* of Edges, a percentage */
    tonemap_t        *tone; /* owned */
  }
  u;
}
effectstack_element_t;

/* Run one element from src, of a 32bpp format, into dst, which may be the
 * same bitmap. With wrap, the effects that look at nearby pixels read across
 * each edge to the opposite one, so that a tile stays a tile. Otherwise they
 * repeat the edge pixels. */
result_t effectstack_apply_element(const effectstack_element_t *el,
                                   int                          wrap,
                                   const bitmap_t              *src,
                                   bitmap_t                    *dst);

#ifdef WUSS_APP

#include "utils/rng.h"
#include "wuss/gadget/gridview.h"
#include "wuss/icon-spec.h"
#include "wuss/menu.h"
#include "wuss/window.h"

#include "taskapp.h"

#define EFFECTSTACK_LABEL_LEN 32 /* longest list label, with NUL */
#define EFFECTSTACK_PANE_NICONS 9 /* Add label and arrow, Edit, Delete,
                                   * level row, Reset, Apply */

/* The stack or its level changed: the owner calls effectstack_run again
 * (rechain is zero when only the level moved) and redraws. */
typedef void (effectstack_changed_fn_t)(void *opaque, int rechain);

/* The Apply button was clicked: the owner makes the result permanent, then
 * calls effectstack_reset. */
typedef void (effectstack_apply_fn_t)(void *opaque);

/* A task's stack of framebuf/effects functions, run top to bottom over a
 * 32bpp source, the outcome blended with the source by the level (-100% to
 * 200%). The stack is shown in a list window: pick elements, drag them to
 * reorder them. A pane under the list holds Add, Edit and Delete buttons, the
 * level, a Reset button (Escape) and, if the owner gave an apply function,
 * an Apply button (Return). Embed one in the task and route its events
 * through effectstack_event. */
typedef struct effectstack
{
  taskapp_instance_t       *base;
  effectstack_changed_fn_t *changed;
  effectstack_apply_fn_t   *apply; /* NULL: no Apply */
  void                     *opaque;

  effectstack_element_t    *elements; /* owned */
  int                       nelements;
  int                       allocated;
  int                       level;  /* percent of the chain in the result */
  int                       wrap;   /* the source is a tile; the owner may set
                                     * this after effectstack_init */
  struct effectstack       *undo;   /* owned: the elements and level before
                                     * the last change, or NULL */
  rng_t                     rng;    /* for Randomise and Mutate */
  bitmap_t                  chain;  /* owned base: source through stack */
  bitmap_t                  result; /* owned base: chain blended */

  wuss_window_t            *list_window;
  wuss_gridview_t          *list;
  char                      label[EFFECTSTACK_LABEL_LEN]; /* item callback */
  const bitmap_t           *glyphs[EFFECTSTACK__LIMIT]; /* borrowed */
  int                       drag_index; /* element being dragged, or -1 */

  wuss_window_t            *pane; /* under the list; closes with it */
  wuss_icon_t              *pane_icons[EFFECTSTACK_PANE_NICONS]; /* no
                                   * Apply without apply */
  wuss_slider_row_t         level_row;

  wuss_menu_item_t          add_items[EFFECTSTACK__LIMIT];
  wuss_menu_t               add_menu;
  struct effectstack_edit  *edit; /* the editing dialogues */
}
effectstack_t;

/* Make the stack, empty at level 100%, and its hidden dialogues. apply may be
 * NULL, for no Apply button. */
result_t effectstack_init(effectstack_t            *stack,
                          taskapp_instance_t       *base,
                          effectstack_changed_fn_t *changed,
                          effectstack_apply_fn_t   *apply,
                          void                     *opaque);

/* Free the stack, its bitmaps, dialogues and list gadget. */
void effectstack_destroy(effectstack_t *stack);

/* Run the stack over source into chain (if rechain), then blend source and
 * chain into result by the level. mask, a y8 bitmap the size of source or
 * NULL, limits the result further: source + (chain - source) * level * m /
 * 255. chain and result are reallocated to match source's size and format
 * when they differ. */
result_t effectstack_run(effectstack_t  *stack,
                         const bitmap_t *source,
                         const bitmap_t *mask,
                         int             rechain);

/* Open the list window beside window, or bring it to the front. */
result_t effectstack_open(effectstack_t *stack, wuss_window_t *window);

/* Close the list window, if open, as when its owner goes. */
void effectstack_close(effectstack_t *stack);

/* Append copies of from's elements to stack, a new one not yet opened, and
 * take on its level. Runs nothing. On failure stack holds what was copied. */
result_t effectstack_copy(effectstack_t *stack, const effectstack_t *from);

/* Empty the stack and reset the level to 100%. */
void effectstack_reset(effectstack_t *stack);

/* Replace the stack with two to four different effects at random settings, at
 * level 100%. Never picks Clear, which would hide the image. */
result_t effectstack_randomise(effectstack_t *stack);

/* Nudge the settings of every effect that has some; can_mutate is zero when
 * none has. */
int effectstack_can_mutate(const effectstack_t *stack);
void effectstack_mutate(effectstack_t *stack);

/* Swap the stack with the one before the last add, delete, move, reset,
 * randomise or mutate, so that a second undo puts it back. A change of
 * settings or level is not kept on its own. */
int effectstack_can_undo(const effectstack_t *stack);
void effectstack_undo(effectstack_t *stack);

/* Drop the undo, as when the source it ran over has gone. */
void effectstack_forget(effectstack_t *stack);

/* Handle event for the list window, its pane, the dialogues and the menus
 * the pane opens. Return non-zero when it was the stack's, with *rc set. A
 * MENU click on the list window is left to the owner. */
int effectstack_event(effectstack_t      *stack,
                      wuss_window_t      *window,
                      const wuss_event_t *event,
                      result_t           *rc);

#endif /* WUSS_APP */

#endif /* TASKS_EFFECTSTACK_H */
