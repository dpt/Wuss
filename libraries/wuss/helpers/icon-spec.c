/* wuss/helpers/icon-spec.c -- fill helpers for common wuss_icon_spec_t shapes */

#include <stdio.h>
#include <string.h>

#ifdef FORTIFY
#include "fortify/fortify.h"
#endif

#include "base/utils.h"
#include "wuss/icon-spec.h"
#include "wuss/wuss.h"

#include "../font/font.h"
#include "../icon.h"

#ifdef WUSS_ICONS

/* nearest multiple of step above min, clamped to [min,max] -- min may be
 * greater than max for a reversed (fill-backwards) slider, so clamp against
 * the ordered pair rather than assuming min <= max */
static int wuss__slider_row_snap(int v, int min, int max, int step)
{
  int lo, hi;

  v = ((v - min + step / 2) / step) * step + min;

  lo = MIN(min, max);
  hi = MAX(min, max);

  return CLAMP(v, lo, hi);
}

/* ----------------------------------------------------------------------- */

void wuss_icon_spec_label(wuss_icon_spec_t *spec,
                          box_t             bbox,
                          const char       *text,
                          int               flags)
{
  memset(spec, 0, sizeof(*spec));
  spec->bbox  = bbox;
  spec->type  = wuss_ICON_TYPE_LABEL;
  spec->text  = text;
  spec->fg    = wuss_COLOUR_BLACK;
  spec->bg    = wuss_NO_BACKGROUND;
  spec->flags = flags;
}

void wuss_icon_spec_display(wuss_icon_spec_t *spec,
                            box_t             bbox,
                            const char       *text,
                            int               flags)
{
  memset(spec, 0, sizeof(*spec));
  spec->bbox  = bbox;
  spec->type  = wuss_ICON_TYPE_DISPLAY;
  spec->text  = text;
  spec->fg    = wuss_COLOUR_BLACK;
  spec->bg    = wuss_COLOUR_WINDOW;
  spec->flags = flags;
  spec->u.label.border = wuss_ICON_BORDER_GROOVE;
}

void wuss_icon_spec_writable(wuss_icon_spec_t *spec,
                             box_t             bbox,
                             const char       *text,
                             int               size,
                             int               flags)
{
  memset(spec, 0, sizeof(*spec));
  spec->bbox            = bbox;
  spec->type            = wuss_ICON_TYPE_WRITABLE;
  spec->text            = text;
  spec->fg              = wuss_COLOUR_BLACK;
  spec->bg              = wuss_COLOUR_WHITE;
  spec->flags           = flags;
  spec->u.writable.size = size;
}

void wuss_icon_spec_slider(wuss_icon_spec_t         *spec,
                           box_t                     bbox,
                           wuss_slider_orientation_t orientation,
                           int                       min,
                           int                       max,
                           int                       default_value)
{
  memset(spec, 0, sizeof(*spec));
  spec->bbox = bbox;
  spec->type = wuss_ICON_TYPE_SLIDER;
  spec->fg   = wuss_COLOUR_BLACK;
  spec->bg   = wuss_NO_BACKGROUND;
  spec->u.slider.orientation   = orientation;
  spec->u.slider.min           = min;
  spec->u.slider.max           = max;
  spec->u.slider.default_value = default_value;
}

void wuss_icon_spec_action(wuss_icon_spec_t *spec,
                           box_t             bbox,
                           const char       *text,
                           int               is_default)
{
  memset(spec, 0, sizeof(*spec));
  spec->bbox  = bbox;
  spec->type  = wuss_ICON_TYPE_ACTION;
  spec->text  = text;
  spec->fg    = wuss_COLOUR_BLACK;
  spec->bg    = wuss_COLOUR_WINDOW;
  spec->flags = is_default ? wuss_ICON_FLAGS_DEFAULT : wuss_ICON_FLAGS_NONE;
}

void wuss_icon_spec_frame(wuss_icon_spec_t *spec,
                          box_t             bbox,
                          const char       *text)
{
  memset(spec, 0, sizeof(*spec));
  spec->bbox = bbox;
  spec->type = wuss_ICON_TYPE_FRAME;
  spec->text = text;
  spec->fg   = wuss_COLOUR_BLACK;
  spec->bg   = wuss_NO_BACKGROUND;
}

void wuss_icon_spec_option(wuss_icon_spec_t *spec,
                           box_t             bbox,
                           const char       *text)
{
  memset(spec, 0, sizeof(*spec));
  spec->bbox = bbox;
  spec->type = wuss_ICON_TYPE_OPTION;
  spec->text = text;
  spec->fg   = wuss_COLOUR_BLACK;
  spec->bg   = wuss_NO_BACKGROUND;
}

