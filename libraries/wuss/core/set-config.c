/* wuss/set-config.c -- apply a wuss_config_t at create or mid-session */

#include <assert.h>

#ifdef FORTIFY
#include "fortify/fortify.h"
#endif

#include "base/utils.h"
#include "geom/box.h"

#include "impl.h"
#ifdef WUSS_ICONS
#include "../icon.h"
#endif

#if defined(WUSS_FURNITURE) || defined(WUSS_ICONS)
/* The default chrome colours, without a config: the titlebar fill and the
 * text on it. The furniture and bevel defaults both derive from these. */
#define DEFAULT_BG 0
static wuss_colour_t default_fg(const wuss_t *w)
{
  return (w->npalette > 1) ? 1 : 0;
}

/* Resolve the bevel, button and accent colours from config (NULL: defaults),
 * range-check them and the backdrop against the palette, then store them.
 * Shared by the furniture and icons-only paths. Nothing is stored on
 * failure. */
static result_t apply_bevel(wuss_t *w, const wuss_config_t *config)
{
  wuss_colour_t blight, bdark, bdivider;
  wuss_colour_t btnbg, btnfg, btnpressed, accent;

  if (config != NULL)
  {
    blight     = wuss__resolve_colour(w, config->bevel.light);
    bdark      = wuss__resolve_colour(w, config->bevel.dark);
    bdivider   = (config->bevel.divider == wuss_NO_BACKGROUND)
               ? blight
               : wuss__resolve_colour(w, config->bevel.divider);
    btnbg      = (config->button.bg == wuss_NO_BACKGROUND)
               ? blight
               : wuss__resolve_colour(w, config->button.bg);
    btnfg      = wuss__resolve_colour(w, config->button.fg);
    btnpressed = (config->button.pressed == wuss_NO_BACKGROUND)
               ? bdark
               : wuss__resolve_colour(w, config->button.pressed);
    accent     = wuss__resolve_colour(w, config->accent.colour);
  }
  else
  {
    blight     = DEFAULT_BG;
    bdark      = DEFAULT_BG;
    bdivider   = DEFAULT_BG;
    btnbg      = DEFAULT_BG;
    btnfg      = default_fg(w);
    btnpressed = DEFAULT_BG;
    accent     = DEFAULT_BG; /* default action button: the titlebar fill */
  }

  if (blight      >= w->npalette ||
      bdark       >= w->npalette ||
      bdivider    >= w->npalette ||
      btnbg       >= w->npalette ||
      btnfg       >= w->npalette ||
      btnpressed  >= w->npalette ||
      accent      >= w->npalette ||
      wuss__validate_fill(w, &w->backdrop.fill) != result_OK)
    return result_WUSS_BAD_COLOUR;

  w->bevel.light    = blight;
  w->bevel.dark     = bdark;
  w->bevel.divider  = bdivider;
  w->button.bg      = btnbg;
  w->button.fg      = btnfg;
  w->button.pressed = btnpressed;
  w->accent         = accent;

  return result_OK;
}
#endif

#ifdef WUSS_FURNITURE
int wuss__titlebar_height_auto(const wuss_t *w)
{
  int font_height;

  /* a sprite's top row overlies the window outline */
  if (w->toolsprites != NULL)
    return wuss_toolsprites_get(w->toolsprites,
                                wuss_TOOLSPRITE_TITLE_MIDDLE)->size.h - 1;

  /* titles draw in the bold weight when one was supplied; size the titlebar
   * to whichever weight is taller */
  font_height = MAX(wuss__fontset_height(&w->fonts, wuss_FONT_SLOT_REGULAR),
                    wuss__fontset_height(&w->fonts, wuss_FONT_SLOT_BOLD));

  return (font_height > 0) ? font_height + 4 : WUSS_DEFAULT_TITLEBAR_HEIGHT;
}
#endif

