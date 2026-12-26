/* wuss/component/colourramp.c -- colour ramp editor dialogue */

#include <stdlib.h>
#include <string.h>

#ifdef FORTIFY
#include "fortify/fortify.h"
#endif

#include "base/result.h"
#include "base/utils.h"
#include "framebuf/colour.h"
#include "framebuf/colourspace.h"
#include "framebuf/screen.h"
#include "geom/box.h"

#include "wuss/icon.h"
#include "wuss/icon-spec.h"
#include "wuss/task.h"
#include "wuss/window.h"
#include "wuss/gadget/stringset.h"

#include "wuss/component/colourpicker.h"
#include "wuss/component/colourramp.h"
#include "wuss/component/dialogue.h"

#include "../core/types.h"
#include "../icon.h"

/* ----------------------------------------------------------------------- */

#define CR_N       256 /* ramp entries, one pixel each across the strip */
#define CR_STRIP_H 24
#define CR_HALF    4   /* a marker's half width */
#define CR_MARK_W  (2 * CR_HALF + 1)
#define CR_MARK_H  10

/* the blend names, indexed by colourspace_blend_t */
static const char *const cr_blend_names[colourspace_BLEND__COUNT] =
{
  "RGB", "Linear RGB", "HSV", "HSL", "OKLab"
};

struct wuss_colourramp
{
  alloc_t                       alloc;  /* copied hooks */
  wuss_t                       *wuss;
  wuss_task_t                  *task;
  wuss_window_t                *window; /* ours, not the dialogue's */
  wuss_dialogue_t              *dialogue;
  wuss_colourramp_changed_fn_t *fn;
  void                         *opaque;
  wuss_colourpicker_t          *picker; /* made on first use */
  colour_stop_t                 stops[WUSS_COLOURRAMP_MAX_STOPS];
  int                           nstops;
  colour_stop_t                 old[WUSS_COLOURRAMP_MAX_STOPS];
  int                           nold;
  colourspace_blend_t           blend;    /* the model stops blend through */
  colourspace_blend_t           oldblend;
  int                           selected; /* stop index, or -1 */
  int                           editing;  /* stop the picker edits, or -1 */
  int                           dragging;
  colour_t                      ramp[CR_N];
  box_t                         strip;    /* content space, CR_N wide */
  box_t                         track;    /* the markers, under the strip */
  wuss_stringset_t             *blend_set;
  wuss_icon_t                  *cancel;
  wuss_icon_t                  *ok;
};

/* ----------------------------------------------------------------------- */

/* every box in the window, for the current system font */
typedef struct
{
  size2d_t size;
  box_t    strip;
  box_t    track;
  box_t    blend;
  box_t    cancel;
  box_t    ok;
}
cr_boxes_t;

/* From the top: the strip, the marker track, the Blend string set, then
 * Cancel and OK. The strip is inset by half a marker so the end markers
 * fit. */
static void cr_layout(const wuss_t *wuss, cr_boxes_t *b)
{
  int primary, secondary;
  int cancel_w, ok_w, blend_w, width;
  int x, y;

  primary   = wuss_std_height(wuss, wuss_STD_PRIMARY_BUTTON);
  secondary = wuss_std_height(wuss, wuss_STD_SECONDARY_BUTTON);

  cancel_w = wuss__button_width(wuss, "Cancel",
                                wuss_STD_SECONDARY_BUTTON_BORDER);
  ok_w     = wuss__button_width(wuss, "Set", wuss_STD_PRIMARY_BUTTON_BORDER);
  ok_w     = MAX(ok_w, cancel_w);

  /* the title, then a field fitting the widest name, then the arrow */
  blend_w = wuss__button_width(wuss, "Blend", 0) + 2 * wuss_STD_GAP +
            wuss__button_width(wuss, "Linear RGB",
                               wuss_STD_SECONDARY_BUTTON_BORDER) +
            wuss_STD_GLYPH_SIZE;

  width = CR_N + 2 * CR_HALF;
  width = MAX(width, cancel_w + wuss_STD_GAP + ok_w);
  width = MAX(width, blend_w);
  width += 2 * wuss_STD_INSET;

  x = wuss_STD_INSET + CR_HALF;
  y = wuss_STD_INSET + 1; /* room for the strip's outline */
  b->strip = (box_t) BOX_POS_SIZE(x, y, CR_N, CR_STRIP_H);
  y += CR_STRIP_H + 2;
  b->track = (box_t) BOX_POS_SIZE(x - CR_HALF, y, CR_N + 2 * CR_HALF,
                                  CR_MARK_H);

  y += CR_MARK_H + wuss_STD_GAP;
  b->blend = (box_t) BOX_POS_SIZE(wuss_STD_INSET, y, blend_w, secondary);

  y += secondary + wuss_STD_GAP;
  x  = width - wuss_STD_INSET - ok_w;
  b->cancel = (box_t) BOX_POS_SIZE(x - wuss_STD_GAP - cancel_w,
                                   y + (primary - secondary) / 2,
                                   cancel_w, secondary);
  b->ok     = (box_t) BOX_POS_SIZE(x, y, ok_w, primary);

  b->size = SIZE2D(width, y + primary + wuss_STD_INSET);
}

