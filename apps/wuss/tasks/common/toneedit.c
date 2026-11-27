/* wuss/tasks/common/toneedit.c -- tone map editing dialogue */

#ifdef WUSS_APP

#include <stdlib.h>
#include <string.h>

#ifdef FORTIFY
#include "fortify/fortify.h"
#endif

#include "base/utils.h"
#include "framebuf/bitmap.h"
#include "wuss/icon.h"
#include "wuss/icon-spec.h"

#include "toneedit.h"
#include "common.h"

#define TONE_PLOT_SIZE 128
#define TONE_SLIDER_W  128
#define TONE_NCHANNELS 5
#define TONE_NROWS     5 /* sliders */

/* icons: radios, preview, then label/slider/value per row, then the options
 * and Reset */
#define TONE_ICON_RADIO(i)  (i)
#define TONE_ICON_PREVIEW   TONE_NCHANNELS
#define TONE_ICON_LABEL(i)  (TONE_ICON_PREVIEW + 1 + (i))
#define TONE_ICON_SLIDER(i) (TONE_ICON_LABEL(0) + TONE_NROWS + (i))
#define TONE_ICON_VALUE(i)  (TONE_ICON_SLIDER(0) + TONE_NROWS + (i))
#define TONE_ICON_INVERT    (TONE_ICON_VALUE(0) + TONE_NROWS)
#define TONE_ICON_REFLECT   (TONE_ICON_INVERT + 1)
#define TONE_ICON_RESET     (TONE_ICON_REFLECT + 1)
#define TONE_NICONS         (TONE_ICON_RESET + 1)

struct toneedit
{
  wuss_dialogue_t       *dialogue;
  tonemap_t             *map; /* borrowed: the map edited, or NULL */
  toneedit_changed_fn_t *fn;
  void                  *opaque;
  wuss_icon_t           *radio[TONE_NCHANNELS];
  wuss_slider_row_t      row[TONE_NROWS];
  wuss_icon_t           *invert;
  wuss_icon_t           *reflect;
  box_t                  preview;
  int                    channel; /* index into g_channels */
  bitmap_t               plot;
  unsigned char          plot_pixels[TONE_PLOT_SIZE * TONE_PLOT_SIZE * 4];
};

static const struct
{
  const char        *label;
  tonemap_channels_t channels;
}
g_channels[TONE_NCHANNELS] =
{
  { "RGB",   tonemap_CHANNEL_RGB },
  { "Red",   tonemap_CHANNEL_RED },
  { "Green", tonemap_CHANNEL_GREEN },
  { "Blue",  tonemap_CHANNEL_BLUE },
  { "Alpha", tonemap_CHANNEL_ALPHA }
};

static const struct
{
  const char *label;
  int         min, max;
}
g_rows[TONE_NROWS] =
{
  { "Gamma",      10, 290 },
  { "Brightness",  0, 200 },
  { "Contrast",    0, 200 },
  { "Bias",        0, 100 },
  { "Gain",        0, 100 }
};

/* ----------------------------------------------------------------------- */

static int *tone_field(tonemap_spec_t *spec, int row)
{
  switch (row)
  {
  case 0:  return &spec->gamma;
  case 1:  return &spec->brightness;
  case 2:  return &spec->contrast;
  case 3:  return &spec->bias;
  default: return &spec->gain;
  }
}

/* the channel whose values the dialogue shows: RGB reads red's */
static tonemap_channels_t tone_read_channel(const toneedit_t *edit)
{
  tonemap_channels_t channels;

  channels = g_channels[edit->channel].channels;
  if (channels == tonemap_CHANNEL_RGB)
    channels = tonemap_CHANNEL_RED;

  return channels;
}

/* redraws the curve preview from the map */
static void tone_plot(toneedit_t *edit)
{
  screen_t scr;
  box_t    area;

  area = (box_t) BOX_POS_SIZE(0, 0, TONE_PLOT_SIZE, TONE_PLOT_SIZE);

  screen_for_bitmap(&scr, &edit->plot);
  tonemap_plot(edit->map, g_channels[edit->channel].channels, &scr, &area, 1);

  wuss_window_invalidate(wuss_dialogue_window(edit->dialogue), &edit->preview);
}

/* the map has changed: replot it and tell the owner */
static void tone_changed(toneedit_t *edit)
{
  tone_plot(edit);
  if (edit->fn != NULL)
    edit->fn(edit->opaque);
}

static result_t tone_fillout(void *opaque)
{
  toneedit_t    *edit;
  wuss_window_t *window;
  tonemap_spec_t spec;
  result_t       rc;
  int            i;

  edit   = opaque;
  window = wuss_dialogue_window(edit->dialogue);
  if (edit->map == NULL)
    return result_OK;

  tonemap_get_values(edit->map, tone_read_channel(edit), &spec);

  rc = result_OK;
  for (i = 0; i < TONE_NROWS; i++)
    rc = wuss_slider_row_set(window, &edit->row[i], *tone_field(&spec, i));

  wuss_icon_set_selected(window, edit->invert,
                         (spec.flags & tonemap_FLAG_INVERT) != 0);
  wuss_icon_set_selected(window, edit->reflect,
                         (spec.flags & tonemap_FLAG_REFLECT) != 0);
  for (i = 0; i < TONE_NCHANNELS; i++)
    wuss_icon_set_selected(window, edit->radio[i], i == edit->channel);

  tone_plot(edit);

  return rc;
}

