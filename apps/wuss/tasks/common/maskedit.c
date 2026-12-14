/* wuss/tasks/common/maskedit.c -- paint an 8bpp mask over a task's image */

#ifdef WUSS_APP

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#ifdef FORTIFY
#include "fortify/fortify.h"
#endif

#include "base/debug.h"
#include "base/utils.h"
#include "framebuf/effects.h"
#include "framebuf/paint.h"
#include "io/filetype.h"
#include "utils/array.h"
#include "wuss/icon.h"

#include "common.h"
#include "maskedit.h"

#define MASKEDIT_SLIDER_W 100
#define MASKEDIT_BRUSH_MAX 64

static const char *const g_tool_names[MASKEDIT_TOOL__COUNT] =
{
  "Brush", "Eraser", "Rectangle", "Ellipse", "Lasso", "Linear", "Radial",
  "Fill"
};

static const char *const g_button_names[] =
{
  "None", "All", "Invert", "Feather", "Undo"
};

/* ----- the mask ----- */

static void maskedit_free(maskedit_t *me)
{
  free(me->mask.base);
  free(me->undo.base);
  free(me->tint.base);
  me->mask.base = NULL;
  me->undo.base = NULL;
  me->tint.base = NULL;
}

/* A y8 bitmap of me's size with its own pixels, each v. */
static result_t maskedit_alloc(const maskedit_t *me, bitmap_t *bm, int v)
{
  result_t rc;
  void    *pixels;

  pixels = malloc((size_t) me->size.w * (size_t) me->size.h);
  if (pixels == NULL)
    return result_OOM;

  memset(pixels, v, (size_t) me->size.w * (size_t) me->size.h);
  rc = bitmap_init(NULL, bm, me->size, pixelfmt_y8, me->size.w, NULL, pixels);
  if (rc != result_OK)
    free(pixels);

  return rc;
}

/* Make the mask, all 255, if there is none, then keep a copy of it for
 * Undo. */
static result_t maskedit_begin(maskedit_t *me)
{
  result_t rc;

  if (me->size.w <= 0 || me->size.h <= 0)
    return result_BAD_ARG; /* no image yet */

  if (me->mask.base == NULL)
  {
    rc = maskedit_alloc(me, &me->mask, 255);
    if (rc != result_OK)
      return rc;
  }

  if (me->undo.base == NULL)
  {
    rc = maskedit_alloc(me, &me->undo, 0);
    if (rc != result_OK)
      return rc;
  }

  memcpy(me->undo.base, me->mask.base,
         (size_t) me->size.w * (size_t) me->size.h);
  screen_for_bitmap(&me->scr, &me->mask);

  return result_OK;
}

/* Put the mask back as it was before this edit, for a shape's preview. */
static void maskedit_restore(maskedit_t *me)
{
  memcpy(me->mask.base, me->undo.base,
         (size_t) me->size.w * (size_t) me->size.h);
}

/* Bring the tint up to date with the mask in box: red, at half strength
 * where the mask is 0, clear where 255. */
static result_t maskedit_tint(maskedit_t *me, box_t box)
{
  result_t       rc;
  box_t          canvas;
  void          *pixels;
  int            x, y;
  const uint8_t *m;
  uint32_t      *t;

  canvas = (box_t) BOX_POS_SIZE(0, 0, me->size.w, me->size.h);
  if (me->tint.base == NULL)
  {
    pixels = malloc((size_t) me->size.w * (size_t) me->size.h * 4);
    if (pixels == NULL)
      return result_OOM;

    rc = bitmap_init(NULL, &me->tint, me->size, pixelfmt_bgra8888,
                     me->size.w * 4, NULL, pixels);
    if (rc != result_OK)
    {
      free(pixels);
      return rc;
    }

    box = canvas;
  }

  if (box_intersection(&box, &canvas, &box))
    return result_OK;

  for (y = box.y0; y < box.y1; y++)
  {
    m = (const uint8_t *) me->mask.base + (size_t) y * me->mask.rowbytes;
    t = (uint32_t *) ((char *) me->tint.base + (size_t) y * me->tint.rowbytes);
    for (x = box.x0; x < box.x1; x++)
      t[x] = ((uint32_t) (255 - m[x]) >> 1) << 24 | 0x00FF0000u;
  }

  return result_OK;
}