/* ----------------------------------------------------------------------- */

static void cr_invalidate(wuss_colourramp_t *ramp)
{
  box_t box;

  box     = ramp->strip;
  box.x0  = ramp->track.x0;
  box.x1  = ramp->track.x1;
  box.y0 -= 1;
  box.y1  = ramp->track.y1;
  wuss_window_invalidate(ramp->window, &box);
}

/* the stops have changed: rebuild the ramp, repaint and report. The
 * callback comes last: it may destroy the ramp. Returns the callback's
 * result. */
static result_t cr_changed(wuss_colourramp_t *ramp)
{
  colourspace_ramp(ramp->stops, ramp->nstops, ramp->ramp, CR_N, ramp->blend);
  cr_invalidate(ramp);

  return ramp->fn(ramp->stops, ramp->nstops, ramp->blend, ramp->opaque);
}

/* wuss_stringset_changed_fn_t for the blend */
static result_t cr_blend_changed(wuss_stringset_t *stringset,
                                 int               index,
                                 void             *opaque)
{
  wuss_colourramp_t *ramp;

  NOT_USED(stringset);

  ramp        = opaque;
  ramp->blend = (colourspace_blend_t) index;

  return cr_changed(ramp);
}

static void cr_set(wuss_colourramp_t   *ramp,
                   const colour_stop_t *stops,
                   int                  nstops)
{
  int i;

  memcpy(ramp->stops, stops, (size_t) nstops * sizeof(*stops));
  for (i = 0; i < nstops; i++)
    ramp->stops[i].colour.primary |= 0xFF000000u; /* opaque */
  ramp->nstops   = nstops;
  ramp->selected = -1;
  ramp->dragging = 0;
  if (ramp->editing >= 0)
  {
    ramp->editing = -1;
    wuss_colourpicker_close(ramp->picker);
  }
}

/* swap neighbouring stops, keeping the picker on the stop it edits */
static void cr_swap(wuss_colourramp_t *ramp, int i, int j)
{
  colour_stop_t t;

  t              = ramp->stops[i];
  ramp->stops[i] = ramp->stops[j];
  ramp->stops[j] = t;
  if (ramp->editing == i)
    ramp->editing = j;
  else if (ramp->editing == j)
    ramp->editing = i;
}

/* move the selected stop, changing places with any it passes */
static result_t cr_move(wuss_colourramp_t *ramp, unsigned int pos)
{
  int s;

  s = ramp->selected;
  if (ramp->stops[s].pos == pos)
    return result_OK;

  ramp->stops[s].pos = pos;
  for (; s > 0 && ramp->stops[s - 1].pos > pos; s--)
    cr_swap(ramp, s, s - 1);
  for (; s < ramp->nstops - 1 && ramp->stops[s + 1].pos < pos; s++)
    cr_swap(ramp, s, s + 1);
  ramp->selected = s;

  return cr_changed(ramp);
}

/* add a stop at pos, in the ramp's colour there, and select it */
static result_t cr_add(wuss_colourramp_t *ramp, unsigned int pos)
{
  int i;

  if (ramp->nstops == WUSS_COLOURRAMP_MAX_STOPS)
    return result_OK;

  for (i = 0; i < ramp->nstops && ramp->stops[i].pos <= pos; i++)
    ;
  memmove(&ramp->stops[i + 1], &ramp->stops[i],
          (size_t) (ramp->nstops - i) * sizeof(ramp->stops[0]));
  ramp->stops[i].pos    = pos;
  ramp->stops[i].colour = ramp->ramp[pos];
  ramp->nstops++;
  if (ramp->editing >= i)
    ramp->editing++;
  ramp->selected = i;
  ramp->dragging = 1;
  wuss_window_set_pointer(ramp->window, wuss_POINTER_SHAPE_GRAB);

  return cr_changed(ramp);
}