static result_t tone_reset(wuss_button_t button, void *opaque)
{
  toneedit_t *edit;

  NOT_USED(button);

  edit = opaque;
  if (edit->map == NULL)
    return result_OK;

  tonemap_reset(edit->map);
  tone_changed(edit);

  return tone_fillout(edit);
}

/* ----------------------------------------------------------------------- */

result_t toneedit_create(wuss_t                *wuss,
                         wuss_task_t           *task,
                         toneedit_changed_fn_t *fn,
                         void                  *opaque,
                         toneedit_t           **out)
{
  result_t               rc;
  toneedit_t            *edit;
  wuss_icon_spec_t       specs[TONE_NICONS];
  wuss_icon_t           *made[TONE_NICONS];
  char                   bufs[TONE_NROWS][WUSS_SLIDER_ROW_BUF];
  wuss_dialogue_action_t action;
  int                    label_w, value_w, radios_w, opts_w, width, height;
  int                    slider_h, button_h, reset_w;
  int                    x, y, i;
  int                    radio_w[TONE_NCHANNELS];
  box_t                  box;

  edit = calloc(1, sizeof(*edit));
  if (edit == NULL)
    return result_OOM;

  edit->fn     = fn;
  edit->opaque = opaque;

  label_w = 0;
  for (i = 0; i < TONE_NROWS; i++)
    label_w = MAX(label_w, task_text_width(wuss, g_rows[i].label));
  value_w = wuss_slider_row_value_width(wuss, "%d", 0, 290);

  radios_w = 0;
  for (i = 0; i < TONE_NCHANNELS; i++)
  {
    radio_w[i] = wuss_STD_GLYPH_SIZE + wuss_STD_GAP +
                 task_text_width(wuss, g_channels[i].label);
    radios_w  += radio_w[i] + wuss_STD_GAP;
  }
  radios_w -= wuss_STD_GAP;

  opts_w  = 2 * wuss_STD_GLYPH_SIZE + 3 * wuss_STD_GAP +
            task_text_width(wuss, "Invert") + task_text_width(wuss, "Reflect");
  reset_w = task_button_width(wuss, "Reset", wuss_STD_SECONDARY_BUTTON_BORDER);

  width    = 2 * wuss_STD_INSET + label_w + TONE_SLIDER_W + value_w +
             2 * wuss_STD_GAP;
  width    = MAX(width, 2 * wuss_STD_INSET + radios_w);
  width    = MAX(width, 2 * wuss_STD_INSET + opts_w + wuss_STD_GAP + reset_w);
  slider_h = wuss_std_height(wuss, wuss_STD_SLIDER);
  button_h = wuss_std_height(wuss, wuss_STD_SECONDARY_BUTTON);
  height   = 2 * wuss_STD_INSET + wuss_STD_GLYPH_SIZE + wuss_STD_GAP +
             TONE_PLOT_SIZE + wuss_STD_GAP +
             TONE_NROWS * (slider_h + wuss_STD_GAP) + button_h;

  rc = bitmap_init(NULL, &edit->plot, SIZE2D(TONE_PLOT_SIZE, TONE_PLOT_SIZE),
                   pixelfmt_rgbx8888, TONE_PLOT_SIZE * 4, NULL,
                   edit->plot_pixels);
  if (rc != result_OK)
    goto failure;

  rc = wuss_dialogue_create(task, SIZE2D(width, height), "Tone",
                            tone_fillout, edit, &edit->dialogue);
  if (rc != result_OK)
    goto failure;

  wuss_dialogue_set_focusable(edit->dialogue, 0);

  x = wuss_STD_INSET;
  y = wuss_STD_INSET;
  for (i = 0; i < TONE_NCHANNELS; i++)
  {
    box = (box_t) BOX_POS_SIZE(x, y, radio_w[i], wuss_STD_GLYPH_SIZE);
    wuss_icon_spec_radio(&specs[TONE_ICON_RADIO(i)], box,
                         g_channels[i].label, 1);
    x += radio_w[i] + wuss_STD_GAP;
  }

  y += wuss_STD_GLYPH_SIZE + wuss_STD_GAP;
  x  = (width - TONE_PLOT_SIZE) / 2;
  edit->preview = (box_t) BOX_POS_SIZE(x, y, TONE_PLOT_SIZE, TONE_PLOT_SIZE);
  memset(&specs[TONE_ICON_PREVIEW], 0, sizeof(specs[TONE_ICON_PREVIEW]));
  specs[TONE_ICON_PREVIEW].bbox           = edit->preview;
  specs[TONE_ICON_PREVIEW].type           = wuss_ICON_TYPE_BITMAP;
  specs[TONE_ICON_PREVIEW].bg             = wuss_NO_BACKGROUND;
  specs[TONE_ICON_PREVIEW].u.bitmap.image = &edit->plot;

  y += TONE_PLOT_SIZE + wuss_STD_GAP;
  x  = wuss_STD_INSET;
  for (i = 0; i < TONE_NROWS; i++)
  {
    task_slider_row_specs(wuss, &specs[TONE_ICON_LABEL(i)],
                          &specs[TONE_ICON_SLIDER(i)],
                          &specs[TONE_ICON_VALUE(i)], x, y, label_w,
                          TONE_SLIDER_W, value_w, g_rows[i].label,
                          g_rows[i].min, g_rows[i].max, g_rows[i].min, NULL,
                          bufs[i]);
    y += slider_h + wuss_STD_GAP;
  }

  box = (box_t) BOX_POS_SIZE(x, y,
                             wuss_STD_GLYPH_SIZE + wuss_STD_GAP +
                             task_text_width(wuss, "Invert"),
                             wuss_STD_GLYPH_SIZE);
  wuss_icon_spec_option(&specs[TONE_ICON_INVERT], box, "Invert");
  x  += box.x1 - box.x0 + wuss_STD_GAP;
  box = (box_t) BOX_POS_SIZE(x, y,
                             wuss_STD_GLYPH_SIZE + wuss_STD_GAP +
                             task_text_width(wuss, "Reflect"),
                             wuss_STD_GLYPH_SIZE);
  wuss_icon_spec_option(&specs[TONE_ICON_REFLECT], box, "Reflect");

  box = (box_t) BOX_POS_SIZE(width - wuss_STD_INSET - reset_w,
                             height - wuss_STD_INSET - button_h,
                             reset_w, button_h);
  wuss_icon_spec_action(&specs[TONE_ICON_RESET], box, "Reset", 0);

  rc = wuss_icon_create_array(wuss_dialogue_window(edit->dialogue), specs,
                              TONE_NICONS, made);
  if (rc != result_OK)
    goto failure;

  for (i = 0; i < TONE_NCHANNELS; i++)
    edit->radio[i] = made[TONE_ICON_RADIO(i)];
  for (i = 0; i < TONE_NROWS; i++)
    wuss_slider_row_bind(&edit->row[i], made[TONE_ICON_SLIDER(i)],
                         made[TONE_ICON_VALUE(i)], NULL, g_rows[i].min,
                         g_rows[i].max, 0);
  edit->invert  = made[TONE_ICON_INVERT];
  edit->reflect = made[TONE_ICON_REFLECT];

  action.icon = made[TONE_ICON_RESET];
  action.fn   = tone_reset;
  rc = wuss_dialogue_set_actions(edit->dialogue, &action, 1);
  if (rc != result_OK)
    goto failure;

  *out = edit;

  return result_OK;

failure:
  toneedit_destroy(edit);

  return rc;
}