/* The mask changed in box: update the tint and tell the owner. */
static void maskedit_notify(maskedit_t *me, box_t box, int done)
{
  if (me->mask.base != NULL && me->tint.base != NULL)
    (void) maskedit_tint(me, box);

  me->changed(me->opaque, done);
}

static box_t maskedit_canvas(const maskedit_t *me)
{
  return (box_t) BOX_POS_SIZE(0, 0, me->size.w, me->size.h);
}

/* ----- commands ----- */

/* None, All, Invert, Feather or Undo: index into g_button_names. */
static result_t maskedit_command(maskedit_t *me, int command)
{
  result_t rc;
  void    *swap;
  size_t   n;
  size_t   i;
  uint8_t *p;

  if (command == 4) /* Undo, and again to redo */
  {
    if (me->mask.base == NULL || me->undo.base == NULL)
      return result_OK;

    swap           = me->mask.base;
    me->mask.base  = me->undo.base;
    me->undo.base  = swap;
    maskedit_notify(me, maskedit_canvas(me), 1);
    return result_OK;
  }

  rc = maskedit_begin(me);
  if (rc != result_OK)
    return rc;

  n = (size_t) me->size.w * (size_t) me->size.h;
  p = me->mask.base;
  switch (command)
  {
  case 0:
    memset(p, 0, n);
    break;

  case 1:
    memset(p, 255, n);
    break;

  case 2:
    for (i = 0; i < n; i++)
      p[i] = (uint8_t) (255 - p[i]);
    break;

  case 3:
    rc = effects_blur_apply(NULL, &me->mask, &me->mask, effects_blur_GAUSSIAN,
                            CLAMP(me->brush, effects_blur_MIN_AMOUNT,
                                  effects_blur_MAX_AMOUNT));
    break;

  default:
    break;
  }

  maskedit_notify(me, maskedit_canvas(me), 1);

  return rc;
}

/* taskapp_data_load_fn_t: take the image at path as the mask, its luma
 * resized to the owner's image. instance is the maskedit_t */
static result_t maskedit_load(void *instance, const char *path)
{
  result_t    rc;
  maskedit_t *me;
  char        name[64];
  bitmap_t    image;
  bitmap_t   *sized;
  bitmap_t   *grey;
  int         y;

  me = instance;

  rc = task_image_load(path, name, sizeof(name), &image, "maskedit");
  if (rc != result_OK)
    return rc;

  sized = NULL;
  grey  = NULL;
  if (image.size.w != me->size.w || image.size.h != me->size.h)
    rc = bitmap_resize(NULL, &image, me->size, bitmap_resample_BILINEAR, 0,
                       &sized);
  if (rc == result_OK)
    rc = bitmap_convert(NULL, sized != NULL ? sized : &image, pixelfmt_y8,
                        &grey);
  if (rc == result_OK)
    rc = maskedit_begin(me);
  if (rc == result_OK)
  {
    for (y = 0; y < me->size.h; y++)
      memcpy((char *) me->mask.base + (size_t) y * me->mask.rowbytes,
             (const char *) grey->base + (size_t) y * grey->rowbytes,
             (size_t) me->size.w);
    maskedit_notify(me, maskedit_canvas(me), 1);
  }

  bitmap_destroy(NULL, grey);
  bitmap_destroy(NULL, sized);
  free(image.base);

  return rc;
}

/* wuss_saveas_save_fn_t: opaque is the maskedit_t */
static result_t maskedit_save(const char *path, void *opaque)
{
  maskedit_t *me;

  me = opaque;
  if (me->mask.base == NULL)
    return result_BAD_ARG; /* nothing to save */

  return bitmap_save_png(NULL, &me->mask, path);
}

/* ----- the pane ----- */