static result_t cr_delete(wuss_colourramp_t *ramp, int i)
{
  if (ramp->nstops <= 2)
    return result_OK;

  memmove(&ramp->stops[i], &ramp->stops[i + 1],
          (size_t) (ramp->nstops - i - 1) * sizeof(ramp->stops[0]));
  ramp->nstops--;
  if (ramp->editing == i)
  {
    ramp->editing = -1;
    wuss_colourpicker_close(ramp->picker);
  }
  else if (ramp->editing > i)
  {
    ramp->editing--;
  }
  if (ramp->selected == i)
    ramp->selected = -1;
  else if (ramp->selected > i)
    ramp->selected--;

  return cr_changed(ramp);
}

static result_t cr_picked(colour_t colour, void *opaque)
{
  wuss_colourramp_t *ramp;

  ramp = opaque;

  if (ramp->editing < 0)
    return result_OK;

  ramp->stops[ramp->editing].colour = colour;

  return cr_changed(ramp);
}

/* open the colour picker on stop i */
static result_t cr_edit(wuss_colourramp_t *ramp, int i)
{
  result_t rc;

  if (ramp->picker == NULL)
  {
    /* the picker belongs to the same app as the ramp */
    wuss_set_task_parent(ramp->wuss, wuss_task_get_root(ramp->task));
    rc = wuss_colourpicker_create(ramp->wuss, "Stop colour", cr_picked, ramp,
                                  &ramp->picker);
    wuss_set_task_parent(ramp->wuss, NULL);
    if (rc != result_OK)
      return rc;
  }

  ramp->editing = i;

  return wuss_colourpicker_open(ramp->picker, ramp->stops[i].colour);
}

/* ----------------------------------------------------------------------- */

/* the stop whose marker is under p, preferring the selected one, or -1 */
static int cr_hit_stop(const wuss_colourramp_t *ramp, point_t p)
{
  int best;
  int bestd;
  int i;
  int d;

  if (p.y < ramp->track.y0 || p.y >= ramp->track.y1)
    return -1;

  best  = -1;
  bestd = CR_HALF + 1;
  for (i = 0; i < ramp->nstops; i++)
  {
    d = abs(p.x - (ramp->strip.x0 + (int) ramp->stops[i].pos));
    if (d < bestd || (d == bestd && i == ramp->selected))
    {
      best  = i;
      bestd = d;
    }
  }

  return best;
}

static unsigned int cr_pos(const wuss_colourramp_t *ramp, point_t p)
{
  return (unsigned int) CLAMP(p.x - ramp->strip.x0, 0, CR_N - 1);
}

/* the pointer is a grab over a stop */
static void cr_hover(wuss_colourramp_t *ramp, point_t p)
{
  wuss_window_set_pointer(ramp->window, cr_hit_stop(ramp, p) >= 0
                                        ? wuss_POINTER_SHAPE_GRAB
                                        : wuss_POINTER_SHAPE_ARROW);
}

static result_t cr_mouse(wuss_colourramp_t *ramp, const wuss_event_t *event)
{
  point_t       p;
  wuss_button_t button;
  int           hit;

  p      = event->data.mouse.point;
  button = event->data.mouse.button;

  switch (event->data.mouse.action)
  {
  case wuss_MOUSE_MOVE:
    if (ramp->dragging && ramp->selected >= 0)
      return cr_move(ramp, cr_pos(ramp, p));
    cr_hover(ramp, p);
    return result_OK;

  case wuss_MOUSE_UP:
    ramp->dragging = 0;
    cr_hover(ramp, p);
    return result_OK;

  default:
    break;
  }

  hit = cr_hit_stop(ramp, p);

  if (button & wuss_BUTTON_ADJUST)
  {
    if (hit >= 0)
      return cr_delete(ramp, hit);
    return result_OK;
  }

  if ((button & wuss_BUTTON_SELECT) == 0)
    return result_OK;

  if (hit >= 0)
  {
    ramp->selected = hit;
    cr_invalidate(ramp);
    if (button & wuss_BUTTON_DOUBLE)
      return cr_edit(ramp, hit);
    ramp->dragging = 1;
    wuss_window_set_pointer(ramp->window, wuss_POINTER_SHAPE_GRAB);
    return result_OK;
  }

  if (box_contains_point(&ramp->strip, p.x, p.y) ||
      box_contains_point(&ramp->track, p.x, p.y))
    return cr_add(ramp, cr_pos(ramp, p));

  return result_OK;
}