result_t wuss__apply_config(wuss_t *w, const wuss_config_t *config)
{
#ifdef WUSS_FURNITURE
  wuss_furniture_palette_t pal;
  wuss_colour_t            bg, fg;
#endif

  /* First pass: white/black and the named symbolic colours (BLACK..GREY).
   * The chrome-role slots are still the out-of-range sentinel here -- filled
   * once the config's own colours below are resolved and stored. This lets
   * wuss__resolve_colour handle a config that uses a named symbolic. */
  wuss__rebuild_palettecache(w);

  if (config != NULL)
  {
    w->backdrop            = config->backdrop;
    w->backdrop.fill.colour     = wuss__resolve_colour(w, w->backdrop.fill.colour);
    w->backdrop.fill.pattern_bg = wuss__resolve_colour(w, w->backdrop.fill.pattern_bg);
    w->body.window           = wuss__resolve_colour(w, config->body.window);
    w->body.menu             = wuss__resolve_colour(w, config->body.menu);
    w->body.window_tile      = config->body.window_tile;
  }
  else
  {
    w->backdrop.fill.colour     = wuss_NO_BACKGROUND;
    w->backdrop.fill.pattern    = screen_PATTERN_SOLID;
    w->backdrop.fill.pattern_bg = wuss_NO_BACKGROUND;
    w->backdrop.image           = NULL;
    w->body.window           = wuss__resolve_colour(w, wuss_COLOUR_GREY);
    w->body.menu             = wuss__resolve_colour(w, wuss_COLOUR_WHITE);
    w->body.window_tile      = NULL;
  }

  if (w->body.window >= w->npalette || w->body.menu >= w->npalette)
    return result_WUSS_BAD_COLOUR;

#ifdef WUSS_FURNITURE
  if (config != NULL)
  {
    pal = config->furniture;
    pal.title.bg        = wuss__resolve_colour(w, pal.title.bg);
    pal.title.fg        = wuss__resolve_colour(w, pal.title.fg);
    pal.title.focus_bg  = (pal.title.focus_bg == wuss_NO_BACKGROUND)
                        ? pal.title.bg
                        : wuss__resolve_colour(w, pal.title.focus_bg);
    pal.outline         = wuss__resolve_colour(w, pal.outline); /* NO_BACKGROUND: follows the titlebar fill, see furniture/draw.c */
    pal.back            = wuss__resolve_colour(w, pal.back);
    pal.close           = wuss__resolve_colour(w, pal.close);
    pal.toggle          = wuss__resolve_colour(w, pal.toggle);
    pal.resize          = wuss__resolve_colour(w, pal.resize);
    pal.scroll.arrows   = wuss__resolve_colour(w, pal.scroll.arrows);
    pal.scroll.wells    = wuss__resolve_colour(w, pal.scroll.wells);
    pal.scroll.sausages = wuss__resolve_colour(w, pal.scroll.sausages);
    pal.pressed         = wuss__resolve_colour(w, pal.pressed);
    pal.scroll.active   = (pal.scroll.active == wuss_NO_BACKGROUND)
                        ? pal.pressed
                        : wuss__resolve_colour(w, pal.scroll.active);
  }
  else
  {
    bg = DEFAULT_BG;
    fg = default_fg(w);

    pal.title.bg        = bg;
    pal.title.fg        = fg;
    pal.title.focus_bg  = wuss_nearest_colour(w, 0xFF, 0xEE, 0xAA); /* cream */
    pal.outline         = bg;
    pal.back            = fg;
    pal.close           = fg;
    pal.toggle          = fg;
    pal.resize          = bg;
    pal.scroll.arrows   = bg;
    pal.scroll.wells    = bg;
    pal.scroll.sausages = fg;
    pal.scroll.active   = pal.title.focus_bg;
    pal.pressed         = fg;
  }

  if (pal.title.bg        >= w->npalette ||
      pal.title.fg        >= w->npalette ||
      pal.title.focus_bg  >= w->npalette ||
      (pal.outline        >= w->npalette &&
       pal.outline        != wuss_NO_BACKGROUND) ||
      pal.back            >= w->npalette ||
      pal.close           >= w->npalette ||
      pal.toggle          >= w->npalette ||
      pal.resize          >= w->npalette ||
      pal.scroll.arrows   >= w->npalette ||
      pal.scroll.wells    >= w->npalette ||
      pal.scroll.sausages >= w->npalette ||
      pal.scroll.active   >= w->npalette ||
      pal.pressed         >= w->npalette ||
      apply_bevel(w, config) != result_OK)
    return result_WUSS_BAD_COLOUR;

  w->furniture_colours = pal;

  /* toolsprites fix the height */
  if (config == NULL || config->titlebar_height < 0)
    w->titlebar_height_config = 0;
  else if (config->titlebar_height > 0)
    w->titlebar_height_config = config->titlebar_height;
  if (w->titlebar_height_config > 0 && w->toolsprites == NULL)
  {
    w->titlebar_height = w->titlebar_height_config;
  }
  else
  {
    w->titlebar_height = wuss__titlebar_height_auto(w);
  }
#else /* !WUSS_FURNITURE */
#ifdef WUSS_ICONS
  if (apply_bevel(w, config) != result_OK)
    return result_WUSS_BAD_COLOUR;
#else
  if (wuss__validate_fill(w, &w->backdrop.fill) != result_OK)
    return result_WUSS_BAD_COLOUR;
#endif
#endif /* WUSS_FURNITURE */

  if (config != NULL && config->mouse.double_click_ms > 0)
    w->input.double_click_ms = config->mouse.double_click_ms;
  else
    w->input.double_click_ms = WUSS_DEFAULT_DOUBLE_CLICK_MS;

  if (config != NULL && config->mouse.double_click_px > 0)
    w->input.double_click_px = config->mouse.double_click_px;
  else
    w->input.double_click_px = WUSS_DEFAULT_DOUBLE_CLICK_PX;

  if (config != NULL && config->mouse.drag_threshold_px > 0)
    w->input.drag_threshold_px = config->mouse.drag_threshold_px;
  else
    w->input.drag_threshold_px = WUSS_DEFAULT_DRAG_THRESHOLD_PX;

  w->input.flags = 0;
  if (config != NULL && config->mouse.outline_drags)
    w->input.flags |= wuss_INPUT__OUTLINE_DRAGS;
  if (config != NULL && config->mouse.no_window_snap)
    w->input.flags |= wuss_INPUT__NO_WINDOW_SNAP;
  if (config != NULL && config->mouse.no_safe_area_snap)
    w->input.flags |= wuss_INPUT__NO_SAFE_AREA_SNAP;

#ifdef WUSS_ICONS
  {
    wuss_colour_t track, value, surround;

    if (config != NULL)
    {
      track = (config->slider.track == wuss_NO_BACKGROUND)
            ? w->body.window
            : wuss__resolve_colour(w, config->slider.track);
      value = (config->slider.value == wuss_NO_BACKGROUND)
            ? w->button.bg
            : wuss__resolve_colour(w, config->slider.value);
      surround = (config->slider.surround == wuss_NO_BACKGROUND)
               ? w->button.bg
               : wuss__resolve_colour(w, config->slider.surround);
    }
    else
    {
      track    = w->body.window;
      value    = w->button.bg;
      surround = w->button.bg;
    }

    if (track >= w->npalette || value >= w->npalette || surround >= w->npalette)
      return result_WUSS_BAD_COLOUR;

    w->slider.track    = track;
    w->slider.value    = value;
    w->slider.surround = surround;
  }
#endif

  /* Second pass: the chrome colours are stored and concrete now, so fill in
   * the chrome-role symbolic slots (wuss_COLOUR_TITLE_BG etc.). */
  wuss__rebuild_palettecache(w);

  return result_OK;
}