static void maskedit_pane_update(maskedit_t *me)
{
  int i;

  if (me->pane == NULL)
    return;

  for (i = 0; i < MASKEDIT_TOOL__COUNT; i++)
    wuss_icon_set_selected(me->pane, me->icons[MASKEDIT_ICON_TOOL + i],
                           i == (int) me->tool);
}

static result_t maskedit_pane_create(maskedit_t *me, wuss_window_t *window)
{
  result_t         rc;
  wuss_t          *wuss;
  int              radio_w, label_w, value_w, button_h, buttons_w;
  int              bw[NELEMS(g_button_names)];
  int              width, height;
  int              x, y;
  int              i;
  wuss_icon_spec_t specs[MASKEDIT_ICON__COUNT];
  char             size_buf[WUSS_SLIDER_ROW_BUF];
  char             level_buf[WUSS_SLIDER_ROW_BUF];
  wuss_place_t     place;

  wuss = me->base->wuss;

  radio_w = 0;
  for (i = 0; i < MASKEDIT_TOOL__COUNT; i++)
    radio_w = MAX(radio_w, task_text_width(wuss, g_tool_names[i]));
  radio_w  += wuss_STD_GLYPH_SIZE + wuss_STD_GAP;
  label_w   = MAX(task_text_width(wuss, "Size"),
                  task_text_width(wuss, "Level"));
  value_w   = wuss_slider_row_value_width(wuss, "%d%%", 0, 100);
  button_h  = wuss_std_height(wuss, wuss_STD_SECONDARY_BUTTON);
  buttons_w = -wuss_STD_GAP;
  for (i = 0; i < (int) NELEMS(g_button_names); i++)
  {
    bw[i]      = task_button_width(wuss, g_button_names[i],
                                   wuss_STD_SECONDARY_BUTTON_BORDER);
    buttons_w += bw[i] + wuss_STD_GAP;
  }

  width  = MAX(2 * radio_w + wuss_STD_GAP,
               label_w + MASKEDIT_SLIDER_W + value_w + 2 * wuss_STD_GAP);
  width  = MAX(width, buttons_w) + 2 * wuss_STD_INSET;
  height = 2 * wuss_STD_INSET + 4 * (wuss_STD_GLYPH_SIZE + wuss_STD_GAP) +
           2 * (wuss_std_height(wuss, wuss_STD_SLIDER) + wuss_STD_GAP) +
           button_h;

  place = task_place_after(window);
  rc = wuss_window_create_at(me->base->delegate, &place,
                             SIZE2D(width, height), "Mask",
                             wuss_WINDOW_CLOSE | wuss_WINDOW_BACK |
                             wuss_WINDOW_NO_REDRAW,
                             wuss_BACKDROP_COLOUR(wuss_COLOUR_WINDOW),
                             SIZE2D(width, height), SIZE2D(width, height),
                             &me->pane);
  if (rc != result_OK)
    return rc;

  /* the tools in two columns, down then across */
  for (i = 0; i < MASKEDIT_TOOL__COUNT; i++)
  {
    x = wuss_STD_INSET + (i / 4) * (radio_w + wuss_STD_GAP);
    y = wuss_STD_INSET + (i % 4) * (wuss_STD_GLYPH_SIZE + wuss_STD_GAP);
    wuss_icon_spec_radio(&specs[MASKEDIT_ICON_TOOL + i],
                         (box_t) BOX_POS_SIZE(x, y, radio_w,
                                              wuss_STD_GLYPH_SIZE),
                         g_tool_names[i], 1);
  }

  x  = wuss_STD_INSET;
  y  = wuss_STD_INSET + 4 * (wuss_STD_GLYPH_SIZE + wuss_STD_GAP);
  task_slider_row_specs(wuss, &specs[MASKEDIT_ICON_SIZE_LABEL],
                        &specs[MASKEDIT_ICON_SIZE_SLIDER],
                        &specs[MASKEDIT_ICON_SIZE_VALUE], x, y, label_w,
                        MASKEDIT_SLIDER_W, value_w, "Size", 1,
                        MASKEDIT_BRUSH_MAX, me->brush, "%d", size_buf);
  y += wuss_std_height(wuss, wuss_STD_SLIDER) + wuss_STD_GAP;
  task_slider_row_specs(wuss, &specs[MASKEDIT_ICON_LEVEL_LABEL],
                        &specs[MASKEDIT_ICON_LEVEL_SLIDER],
                        &specs[MASKEDIT_ICON_LEVEL_VALUE], x, y, label_w,
                        MASKEDIT_SLIDER_W, value_w, "Level", 0, 100,
                        me->level, "%d%%", level_buf);
  y += wuss_std_height(wuss, wuss_STD_SLIDER) + wuss_STD_GAP;

  for (i = 0; i < (int) NELEMS(g_button_names); i++)
  {
    wuss_icon_spec_action(&specs[MASKEDIT_ICON_NONE + i],
                          (box_t) BOX_POS_SIZE(x, y, bw[i], button_h),
                          g_button_names[i], 0);
    x += bw[i] + wuss_STD_GAP;
  }

  rc = wuss_icon_create_array(me->pane, specs, MASKEDIT_ICON__COUNT,
                              me->icons);
  if (rc != result_OK)
  {
    wuss_window_destroy(me->pane);
    me->pane = NULL;
    return rc;
  }

  wuss_slider_row_bind(&me->size_row, me->icons[MASKEDIT_ICON_SIZE_SLIDER],
                       me->icons[MASKEDIT_ICON_SIZE_VALUE], "%d", 1,
                       MASKEDIT_BRUSH_MAX, 0);
  wuss_slider_row_bind(&me->level_row, me->icons[MASKEDIT_ICON_LEVEL_SLIDER],
                       me->icons[MASKEDIT_ICON_LEVEL_VALUE], "%d%%", 0, 100,
                       0);
  maskedit_pane_update(me);

  return result_OK;
}