static void cr_redraw(const wuss_colourramp_t *ramp,
                      const wuss_event_t      *event)
{
  screen_t *scr;
  int       ox, oy;
  colour_t  black;
  colour_t  white;
  int       i;
  int       s;
  int       x, y;

  scr   = event->data.redraw.scr;
  ox    = event->data.redraw.bounds->x0 - event->data.redraw.scroll.x;
  oy    = event->data.redraw.bounds->y0 - event->data.redraw.scroll.y;
  black = colour_rgb(0x00, 0x00, 0x00);
  white = colour_rgb(0xFF, 0xFF, 0xFF);

  for (i = 0; i < CR_N; i++)
    screen_fill_rect(scr, ox + ramp->strip.x0 + i, oy + ramp->strip.y0,
                     SIZE2D(1, CR_STRIP_H), ramp->ramp[i]);
  screen_draw_rect(scr, ox + ramp->strip.x0 - 1, oy + ramp->strip.y0 - 1,
                   SIZE2D(CR_N + 2, CR_STRIP_H + 2), black);

  /* the selected marker last, so it shows on top */
  for (i = 0; i <= ramp->nstops; i++)
  {
    if (i == ramp->nstops)
      s = ramp->selected;
    else
      s = (i == ramp->selected) ? -1 : i;
    if (s < 0)
      continue;

    x = ox + ramp->strip.x0 + (int) ramp->stops[s].pos - CR_HALF;
    y = oy + ramp->track.y0;
    screen_fill_rect(scr, x, y, SIZE2D(CR_MARK_W, CR_MARK_H),
                     ramp->stops[s].colour);
    screen_draw_rect(scr, x, y, SIZE2D(CR_MARK_W, CR_MARK_H), black);
    if (s == ramp->selected)
      screen_draw_rect(scr, x + 1, y + 1,
                       SIZE2D(CR_MARK_W - 2, CR_MARK_H - 2), white);
  }
}

/* ----------------------------------------------------------------------- */

static result_t cr_action_ok(wuss_button_t button, void *opaque)
{
  wuss_colourramp_t *ramp;

  ramp = opaque;

  if (button & wuss_BUTTON_ADJUST)
  {
    memcpy(ramp->old, ramp->stops, sizeof(ramp->old));
    ramp->nold     = ramp->nstops;
    ramp->oldblend = ramp->blend;
    return result_OK;
  }

  wuss_colourramp_close(ramp);

  return result_OK;
}

static result_t cr_action_cancel(wuss_button_t button, void *opaque)
{
  wuss_colourramp_t *ramp;

  ramp = opaque;

  cr_set(ramp, ramp->old, ramp->nold);
  ramp->blend = ramp->oldblend;
  (void) wuss_stringset_set_index(ramp->blend_set, (int) ramp->blend);
  if (!(button & wuss_BUTTON_ADJUST))
    (void) wuss_dialogue_hide(ramp->dialogue);

  return cr_changed(ramp);
}

/* re-lay out for a new system font: move the buttons and refit the window */
static result_t cr_relayout(wuss_colourramp_t *ramp)
{
  result_t   rc;
  cr_boxes_t b;

  cr_layout(ramp->wuss, &b);

  rc = wuss_window_set_min_size(ramp->window, b.size);
  if (rc != result_OK)
    return rc;

  rc = wuss_window_set_doc(ramp->window, b.size);
  if (rc != result_OK)
    return rc;

  rc = wuss_window_resize(ramp->window, b.size);
  if (rc != result_OK)
    return rc;

  wuss_stringset_set_bbox(ramp->blend_set, &b.blend);
  wuss_icon_set_bbox(ramp->window, ramp->cancel, &b.cancel);
  wuss_icon_set_bbox(ramp->window, ramp->ok, &b.ok);
  ramp->strip = b.strip;
  ramp->track = b.track;

  return result_OK;
}