void wuss__reresolve_colours(wuss_t *wuss)
{
  wuss_window_t *win;
#ifdef WUSS_ICONS
  int          i;
  wuss_icon_t *icon;
#endif

  for (win = wuss__z_first(wuss); win != NULL; win = wuss__z_below(win))
  {
    win->bg.fill.colour     = wuss__resolve_colour(wuss, win->bg_raw.colour);
    win->bg.fill.pattern_bg = wuss__resolve_colour(wuss,
                                                   win->bg_raw.pattern_bg);
#ifdef WUSS_ICONS
    for (i = 0; i < win->nicons; i++)
    {
      icon = win->icons[i];
      icon->spec.fg = wuss__resolve_colour(wuss, icon->raw_fg);
      icon->spec.bg = wuss__resolve_colour(wuss, icon->raw_bg);
      if (icon->spec.type == wuss_ICON_TYPE_MENU_ENTRY)
        icon->spec.u.menu_entry.swatch = wuss__resolve_colour(wuss,
                                                              icon->raw_swatch);
    }
#endif
  }
}

result_t wuss_set_config(wuss_t *wuss, const wuss_config_t *config)
{
  result_t rc;
  wuss_t  *saved;

  assert(wuss   != NULL);
  assert(config != NULL);

  /* wuss__apply_config stores as it goes, so snapshot the lot to roll back
   * a config that fails validation part way through */
  saved = wuss__malloc(wuss, sizeof(*saved));
  if (saved == NULL)
    return result_OOM;

  *saved = *wuss;

  rc = wuss__apply_config(wuss, config);
#ifdef WUSS_FURNITURE
  /* 0 keeps the current height rather than re-deriving it */
  if (config->titlebar_height == 0)
    wuss->titlebar_height = saved->titlebar_height;
#endif
  if (rc != result_OK)
  {
    *wuss = *saved;
  }
  else
  {
    wuss__reresolve_colours(wuss);

#ifdef WUSS_FURNITURE
    wuss__regrow_all(wuss, saved->titlebar_height, wuss->toolsprites);
#endif
  }
  wuss__free(wuss, saved);
  if (rc != result_OK)
    return rc;

  rc = wuss__broadcast_palette(wuss);

  wuss__invalidate_screen(wuss);

  {
    result_t lrc;

    lrc = wuss__relayout_all(wuss);
    if (lrc != result_OK && rc == result_OK)
      rc = lrc;
  }

  return rc;
}