static result_t maskedit_pane_icon(maskedit_t *me, const wuss_event_t *event)
{
  int i;
  int value;

  if (wuss_slider_row_event(me->pane, &me->size_row, event, &value))
  {
    me->brush = value;
    return result_OK;
  }

  if (wuss_slider_row_event(me->pane, &me->level_row, event, &value))
  {
    me->level = value;
    return result_OK;
  }

  if (event->data.icon.action != wuss_MOUSE_UP)
    return result_OK;

  for (i = 0; i < MASKEDIT_TOOL__COUNT; i++)
  {
    if (event->data.icon.icon == me->icons[MASKEDIT_ICON_TOOL + i])
    {
      me->tool = (maskedit_tool_t) i;
      maskedit_pane_update(me); /* a second click must not untick it */
      return result_OK;
    }
  }

  for (i = 0; i < (int) NELEMS(g_button_names); i++)
    if (event->data.icon.icon == me->icons[MASKEDIT_ICON_NONE + i])
      return maskedit_command(me, i);

  return result_OK;
}

/* ----- drawing ----- */

/* The grey for level percent. */
static colour_t maskedit_grey(int level)
{
  unsigned int v;

  v = (unsigned int) (level * 255 + 50) / 100;
  return colour_rgb(v, v, v);
}

/* Draw the shape the press at anchor and the pointer at p make, onto the
 * mask as it was before the press. */
static void maskedit_shape(maskedit_t *me, point_t p)
{
  colour_t     c;
  colour_t     ramp[256];
  unsigned int lo, hi, v;
  int          i;
  box_t        canvas;

  maskedit_restore(me);

  c      = colour_rgb(me->paint, me->paint, me->paint);
  canvas = maskedit_canvas(me);

  switch (me->tool)
  {
  case MASKEDIT_TOOL_RECT:
    (void) paint_rect(&me->scr, me->anchor, p, 1, 1, c);
    break;

  case MASKEDIT_TOOL_ELLIPSE:
    (void) paint_ellipse(&me->scr, me->anchor, p, 1, 1, c);
    break;

  case MASKEDIT_TOOL_LINEAR:
  case MASKEDIT_TOOL_RADIAL:
    /* from the painted grey to the other end of the press's pair */
    lo = (unsigned int) me->paint;
    hi = me->held == wuss_BUTTON_SELECT ? 0 :
         (unsigned int) (me->level * 255 + 50) / 100;
    for (i = 0; i < 256; i++)
    {
      v       = (lo * (unsigned int) (255 - i) + hi * (unsigned int) i +
                 127) / 255;
      ramp[i] = colour_rgb(v, v, v);
    }
    screen_fill_gradient_ramp(&me->scr, &canvas, me->anchor, p,
                              me->tool == MASKEDIT_TOOL_LINEAR ?
                              screen_GRADIENT_LINEAR :
                              screen_GRADIENT_RADIAL, ramp);
    break;

  default:
    break;
  }
}