/* The ramp's own task: not autoclose, so it survives its window being
 * hidden and shown again; wuss_colourramp_destroy frees it. */
static result_t cr_task_handle(wuss_window_t      *window,
                               const wuss_event_t *event,
                               void               *task_data)
{
  result_t           rc;
  wuss_colourramp_t *ramp;

  NOT_USED(window);

  ramp = task_data;

  switch (event->kind)
  {
  case wuss_EVENT_REDRAW:
    cr_redraw(ramp, event);
    return result_OK;

  case wuss_EVENT_MOUSE:
    return cr_mouse(ramp, event);

  case wuss_EVENT_ICON:
  case wuss_EVENT_MENU_SELECT:
    rc = result_OK;
    if (!wuss_stringset_handle_event(ramp->blend_set, event, &rc) &&
        event->kind == wuss_EVENT_ICON)
      (void) wuss_dialogue_handle_icon(ramp->dialogue, event, &rc);
    return rc;

  case wuss_EVENT_MENU_CLOSED:
    (void) wuss_stringset_handle_event(ramp->blend_set, event, &rc);
    return result_OK;

  case wuss_EVENT_KEY:
    rc = result_WUSS_KEY_UNCLAIMED;
    (void) wuss_dialogue_handle_key(ramp->dialogue, event, &rc);
    return rc;

  case wuss_EVENT_PRE_CLOSE:
    return wuss_dialogue_handle_pre_close(ramp->dialogue);

  case wuss_EVENT_RELAYOUT:
    return cr_relayout(ramp);

  default:
    return result_OK;
  }
}

/* ----------------------------------------------------------------------- */

static result_t cr_build(wuss_colourramp_t *ramp, const char *title)
{
  result_t               rc;
  cr_boxes_t             b;
  box_t                  content;
  wuss_icon_spec_t       specs[2];
  wuss_icon_t           *made[2];
  wuss_dialogue_action_t actions[2];

  cr_layout(ramp->wuss, &b);
  ramp->strip = b.strip;
  ramp->track = b.track;

  /* the window is made here, not by wuss_dialogue_create, since that one
   * skips the task's redraw and the strip is painted from it */
  content = (box_t) BOX_POS_SIZE(0, 0, b.size.w, b.size.h);
  rc = wuss_window_create(ramp->task,
                          &content,
                          title != NULL ? title : "Colour ramp",
                          wuss_WINDOW_HIDDEN | wuss_WINDOW_FOCUSABLE,
                          wuss_BACKDROP_COLOUR(wuss_COLOUR_WINDOW),
                          b.size,
                          b.size,
                          &ramp->window);
  if (rc != result_OK)
    return rc;

  rc = wuss_dialogue_create_on_window(ramp->window, NULL, ramp,
                                      &ramp->dialogue);
  if (rc != result_OK)
    return rc;

  wuss_icon_spec_action(&specs[0], b.cancel, "Cancel", 0);
  wuss_icon_spec_action(&specs[1], b.ok, "Set", 1);

  rc = wuss_icon_create_array(ramp->window, specs, 2, made);
  if (rc != result_OK)
    return rc;

  ramp->cancel = made[0];
  ramp->ok     = made[1];

  actions[0].icon = ramp->cancel;
  actions[0].fn   = cr_action_cancel;
  actions[1].icon = ramp->ok;
  actions[1].fn   = cr_action_ok;

  wuss_dialogue_set_cancel(ramp->dialogue, actions[0].icon);

  rc = wuss_dialogue_set_actions(ramp->dialogue, actions, NELEMS(actions));
  if (rc != result_OK)
    return rc;

  return wuss_stringset_create(ramp->window, b.blend, "Blend", 0,
                               cr_blend_names, colourspace_BLEND__COUNT,
                               cr_blend_changed, ramp, &ramp->blend_set);
}

/* ----------------------------------------------------------------------- */

