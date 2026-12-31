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
#define MASKEDIT_FEATHER_W 60 /* Feather's slider */
#define MASKEDIT_BRUSH_MAX 64
#define MASKEDIT_DONE_SPACER (4 * wuss_STD_GAP) /* least gap before Done */
#define MASKEDIT_MIN_VIEW 64 /* least height of image to keep in view */

/* Toolbox layout: one column of tool buttons */
#define MASKEDIT_TB_MARGIN 2
#define MASKEDIT_TB_CELL   24 /* a button, including its bevel */

/* the tools' images, in the Wuss-wide icon pool's painting section, which
 * Painting's toolbox uses too */
static const char *const g_tool_names[MASKEDIT_TOOL__COUNT] =
{
  "brush", "erase", "rectangle-fill", "ellipse-fill", "lasso",
  "gradient", "gradient-radial", "fill"
};

/* in the order of MASKEDIT_ICON_NONE onwards */
static const char *const g_button_names[] =
{
  "None", "All", "Invert", "Feather", "Undo", "Done"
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

  rc = bitmap_create(NULL, bm, me->size, pixelfmt_y8, NULL);
  if (rc == result_OK)
    memset(bm->base, v, (size_t) me->size.w * (size_t) me->size.h);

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

/* Put the mask's rows y0 up to y1 back as they were before this edit, for a
 * shape's preview. */
static void maskedit_restore(maskedit_t *me, int y0, int y1)
{
  size_t offset;

  if (y0 >= y1)
    return;

  offset = (size_t) y0 * me->mask.rowbytes;
  memcpy((char *) me->mask.base + offset, (const char *) me->undo.base + offset,
         (size_t) (y1 - y0) * me->mask.rowbytes);
}

/* Bring the tint up to date with the mask in box: red, at half strength
 * where the mask is 0, clear where 255. */
static result_t maskedit_tint(maskedit_t *me, box_t box)
{
  result_t       rc;
  box_t          canvas;
  int            x, y;
  const uint8_t *m;
  uint32_t      *t;

  canvas = (box_t) BOX_POS_SIZE(0, 0, me->size.w, me->size.h);
  if (me->tint.base == NULL)
  {
    rc = bitmap_create(NULL, &me->tint, me->size, pixelfmt_bgra8888, NULL);
    if (rc != result_OK)
      return rc;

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

/* An edit is complete, having changed the mask in box: update the tint and
 * tell the owner. */
static void maskedit_notify(maskedit_t *me, box_t box)
{
  if (me->mask.base != NULL && me->tint.base != NULL)
    (void) maskedit_tint(me, box);

  me->changed(me->opaque);
}

static box_t maskedit_canvas(const maskedit_t *me)
{
  return (box_t) BOX_POS_SIZE(0, 0, me->size.w, me->size.h);
}

/* A drag changed the mask in box: update the tint and redraw only that part
 * of the image, shown at percent. */
static void maskedit_preview(maskedit_t *me, box_t box, int percent)
{
  box_t canvas;

  canvas = maskedit_canvas(me);
  if (box_intersection(&box, &canvas, &box))
    return;

  if (me->tint.base != NULL)
    (void) maskedit_tint(me, box);

  box.x0 = screen_scale_to_dst(box.x0, percent, 100);
  box.y0 = screen_scale_to_dst(box.y0, percent, 100);
  box.x1 = screen_scale_to_dst(box.x1, percent, 100);
  box.y1 = screen_scale_to_dst(box.y1, percent, 100);
  wuss_window_invalidate(me->window, &box);
}

/* ----- commands ----- */

/* None, All, Invert, Feather or Undo: index into g_button_names. */
static result_t maskedit_command(maskedit_t *me, int command)
{
  result_t rc;
  void    *swap;
  size_t   n;
  uint8_t *p;

  if (command == 4) /* Undo, and again to redo */
  {
    if (me->mask.base == NULL || me->undo.base == NULL)
      return result_OK;

    swap           = me->mask.base;
    me->mask.base  = me->undo.base;
    me->undo.base  = swap;
    maskedit_notify(me, maskedit_canvas(me));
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
    rc = effects_invert_apply(&me->mask, &me->mask);
    break;

  case 3:
    rc = effects_blur_apply(NULL, &me->mask, &me->mask, effects_blur_GAUSSIAN,
                            me->feather);
    break;

  default:
    break;
  }

  maskedit_notify(me, maskedit_canvas(me));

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
    maskedit_notify(me, maskedit_canvas(me));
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

/* ----- the toolbars ----- */

/* Destroy whichever toolbars there are. */
static void maskedit_bars_destroy(maskedit_t *me)
{
  wuss_window_destroy(me->toolbox);
  me->toolbox  = NULL;
  wuss_window_destroy(me->settings);
  me->settings = NULL;
  wuss_window_destroy(me->buttons);
  me->buttons  = NULL;
  me->window   = NULL;
  me->held     = 0;
}

/* Remove the toolbars and take their room back off the window, giving it back
 * any size it lost to them. */
static void maskedit_unfit(maskedit_t *me)
{
  wuss_window_t *window;
  box_t          content;
  size2d_t       size;

  window = me->window;
  wuss_window_get_content_bounds(window, &content);
  size     = box_size(&content);
  size.w  += me->lost.w;
  size.h  += me->lost.h;
  me->lost = SIZE2D(0, 0);

  maskedit_bars_destroy(me);

  wuss_window_set_pointer(window, wuss_POINTER_SHAPE_ARROW);
  (void) wuss_window_set_background(window, wuss_NO_BACKDROP);
  (void) wuss_window_resize(window, SIZE2D(MIN(size.w, me->view.w),
                                           MIN(size.h, me->view.h)));
  (void) wuss_window_set_doc(window, me->view);
}

/* Stop editing and tell the owner. */
static void maskedit_close(maskedit_t *me)
{
  maskedit_unfit(me);
  me->changed(me->opaque);
}

/* Make a toolbar of size, to attach to window. It has nothing but icons. */
static result_t maskedit_bar_create(maskedit_t         *me,
                                    wuss_window_t      *window,
                                    size2d_t            size,
                                    wuss_window_flags_t flags,
                                    wuss_window_t     **bar)
{
  wuss_place_t place;

  place = task_place_after(window);
  return wuss_window_create_at(me->base->delegate, &place, size, NULL,
                               wuss_WINDOW_NO_TITLEBAR |
                               wuss_WINDOW_NO_REDRAW | flags,
                               wuss_BACKDROP_COLOUR(wuss_COLOUR_WINDOW), size,
                               SIZE2D(0, 0), bar);
}

/* The tools, to go down a side of window. */
static result_t maskedit_toolbox_create(maskedit_t    *me,
                                        wuss_window_t *window)
{
  result_t         rc;
  size2d_t         size;
  int              i;
  wuss_icon_spec_t specs[MASKEDIT_TOOL__COUNT];

  size = SIZE2D(2 * MASKEDIT_TB_MARGIN + MASKEDIT_TB_CELL,
                2 * MASKEDIT_TB_MARGIN +
                MASKEDIT_TOOL__COUNT * MASKEDIT_TB_CELL);
  rc = maskedit_bar_create(me, window, size, 0, &me->toolbox);
  if (rc != result_OK)
    return rc;

  memset(specs, 0, sizeof(specs));
  for (i = 0; i < MASKEDIT_TOOL__COUNT; i++)
  {
    specs[i].bbox            = (box_t)
      BOX_POS_SIZE(MASKEDIT_TB_MARGIN,
                   MASKEDIT_TB_MARGIN + i * MASKEDIT_TB_CELL,
                   MASKEDIT_TB_CELL, MASKEDIT_TB_CELL);
    specs[i].type            = wuss_ICON_TYPE_BITMAP;
    specs[i].flags           = wuss_ICON_FLAGS_INTERACTIVE;
    specs[i].u.bitmap.border = wuss_ICON_BORDER_RIDGE;
    specs[i].u.bitmap.group  = 1;
    specs[i].u.bitmap.name   = g_tool_names[i];
    specs[i].bg              = wuss_COLOUR_BUTTON_PRESSED; /* when latched */
  }

  rc = wuss_icon_create_array(me->toolbox, specs, MASKEDIT_TOOL__COUNT,
                              me->tool_icons);
  if (rc != result_OK)
    return rc;

  wuss_icon_set_selected(me->toolbox, me->tool_icons[me->tool], 1);

  return result_OK;
}

/* Put Done at the right of its pane, or where it just fits if the pane is too
 * narrow for the buttons. */
static void maskedit_buttons_layout(maskedit_t *me)
{
  box_t content;
  box_t done;
  int   dx;

  wuss_window_get_content_bounds(me->buttons, &content);
  wuss_icon_get_bbox(me->icons[MASKEDIT_ICON_DONE], &done);
  dx = MAX(box_size(&content).w, me->panes_w) - wuss_STD_INSET - done.x1;
  done.x0 += dx;
  done.x1 += dx;
  wuss_icon_set_bbox(me->buttons, me->icons[MASKEDIT_ICON_DONE], &done);
}

/* Show the Size row only for the tools that use it. It is the last row, so
 * hiding it leaves no gap. Every tool uses the Level. */
static void maskedit_settings_update(maskedit_t *me)
{
  int hidden;
  int i;

  hidden = me->tool != MASKEDIT_TOOL_BRUSH && me->tool != MASKEDIT_TOOL_ERASER;
  for (i = MASKEDIT_ICON_SIZE_LABEL; i <= MASKEDIT_ICON_SIZE_VALUE; i++)
    wuss_icon_set_hidden(me->settings, me->icons[i], hidden);
}

/* The settings and buttons, to go in panes of window: the tools' sliders side
 * by side in one, the buttons and Feather's slider in the other. */
static result_t maskedit_panes_create(maskedit_t *me, wuss_window_t *window)
{
  result_t         rc;
  wuss_t          *wuss;
  int              size_w, level_w, value_w, radius_w;
  int              slider_h, button_h, buttons_w;
  int              bw[NELEMS(g_button_names)];
  int              x, y;
  int              i;
  wuss_icon_spec_t specs[MASKEDIT_ICON__COUNT];
  char             level_buf[WUSS_SLIDER_ROW_BUF];
  char             size_buf[WUSS_SLIDER_ROW_BUF];
  char             feather_buf[WUSS_SLIDER_ROW_BUF];

  wuss = me->base->wuss;

  /* a label's text is inset from its box's right edge, so pad the box to have
   * all the text cleared when the row is hidden */
  size_w    = task_text_width(wuss, "Size") + 2;
  level_w   = task_text_width(wuss, "Level") + 2;
  value_w   = wuss_slider_row_value_width(wuss, "%d%%", 0, 100);
  radius_w  = wuss_slider_row_value_width(wuss, "%d", effects_blur_MIN_AMOUNT,
                                          effects_blur_MAX_AMOUNT);
  slider_h  = wuss_std_height(wuss, wuss_STD_SLIDER);
  button_h  = wuss_std_height(wuss, wuss_STD_SECONDARY_BUTTON);
  buttons_w = MASKEDIT_DONE_SPACER + MASKEDIT_FEATHER_W + radius_w +
              wuss_STD_GAP;
  for (i = 0; i < (int) NELEMS(g_button_names); i++)
  {
    bw[i]      = task_button_width(wuss, g_button_names[i],
                                   wuss_STD_SECONDARY_BUTTON_BORDER);
    buttons_w += bw[i] + wuss_STD_GAP;
  }

  me->panes_w = size_w + level_w + 2 * (MASKEDIT_SLIDER_W + value_w) +
                6 * wuss_STD_GAP;
  me->panes_w = MAX(me->panes_w, buttons_w) + 2 * wuss_STD_INSET;

  rc = maskedit_bar_create(me, window,
                           SIZE2D(me->panes_w,
                                  2 * wuss_STD_INSET + slider_h),
                           wuss_WINDOW_NO_OUTLINE, &me->settings);
  if (rc == result_OK)
    rc = maskedit_bar_create(me, window,
                             SIZE2D(me->panes_w,
                                    2 * wuss_STD_INSET + button_h),
                             wuss_WINDOW_NO_OUTLINE, &me->buttons);
  if (rc != result_OK)
    return rc;

  x  = wuss_STD_INSET;
  task_slider_row_specs(wuss, &specs[MASKEDIT_ICON_LEVEL_LABEL],
                        &specs[MASKEDIT_ICON_LEVEL_SLIDER],
                        &specs[MASKEDIT_ICON_LEVEL_VALUE], x, wuss_STD_INSET,
                        level_w, MASKEDIT_SLIDER_W, value_w, "Level", 0, 100,
                        me->level, "%d%%", level_buf);
  x += level_w + MASKEDIT_SLIDER_W + value_w + 4 * wuss_STD_GAP;
  task_slider_row_specs(wuss, &specs[MASKEDIT_ICON_SIZE_LABEL],
                        &specs[MASKEDIT_ICON_SIZE_SLIDER],
                        &specs[MASKEDIT_ICON_SIZE_VALUE], x, wuss_STD_INSET,
                        size_w, MASKEDIT_SLIDER_W, value_w, "Size", 1,
                        MASKEDIT_BRUSH_MAX, me->brush, "%d", size_buf);

  x  = wuss_STD_INSET;
  y  = wuss_STD_INSET + (button_h - slider_h) / 2; /* centred on the buttons */
  for (i = 0; i < (int) NELEMS(g_button_names); i++)
  {
    wuss_icon_spec_action(&specs[MASKEDIT_ICON_NONE + i],
                          (box_t) BOX_POS_SIZE(x, wuss_STD_INSET, bw[i],
                                               button_h),
                          g_button_names[i], 0);
    x += bw[i] + wuss_STD_GAP;

    if (MASKEDIT_ICON_NONE + i == MASKEDIT_ICON_FEATHER)
    {
      wuss_icon_spec_slider_row(&specs[MASKEDIT_ICON_FEATHER_SLIDER],
                                &specs[MASKEDIT_ICON_FEATHER_VALUE],
                                (box_t) BOX_POS_SIZE(x, y, MASKEDIT_FEATHER_W,
                                                     slider_h),
                                (box_t) BOX_POS_SIZE(x + MASKEDIT_FEATHER_W +
                                                     wuss_STD_GAP, y,
                                                     radius_w, slider_h),
                                wuss_SLIDER_HORIZONTAL,
                                effects_blur_MIN_AMOUNT,
                                effects_blur_MAX_AMOUNT, me->feather, "%d", 0,
                                feather_buf, sizeof(feather_buf));
      x += MASKEDIT_FEATHER_W + radius_w + 2 * wuss_STD_GAP;
    }
  }

  rc = wuss_icon_create_array(me->settings, specs, MASKEDIT_ICON_NONE,
                              me->icons);
  if (rc == result_OK)
    rc = wuss_icon_create_array(me->buttons, &specs[MASKEDIT_ICON_NONE],
                                MASKEDIT_ICON__COUNT - MASKEDIT_ICON_NONE,
                                &me->icons[MASKEDIT_ICON_NONE]);
  if (rc != result_OK)
    return rc;

  maskedit_buttons_layout(me);
  maskedit_settings_update(me);

  wuss_slider_row_bind(&me->size_row, me->icons[MASKEDIT_ICON_SIZE_SLIDER],
                       me->icons[MASKEDIT_ICON_SIZE_VALUE], "%d", 1,
                       MASKEDIT_BRUSH_MAX, 0);
  wuss_slider_row_bind(&me->level_row, me->icons[MASKEDIT_ICON_LEVEL_SLIDER],
                       me->icons[MASKEDIT_ICON_LEVEL_VALUE], "%d%%", 0, 100,
                       0);
  wuss_slider_row_bind(&me->feather_row,
                       me->icons[MASKEDIT_ICON_FEATHER_SLIDER],
                       me->icons[MASKEDIT_ICON_FEATHER_VALUE], "%d",
                       effects_blur_MIN_AMOUNT, effects_blur_MAX_AMOUNT, 0);

  return result_OK;
}

/* Grow window by the panes' room, so that the image keeps its own, and attach
 * them and the toolbox. The window stays where it is: growth stops at the
 * edge of the screen, and the toolbox goes wherever there is room for it.
 * Only a window too low to show the panes and some image moves, up. */
static result_t maskedit_make_room(maskedit_t *me, wuss_window_t *window)
{
  result_t     rc;
  size2d_t     scr;
  box_t        win, content, toolbox, settings, buttons;
  size2d_t     size, grown;
  int          height;
  int          y;
  wuss_edge_t  edge;
  wuss_align_t align;

  wuss_get_screen_size(me->base->wuss, &scr);
  wuss_window_get_visible_bounds(window, &win);
  wuss_window_get_content_bounds(window, &content);
  wuss_window_get_visible_bounds(me->toolbox, &toolbox);
  wuss_window_get_visible_bounds(me->settings, &settings);
  wuss_window_get_visible_bounds(me->buttons, &buttons);

  size  = box_size(&content);
  grown = SIZE2D(MAX(size.w, me->panes_w),
                 size.h + box_size(&settings).h + box_size(&buttons).h +
                 2); /* the dividers */

  /* the least height that will do: the furniture, the panes and some image */
  height = win.y1 - win.y0 + grown.h - size.h -
           MAX(size.h - MASKEDIT_MIN_VIEW, 0);
  y      = MIN(win.y0, MAX(scr.h - height, 0));
  if (y != win.y0)
    wuss_window_move(window, POINT(content.x0, content.y0 + y - win.y0));

  rc = wuss_window_set_doc(window, maskedit_fit(me, me->view));
  if (rc == result_OK)
    rc = wuss_window_resize(window, grown); /* caps it */
  if (rc == result_OK)
    rc = wuss_window_attach_pane(me->settings, window, wuss_EDGE_TOP);
  if (rc == result_OK)
    rc = wuss_window_attach_pane(me->buttons, window, wuss_EDGE_BOTTOM);
  if (rc != result_OK)
    return rc;

  wuss_window_get_visible_bounds(window, &win);
  wuss_window_get_content_bounds(window, &content);
  me->lost = SIZE2D(MAX(grown.w - box_size(&content).w, 0),
                    MAX(size.h - box_size(&content).h, 0));

  /* left if it fits there, or if it fits on neither side */
  edge  = (win.x0 < box_size(&toolbox).w &&
           win.x1 + box_size(&toolbox).w <= scr.w) ? wuss_EDGE_RIGHT
                                                   : wuss_EDGE_LEFT;
  /* the top pane is where the toolbox's top would go */
  wuss_window_get_visible_bounds(me->settings, &settings);
  align = (settings.y0 + box_size(&toolbox).h > scr.h) ? wuss_ALIGN_BOTTOM
                                                       : wuss_ALIGN_TOP;
  rc = wuss_window_attach(me->toolbox, window, edge, align, 0);
  if (rc != result_OK)
    return rc;

  return wuss_window_set_background(window,
                                    wuss_BACKDROP_COLOUR(wuss_COLOUR_WINDOW));
}

static result_t maskedit_toolbox_icon(maskedit_t         *me,
                                      const wuss_event_t *event)
{
  int i;

  if (event->data.icon.action != wuss_MOUSE_UP)
    return result_OK;

  for (i = 0; i < MASKEDIT_TOOL__COUNT; i++)
    if (event->data.icon.icon == me->tool_icons[i])
      me->tool = (maskedit_tool_t) i; /* the click has latched it */

  maskedit_settings_update(me);

  return result_OK;
}

static result_t maskedit_settings_icon(maskedit_t         *me,
                                       const wuss_event_t *event)
{
  int value;

  if (wuss_slider_row_event(me->settings, &me->size_row, event, &value))
    me->brush = value;
  else if (wuss_slider_row_event(me->settings, &me->level_row, event, &value))
    me->level = value;

  return result_OK;
}

static result_t maskedit_buttons_icon(maskedit_t         *me,
                                      const wuss_event_t *event)
{
  int value;
  int i;

  if (wuss_slider_row_event(me->buttons, &me->feather_row, event, &value))
  {
    me->feather = value;
    return result_OK;
  }

  if (event->data.icon.action != wuss_MOUSE_UP)
    return result_OK;

  if (event->data.icon.icon == me->icons[MASKEDIT_ICON_DONE])
  {
    maskedit_close(me); /* destroys the pane, and event's icon with it */
    return result_OK;
  }

  for (i = 0; i < MASKEDIT_ICON_DONE - MASKEDIT_ICON_NONE; i++)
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
 * mask as it was before the press. Return the box changed, including where
 * the last shape was. */
static box_t maskedit_shape(maskedit_t *me, point_t p)
{
  box_t        dirty;
  colour_t     c;
  colour_t     ramp[256];
  unsigned int lo, hi, v;
  int          i;
  box_t        canvas;

  dirty = me->drawn;
  maskedit_restore(me, dirty.y0, dirty.y1);

  c      = colour_rgb(me->paint, me->paint, me->paint);
  canvas = maskedit_canvas(me);

  switch (me->tool)
  {
  case MASKEDIT_TOOL_RECT:
    me->drawn = paint_rect(&me->scr, me->anchor, p, 1, 1, c);
    break;

  case MASKEDIT_TOOL_ELLIPSE:
    me->drawn = paint_ellipse(&me->scr, me->anchor, p, 1, 1, c);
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
    me->drawn = canvas;
    break;

  default:
    break;
  }

  if (box_is_empty(&me->drawn))
    box_reset(&me->drawn); /* the shape is wholly outside the image */
  box_union(&dirty, &me->drawn, &dirty);

  return dirty;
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
  me->feather = 16;

  png = filetype_from_riscos(filetype_RISCOS_PNG);
  return wuss_saveas_create(base->wuss, &png, "mask.png", maskedit_save, me,
                            &me->saveas);
}

void maskedit_destroy(maskedit_t *me)
{
  maskedit_bars_destroy(me);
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
  return me->toolbox != NULL;
}

size2d_t maskedit_fit(maskedit_t *me, size2d_t size)
{
  me->view = size;
  me->lost = SIZE2D(0, 0); /* the window is about to be refitted */
  if (maskedit_editing(me))
    size.w = MAX(size.w, me->panes_w);

  return size;
}

result_t maskedit_toggle(maskedit_t *me, wuss_window_t *window)
{
  result_t rc;

  if (maskedit_editing(me))
  {
    maskedit_close(me);
    return result_OK;
  }

  me->window = window;
  rc = maskedit_toolbox_create(me, window);
  if (rc == result_OK)
    rc = maskedit_panes_create(me, window);
  if (rc == result_OK)
    rc = maskedit_make_room(me, window);
  if (rc != result_OK)
  {
    maskedit_unfit(me);
    return rc;
  }

  wuss_window_set_pointer(window, wuss_POINTER_SHAPE_CROSSHAIR);
  me->changed(me->opaque);
  return result_OK;
}

wuss_saveas_t *maskedit_saveas(const maskedit_t *me)
{
  return me->saveas;
}

result_t maskedit_draw(maskedit_t *me,
                       screen_t   *scr,
                       int         x,
                       int         y,
                       int         percent)
{
  result_t       rc;
  screen_scale_t scale;
  size2d_t       size;
  box_t          box;

  if (me->mask.base == NULL)
    return result_OK;

  if (me->tint.base == NULL)
  {
    rc = maskedit_tint(me, maskedit_canvas(me));
    if (rc != result_OK)
      return rc;
  }

  scale.xmul = scale.ymul = percent;
  scale.xdiv = scale.ydiv = 100;
  size       = screen_scaled_size(me->size, &scale); /* the image's size */
  box        = (box_t) BOX_POS_SIZE(x, y, size.w, size.h);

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

  p = POINT(screen_scale_to_src(event->data.mouse.point.x, percent, 100),
            screen_scale_to_src(event->data.mouse.point.y, percent, 100));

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
    box_reset(&me->drawn);
    c          = colour_rgb(me->paint, me->paint, me->paint);

    switch (me->tool)
    {
    case MASKEDIT_TOOL_BRUSH:
    case MASKEDIT_TOOL_ERASER:
      dirty = paint_brush(&me->scr, p, p, paint_NOZZLE_ROUND, me->brush, c,
                          NULL);
      maskedit_preview(me, dirty, percent);
      break;

    case MASKEDIT_TOOL_FILL:
      me->held = 0;
      rc = paint_fill(&me->scr, p, c, &dirty);
      maskedit_notify(me, dirty);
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
      maskedit_preview(me, dirty, percent);
      break;

    case MASKEDIT_TOOL_LASSO:
      if (array_grow((void **) &me->lasso, sizeof(*me->lasso), me->nlasso,
                     &me->alasso, 1, 64))
        return result_OOM;
      me->lasso[me->nlasso++] = p;
      dirty = paint_stroke(&me->scr, me->last, p, 1, c);
      maskedit_preview(me, dirty, percent);
      break;

    case MASKEDIT_TOOL_FILL:
      break;

    default:
      maskedit_preview(me, maskedit_shape(me, p), percent);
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
      maskedit_restore(me, 0, me->size.h);
      rc = paint_path(&me->scr, me->lasso, me->nlasso, 1, 1,
                      colour_rgb(me->paint, me->paint, me->paint), &dirty);
    }
    me->held = 0;
    maskedit_notify(me, maskedit_canvas(me));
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
  if (window == NULL || (window != me->toolbox && window != me->settings &&
                         window != me->buttons))
    return 0;

  *rc = result_OK;

  switch (event->kind)
  {
  case wuss_EVENT_ICON:
    if (window == me->toolbox)
      *rc = maskedit_toolbox_icon(me, event);
    else if (window == me->settings)
      *rc = maskedit_settings_icon(me, event);
    else
      *rc = maskedit_buttons_icon(me, event);
    break;

  case wuss_EVENT_OPEN: /* a resize of the image's window widens the pane */
    if (window == me->buttons)
      maskedit_buttons_layout(me);
    break;

  case wuss_EVENT_MESSAGE:
    *rc = taskapp_window_data_load(me->base->wuss, me->base->delegate, me,
                                   maskedit_load, event->data.message);
    break;

  default:
    break;
  }

  return 1;
}

#endif /* WUSS_APP */