/* ----------------------------------------------------------------------- */

result_t maskedit_init(maskedit_t            *me,
                       taskapp_instance_t    *base,
                       maskedit_changed_fn_t *changed,
                       void                  *opaque)
{
  filetype_t png;

  memset(me, 0, sizeof(*me));
  me->base    = base;
  me->changed = changed;
  me->opaque  = opaque;
  me->tool    = MASKEDIT_TOOL_BRUSH;
  me->brush   = 16;
  me->level   = 100;

  png = filetype_from_riscos(filetype_RISCOS_PNG);
  return wuss_saveas_create(base->wuss, &png, "mask.png", maskedit_save, me,
                            &me->saveas);
}

void maskedit_destroy(maskedit_t *me)
{
  if (me->pane != NULL)
    wuss_window_destroy(me->pane);
  me->pane = NULL;
  wuss_saveas_destroy(me->saveas);
  me->saveas = NULL;
  maskedit_free(me);
  free(me->lasso);
  me->lasso = NULL;
}

void maskedit_reset(maskedit_t *me, size2d_t size)
{
  maskedit_free(me);
  me->size = size;
  me->held = 0;
}

const bitmap_t *maskedit_mask(const maskedit_t *me)
{
  return me->mask.base != NULL ? &me->mask : NULL;
}

int maskedit_editing(const maskedit_t *me)
{
  return me->pane != NULL;
}

result_t maskedit_toggle(maskedit_t *me, wuss_window_t *window)
{
  result_t rc;

  if (me->pane != NULL)
  {
    wuss_window_destroy(me->pane);
    me->pane = NULL;
    me->held = 0;
    me->changed(me->opaque, 1);
    return result_OK;
  }

  rc = maskedit_pane_create(me, window);
  if (rc != result_OK)
    return rc;

  me->changed(me->opaque, 1);
  return result_OK;
}

wuss_window_t *maskedit_saveas_window(const maskedit_t *me)
{
  return wuss_saveas_window(me->saveas);
}

result_t maskedit_draw(maskedit_t *me,
                       screen_t   *scr,
                       int         x,
                       int         y,
                       int         percent)
{
  result_t       rc;
  box_t          box;
  screen_scale_t scale;

  if (me->mask.base == NULL)
    return result_OK;

  if (me->tint.base == NULL)
  {
    rc = maskedit_tint(me, maskedit_canvas(me));
    if (rc != result_OK)
      return rc;
  }

  box        = (box_t) BOX_POS_SIZE(x, y, me->size.w * percent / 100,
                                    me->size.h * percent / 100);
  scale.xmul = scale.ymul = percent;
  scale.xdiv = scale.ydiv = 100;

  return screen_copy_bitmap_scaled(scr, &box, &me->tint, &scale);
}