result_t wuss_colourramp_create(wuss_t                       *wuss,
                                const char                   *title,
                                wuss_colourramp_changed_fn_t *fn,
                                void                         *opaque,
                                wuss_colourramp_t           **out)
{
  static const colour_stop_t grey[2] =
  {
    { 0,   { 0xFF000000u } },
    { 255, { 0xFFFFFFFFu } }
  };

  result_t           rc;
  wuss_colourramp_t *ramp;
  wuss_task_desc_t   desc;

  if (out == NULL || wuss == NULL || fn == NULL)
    return result_NULL_ARG;

  ramp = wuss->alloc.malloc(sizeof(*ramp));
  if (ramp == NULL)
    return result_OOM;

  memset(ramp, 0, sizeof(*ramp));
  ramp->alloc   = wuss->alloc;
  ramp->wuss    = wuss;
  ramp->fn      = fn;
  ramp->opaque  = opaque;
  ramp->editing = -1;
  cr_set(ramp, grey, NELEMS(grey));
  colourspace_ramp(ramp->stops, ramp->nstops, ramp->ramp, CR_N, ramp->blend);

  desc.handle    = cr_task_handle;
  desc.task_data = ramp;
  desc.name      = "ColourRamp";
  rc = wuss_task_create(wuss, &desc, &ramp->task);
  if (rc != result_OK)
    goto failure;

  rc = cr_build(ramp, title);
  if (rc != result_OK)
    goto failure;

  *out = ramp;
  return result_OK;

failure:
  wuss_colourramp_destroy(ramp);
  return rc;
}

void wuss_colourramp_destroy(wuss_colourramp_t *doomed)
{
  alloc_t alloc;

  if (doomed == NULL)
    return;

  alloc = doomed->alloc;

  wuss_colourpicker_destroy(doomed->picker);
  wuss_stringset_destroy(doomed->blend_set);
  wuss_dialogue_destroy(doomed->dialogue);
  wuss_window_destroy(doomed->window); /* and its icons */
  wuss_task_destroy(doomed->task);
  alloc.free(doomed);
}

/* ----------------------------------------------------------------------- */

result_t wuss_colourramp_open(wuss_colourramp_t   *ramp,
                              const colour_stop_t *stops,
                              int                  nstops,
                              colourspace_blend_t  blend)
{
  result_t       rc;
  wuss_window_t *win;
  box_t          outer;
  box_t          content;
  size2d_t       size;
  size2d_t       scr;
  point_t        at;

  if (nstops < 2 || nstops > WUSS_COLOURRAMP_MAX_STOPS ||
      (unsigned int) blend >= colourspace_BLEND__COUNT)
    return result_BAD_ARG;

  cr_set(ramp, stops, nstops);
  memcpy(ramp->old, ramp->stops, sizeof(ramp->old));
  ramp->nold     = ramp->nstops;
  ramp->blend    = blend;
  ramp->oldblend = blend;
  rc = wuss_stringset_set_index(ramp->blend_set, (int) blend);
  if (rc != result_OK)
    return rc;
  colourspace_ramp(ramp->stops, ramp->nstops, ramp->ramp, CR_N, ramp->blend);
  cr_invalidate(ramp);

  win = ramp->window;

  if (win->flags & wuss_WINDOW_HIDDEN)
  {
    /* centred on the pointer, where the click that prompted it was, and
     * kept on screen, title bar and all */
    wuss_window_get_visible_bounds(win, &outer);
    wuss_window_get_content_bounds(win, &content);
    size = box_size(&outer);
    wuss_get_screen_size(ramp->wuss, &scr);
    wuss_get_pointer(ramp->wuss, &at);
    at.x = CLAMP(at.x - size.w / 2, 0, MAX(scr.w - size.w, 0));
    at.y = CLAMP(at.y - size.h / 2, 0, MAX(scr.h - size.h, 0));
    wuss_window_move(win, POINT(at.x + content.x0 - outer.x0,
                                at.y + content.y0 - outer.y0));

    rc = wuss_window_set_hidden(win, 0);
    if (rc != result_OK)
      return rc;
  }

  wuss_window_restack(win, wuss_ZORDER_FRONT);

  return wuss_set_focus(ramp->wuss, win);
}

void wuss_colourramp_close(wuss_colourramp_t *ramp)
{
  ramp->dragging = 0;
  wuss_window_set_pointer(ramp->window, wuss_POINTER_SHAPE_ARROW);
  (void) wuss_dialogue_hide(ramp->dialogue);
  if (ramp->picker != NULL)
    wuss_colourpicker_close(ramp->picker);
}

int wuss_colourramp_get_stops(const wuss_colourramp_t *ramp,
                              const colour_stop_t    **stops)
{
  *stops = ramp->stops;

  return ramp->nstops;
}