void wuss_icon_spec_radio(wuss_icon_spec_t *spec,
                          box_t             bbox,
                          const char       *text,
                          int               group)
{
  memset(spec, 0, sizeof(*spec));
  spec->bbox           = bbox;
  spec->type           = wuss_ICON_TYPE_RADIO;
  spec->text           = text;
  spec->fg             = wuss_COLOUR_BLACK;
  spec->bg             = wuss_NO_BACKGROUND;
  spec->u.radio.group = group;
}

void wuss_icon_spec_slider_row(wuss_icon_spec_t         *slider_spec,
                               wuss_icon_spec_t         *value_spec,
                               box_t                     slider_bbox,
                               box_t                     value_bbox,
                               wuss_slider_orientation_t orientation,
                               int                       min,
                               int                       max,
                               int                       default_value,
                               const char               *fmt,
                               int                       step,
                               char                     *buf,
                               size_t                    buf_size)
{
  if (step != 0)
    default_value = wuss__slider_row_snap(default_value, min, max, step);
  wuss_icon_spec_slider(slider_spec, slider_bbox, orientation, min, max,
                        default_value);
  slider_spec->u.slider.step = step;
  snprintf(buf, buf_size, fmt ? fmt : "%d", default_value);
  wuss_icon_spec_label(value_spec, value_bbox, buf, 0);
}

void wuss_slider_row_bind(wuss_slider_row_t *row,
                          wuss_icon_t       *slider,
                          wuss_icon_t       *value,
                          const char        *fmt,
                          int                min,
                          int                max,
                          int                step)
{
  row->slider = slider;
  row->value  = value;
  row->fmt    = fmt;
  row->min    = min;
  row->max    = max;
  row->step   = step;
}

result_t wuss_slider_row_set(wuss_window_t           *window,
                             const wuss_slider_row_t *row,
                             int                      value)
{
  char buf[WUSS_SLIDER_ROW_BUF];

  if (row->step != 0)
    value = wuss__slider_row_snap(value, row->min, row->max, row->step);
  wuss_icon_set_value(window, row->slider, value);
  snprintf(buf, sizeof(buf), row->fmt ? row->fmt : "%d",
           wuss_icon_get_value(row->slider));
  return wuss_icon_set_text(window, row->value, buf);
}

/* fmt applied to v with every digit swapped for "digit" */
static int wuss__slider_row_text_width(bmfont_t   *font,
                                       const char *fmt,
                                       int         v,
                                       char        digit)
{
  char  buf[WUSS_SLIDER_ROW_BUF];
  char *p;

  snprintf(buf, sizeof(buf), fmt, v);
  for (p = buf; *p != '\0'; p++)
    if (*p >= '0' && *p <= '9')
      *p = digit;

  return (int) wuss__text_width(font, buf);
}

int wuss_slider_row_value_width(const wuss_t *wuss,
                                const char   *fmt,
                                int           min,
                                int           max)
{
  bmfont_t *font;
  char      digit[2];
  char      widest;
  int       best;
  int       w;

  font = wuss_get_font(wuss);
  if (fmt == NULL)
    fmt = "%d";

  widest   = '0';
  best     = -1;
  digit[1] = '\0';
  for (digit[0] = '0'; digit[0] <= '9'; digit[0]++)
  {
    w = (int) wuss__text_width(font, digit);
    if (w > best)
    {
      best   = w;
      widest = digit[0];
    }
  }

  w = MAX(wuss__slider_row_text_width(font, fmt, min, widest),
          wuss__slider_row_text_width(font, fmt, max, widest));

  return w + 2 * WUSS_LABEL_TEXT_PAD;
}

int wuss_slider_row_event(wuss_window_t           *window,
                          const wuss_slider_row_t *row,
                          const wuss_event_t      *event,
                          int                     *value)
{
  char buf[WUSS_SLIDER_ROW_BUF];
  int  v;

  if (event->kind != wuss_EVENT_ICON || event->data.icon.icon != row->slider)
    return 0;
  if (event->data.icon.action != wuss_MOUSE_DOWN &&
      event->data.icon.action != wuss_MOUSE_MOVE)
    return 0;

  v = event->data.icon.value;
  if (row->step != 0)
  {
    v = wuss__slider_row_snap(v, row->min, row->max, row->step);
    wuss_icon_set_value(window, row->slider, v); /* visibly jump to it */
  }
  snprintf(buf, sizeof(buf), row->fmt ? row->fmt : "%d", v);
  wuss_icon_set_text(window, row->value, buf);

  if (value != NULL)
    *value = v;
  return 1;
}

#endif /* WUSS_ICONS */