result_t maskedit_mouse(maskedit_t         *me,
                        const wuss_event_t *event,
                        int                 percent)
{
  result_t rc;
  point_t  p;
  colour_t c;
  box_t    dirty;
  int      grey;

  p = POINT(FLOOR_DIV(event->data.mouse.point.x * 100, percent),
            FLOOR_DIV(event->data.mouse.point.y * 100, percent));

  switch (event->data.mouse.action)
  {
  case wuss_MOUSE_DOWN:
    if (me->held ||
        !(event->data.mouse.button & (wuss_BUTTON_SELECT | wuss_BUTTON_ADJUST)))
      return result_OK;

    rc = maskedit_begin(me);
    if (rc != result_OK)
      return rc;

    me->held   = (event->data.mouse.button & wuss_BUTTON_SELECT) ?
                 wuss_BUTTON_SELECT : wuss_BUTTON_ADJUST;
    grey       = (me->level * 255 + 50) / 100;
    me->paint  = (me->held == wuss_BUTTON_SELECT) ==
                 (me->tool != MASKEDIT_TOOL_ERASER) ? grey : 0;
    me->anchor = p;
    me->last   = p;
    c          = colour_rgb(me->paint, me->paint, me->paint);

    switch (me->tool)
    {
    case MASKEDIT_TOOL_BRUSH:
    case MASKEDIT_TOOL_ERASER:
      dirty = paint_brush(&me->scr, p, p, paint_NOZZLE_ROUND, me->brush, c,
                          NULL);
      maskedit_notify(me, dirty, 0);
      break;

    case MASKEDIT_TOOL_FILL:
      me->held = 0;
      rc = paint_fill(&me->scr, p, c, &dirty);
      maskedit_notify(me, dirty, 1);
      return rc;

    case MASKEDIT_TOOL_LASSO:
      me->nlasso = 0;
      /* fall through */
    default:
      break;
    }
    /* fall through: the press is the lasso's first point */

  case wuss_MOUSE_MOVE:
    if (!me->held)
      return result_OK;

    c = colour_rgb(me->paint, me->paint, me->paint);
    switch (me->tool)
    {
    case MASKEDIT_TOOL_BRUSH:
    case MASKEDIT_TOOL_ERASER:
      dirty = paint_brush(&me->scr, me->last, p, paint_NOZZLE_ROUND,
                          me->brush, c, NULL);
      maskedit_notify(me, dirty, 0);
      break;

    case MASKEDIT_TOOL_LASSO:
      if (array_grow((void **) &me->lasso, sizeof(*me->lasso), me->nlasso,
                     &me->alasso, 1, 64))
        return result_OOM;
      me->lasso[me->nlasso++] = p;
      dirty = paint_stroke(&me->scr, me->last, p, 1, c);
      maskedit_notify(me, dirty, 0);
      break;

    case MASKEDIT_TOOL_FILL:
      break;

    default:
      maskedit_shape(me, p);
      maskedit_notify(me, maskedit_canvas(me), 0);
      break;
    }

    me->last = p;
    return result_OK;

  case wuss_MOUSE_UP:
    if (!me->held)
      return result_OK;

    rc = result_OK;
    if (me->tool == MASKEDIT_TOOL_LASSO)
    {
      if (array_grow((void **) &me->lasso, sizeof(*me->lasso), me->nlasso,
                     &me->alasso, 1, 64) == 0)
        me->lasso[me->nlasso++] = p;
      maskedit_restore(me);
      rc = paint_path(&me->scr, me->lasso, me->nlasso, 1, 1,
                      colour_rgb(me->paint, me->paint, me->paint), &dirty);
    }
    me->held = 0;
    maskedit_notify(me, maskedit_canvas(me), 1);
    return rc;

  default:
    return result_OK;
  }
}

int maskedit_event(maskedit_t         *me,
                   wuss_window_t      *window,
                   const wuss_event_t *event,
                   result_t           *rc)
{
  if (me->pane == NULL || window != me->pane)
    return 0;

  *rc = result_OK;

  switch (event->kind)
  {
  case wuss_EVENT_ICON:
    *rc = maskedit_pane_icon(me, event);
    break;

  case wuss_EVENT_MESSAGE:
    *rc = taskapp_window_data_load(me->base->wuss, me->base->delegate, me,
                                   maskedit_load, event->data.message);
    break;

  case wuss_EVENT_CLOSE:
    me->pane = NULL; /* closed by its close icon */
    me->held = 0;
    me->changed(me->opaque, 1);
    break;

  default:
    break;
  }

  return 1;
}

#endif /* WUSS_APP */