void toneedit_destroy(toneedit_t *edit)
{
  if (edit == NULL)
    return;

  wuss_dialogue_destroy(edit->dialogue);
  free(edit);
}

void toneedit_set_map(toneedit_t *edit, tonemap_t *map)
{
  edit->map = map;
}

wuss_dialogue_t *toneedit_dialogue(const toneedit_t *edit)
{
  return edit->dialogue;
}

result_t toneedit_icon(toneedit_t *edit, const wuss_event_t *event)
{
  result_t       rc;
  wuss_window_t *window;
  tonemap_spec_t spec;
  int            value;
  int            i;

  window = wuss_dialogue_window(edit->dialogue);
  if (edit->map == NULL)
    return result_OK;

  for (i = 0; i < TONE_NROWS; i++)
  {
    if (!wuss_slider_row_event(window, &edit->row[i], event, &value))
      continue;

    tonemap_get_values(edit->map, tone_read_channel(edit), &spec);
    *tone_field(&spec, i) = value;
    tonemap_set(edit->map, g_channels[edit->channel].channels, &spec);
    tone_changed(edit);

    return result_OK;
  }

  if (event->data.icon.action == wuss_MOUSE_UP)
  {
    for (i = 0; i < TONE_NCHANNELS; i++)
    {
      if (event->data.icon.icon != edit->radio[i])
        continue;

      edit->channel = i;

      return tone_fillout(edit);
    }

    if (event->data.icon.icon == edit->invert ||
        event->data.icon.icon == edit->reflect)
    {
      tonemap_get_values(edit->map, tone_read_channel(edit), &spec);
      spec.flags = 0;
      if (wuss_icon_get_selected(edit->invert))
        spec.flags |= tonemap_FLAG_INVERT;
      if (wuss_icon_get_selected(edit->reflect))
        spec.flags |= tonemap_FLAG_REFLECT;
      tonemap_set(edit->map, g_channels[edit->channel].channels, &spec);
      tone_changed(edit);

      return result_OK;
    }
  }

  if (wuss_dialogue_handle_icon(edit->dialogue, event, &rc))
    return rc;

  return result_OK;
}

#endif /* WUSS_APP */
