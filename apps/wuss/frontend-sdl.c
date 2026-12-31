/* wuss/frontend-sdl.c -- SDL backend for the Wuss interactive app */

#ifdef WUSS_APP
#ifdef USE_SDL

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef FORTIFY
#include "fortify/fortify.h"
#endif

#include "base/result.h"
#include "base/utils.h"
#include "framebuf/bitmap.h"
#include "framebuf/colour.h"
#include "framebuf/pixelfmt.h"
#include "geom/point.h"
#include "wuss/wuss.h"

#include <SDL3/SDL.h>

#include "sdl/crt.h"

#include "choices.h"
#include "frontend.h"
#include "tasks/tasks.h" /* tasks_FLAG_SWAP_MOUSE_BUTTONS */

/* Screen pixel format for the app, chosen at run time via --depth: 32 =
 * pixelfmt_bgrx8888 (feeds SDL directly, no per-frame conversion); 8 =
 * pixelfmt_p8; 16 = pixelfmt_rgb565 (64K colours); 15 = pixelfmt_rgbx5551
 * (32K colours); 4 (the default) = pixelfmt_p4 paletted (exercises
 * screen_copy_rect's nibble-packed blit path instead); 2 = pixelfmt_p2; 1 =
 * pixelfmt_p1 monochrome. Paletted and 15/16 depths are converted to bgrx8888 per
 * frame via bitmap_convert. Stashed in struct wuss_frontend so present() can
 * branch on it. */

/* Integer window zoom: the fixed Wuss screen is drawn at this many device
 * pixels per screen pixel; a Retina display has two device pixels per
 * window unit. The initial value comes from -scale (0 => the default here,
 * times the display's content scale); Ctrl-= steps it up, Ctrl-- down,
 * clamped to [WUSS_SDL_MIN_SCALE, WUSS_SDL_MAX_SCALE]. */
#define WUSS_SDL_DEFAULT_SCALE 2
#define WUSS_SDL_MIN_SCALE     1
#define WUSS_SDL_MAX_SCALE     8

/* Black margin around the Wuss screen, in window units, independent of the
 * zoom. */
#define WUSS_SDL_BORDER        16

/* Chase H.Q.'s by-eye tuning: the knobs' starting values, which Display then
 * changes */
static const crt_params_t sdl_crt_defaults =
{
  0.025f, /* curvature */
  0.5f,   /* bloom_threshold */
  0.025f, /* bloom_intensity */
  1.1f,   /* brightness */
  1.1f,   /* contrast */
  1.0f,   /* saturation */
  0.75f,  /* scanline_intensity */
  0.3f,   /* vignette_strength */
  0.6f,   /* chroma_bleed */
  0.0f    /* glitch */
};

/* ----------------------------------------------------------------------- */

/* wuss_frontend::flags bits */
enum
{
  sdl_FLAG_FULLSCREEN     = 1u << 0, /* window is full screen: the screen
                                      * resolution follows the display */
  sdl_FLAG_RESIZE_PENDING = 1u << 1, /* hand out a wuss_INPUT_RESIZE on the
                                      * next poll */
  sdl_FLAG_BUSY           = 1u << 2  /* see wuss_frontend_set_busy */
};

struct wuss_frontend
{
  SDL_Window          *window;
  SDL_Renderer        *renderer;
  SDL_Texture         *texture;
  crt_t               *crt; /* non-NULL: presenting via the CRT shader
                             * instead of renderer/texture (Debug > CRT) */
  crt_params_t         crt_params; /* the CRT shader's knobs */
  int                  scr_width;
  int                  scr_height;
  int                  scale; /* device pixels per screen pixel; see WUSS_SDL_*_SCALE */
  unsigned int         flags; /* sdl_FLAG_* */
  size2d_t             windowed; /* screen size to go back to on leaving
                                  * full screen */
  int                  depth; /* framebuffer bits per pixel: 32 (bgrx8888), 16 (rgb565), 15 (rgbx5551), 8 (p8), 4 (p4), 2 (p2) or 1 (p1) */
  void                *pixels; /* the private framebuffer handed to the caller */
  bitmap_t             conv; /* scratch bgrx8888 buffer for present()'s paletted
                               * depths, sized scr_width x scr_height and reused
                               * every frame instead of allocating one per present */
  char                 text[64]; /* pending TEXT_INPUT, UTF-8 */
  const char          *text_pos; /* next code point in text to hand out */
  wuss_key_modifiers_t text_mods;
  Uint64               next_frame; /* SDL_GetTicksNS() deadline for the next present */
  SDL_Cursor          *cursors[12]; /* by wuss_pointer_shape_t, then the
                                     * busy one; each made on first use */
  wuss_pointer_shape_t shape;      /* see wuss_frontend_set_cursor */
  SDL_Cursor          *art;        /* made from art_image, else NULL to use
                                    * cursors[] */
  const bitmap_t      *art_image;  /* the last wuss_frontend_set_cursor
                                    * image, hotspot, zoom and density */
  point_t              art_hotspot;
  int                  art_scale;
  float                art_density;
};

/* ----------------------------------------------------------------------- */

static wuss_button_t sdl_button_to_wuss(Uint8 button)
{
  if (g_tasks.flags & tasks_FLAG_SWAP_MOUSE_BUTTONS)
  {
    switch (button)
    {
    case SDL_BUTTON_MIDDLE: return wuss_BUTTON_ADJUST;
    case SDL_BUTTON_RIGHT:  return wuss_BUTTON_MENU;
    default:                return wuss_BUTTON_SELECT;
    }
  }

  switch (button)
  {
  case SDL_BUTTON_MIDDLE: return wuss_BUTTON_MENU;
  case SDL_BUTTON_RIGHT:  return wuss_BUTTON_ADJUST;
  default:                return wuss_BUTTON_SELECT;
  }
}

static wuss_key_modifiers_t sdl_mods_to_wuss(SDL_Keymod mod)
{
  wuss_key_modifiers_t mods;

  mods = wuss_KEY_MOD_NONE;
  if (mod & SDL_KMOD_SHIFT)
    mods |= wuss_KEY_MOD_SHIFT;
  if (mod & SDL_KMOD_CTRL)
    mods |= wuss_KEY_MOD_CTRL;
#ifdef __APPLE__
  if (mod & SDL_KMOD_GUI) /* Cmd plays the role of Ctrl */
    mods |= wuss_KEY_MOD_CTRL;
#endif
  if (mod & SDL_KMOD_ALT)
    mods |= wuss_KEY_MOD_ALT;

  return mods;
}

/* Map a non-printing SDL key to its wuss code, or 0 if it is not one. */
static int sdl_special_key(SDL_Keycode key)
{
  if (key >= SDLK_F1 && key <= SDLK_F12)
    return wuss_KEY_F1 + (int) (key - SDLK_F1);

  switch (key)
  {
  case SDLK_RETURN:    return 13;
  case SDLK_KP_ENTER:  return 13;
  case SDLK_BACKSPACE: return 8;
  case SDLK_TAB:       return 9;
  case SDLK_ESCAPE:    return 27;
  case SDLK_UP:        return wuss_KEY_UP;
  case SDLK_DOWN:      return wuss_KEY_DOWN;
  case SDLK_LEFT:      return wuss_KEY_LEFT;
  case SDLK_RIGHT:     return wuss_KEY_RIGHT;
  case SDLK_HOME:      return wuss_KEY_HOME;
  case SDLK_END:       return wuss_KEY_END;
  case SDLK_PAGEUP:    return wuss_KEY_PAGE_UP;
  case SDLK_PAGEDOWN:  return wuss_KEY_PAGE_DOWN;
  case SDLK_INSERT:    return wuss_KEY_INSERT;
  case SDLK_DELETE:    return wuss_KEY_DELETE;
  default:             return 0;
  }
}

/* Where the Wuss screen sits in the window, in device pixels (the window
 * asks for high pixel density, so on a Retina display these are twice its
 * window units). Windowed, it fills the window inside WUSS_SDL_BORDER
 * (stretched if the user resizes it). Full screen, it is drawn at exactly
 * the zoom and centred, the leftover (less than a zoom step once the
 * resolution follows the display) left black. */
static SDL_FRect sdl_screen_rect(const wuss_frontend_t *fe)
{
  int       win_w, win_h;
  float     border;
  SDL_FRect r;

  SDL_GetWindowSizeInPixels(fe->window, &win_w, &win_h);
  border = WUSS_SDL_BORDER * SDL_GetWindowPixelDensity(fe->window);

  if (fe->flags & sdl_FLAG_FULLSCREEN)
  {
    r.w = (float) (fe->scr_width  * fe->scale);
    r.h = (float) (fe->scr_height * fe->scale);
    r.x = SDL_floorf((win_w - r.w) / 2);
    r.y = SDL_floorf((win_h - r.h) / 2);
  }
  else
  {
    r.x = border;
    r.y = border;
    r.w = win_w - 2 * border;
    r.h = win_h - 2 * border;
  }

  return r;
}

/* Size the window to show the screen at the zoom inside the border. The
 * zoom is in device pixels, the window size in window units. */
static void sdl_fit_window(const wuss_frontend_t *fe)
{
  float density;

  density = SDL_GetWindowPixelDensity(fe->window);
  SDL_SetWindowSize(fe->window,
                    (int) SDL_ceilf(fe->scr_width  * fe->scale / density) +
                    2 * WUSS_SDL_BORDER,
                    (int) SDL_ceilf(fe->scr_height * fe->scale / density) +
                    2 * WUSS_SDL_BORDER);
}

/* SDL delivers mouse coordinates in window units, which the zoom can scale
 * away from the fixed-size Wuss screen and the border offsets; map back
 * down to screen space. */
static void sdl_pos_to_scr(const wuss_frontend_t *fe,
                           float                  in_x,
                           float                  in_y,
                           int                   *out_x,
                           int                   *out_y)
{
  float     density;
  SDL_FRect r;

  density = SDL_GetWindowPixelDensity(fe->window);
  r       = sdl_screen_rect(fe);

  /* floor so the border's left/top edge maps to -1, not 0 */
  *out_x = (int) SDL_floorf((in_x * density - r.x) * fe->scr_width  / r.w);
  *out_y = (int) SDL_floorf((in_y * density - r.y) * fe->scr_height / r.h);
}

/* ----------------------------------------------------------------------- */

/* Create the plain renderer and its streaming screen texture. */
static bool sdl_renderer_open(wuss_frontend_t *fe)
{
  fe->renderer = SDL_CreateRenderer(fe->window, NULL);
  if (fe->renderer == NULL)
  {
    fprintf(stderr, "Error: SDL_CreateRenderer: %s\n", SDL_GetError());
    return false;
  }

  fe->texture = SDL_CreateTexture(fe->renderer, SDL_PIXELFORMAT_ARGB8888,
                                  SDL_TEXTUREACCESS_STREAMING,
                                  fe->scr_width, fe->scr_height);
  if (fe->texture == NULL)
  {
    fprintf(stderr, "Error: SDL_CreateTexture: %s\n", SDL_GetError());
    return false;
  }

  SDL_SetTextureBlendMode(fe->texture, SDL_BLENDMODE_NONE);
  /* keep pixels crisp when F2 scales the window up */
  SDL_SetTextureScaleMode(fe->texture, SDL_SCALEMODE_NEAREST);
  return true;
}

static void sdl_renderer_close(wuss_frontend_t *fe)
{
  if (fe->texture)  SDL_DestroyTexture(fe->texture);
  if (fe->renderer) SDL_DestroyRenderer(fe->renderer);
  fe->texture  = NULL;
  fe->renderer = NULL;
}

/* ----------------------------------------------------------------------- */

static bool sdl_depth_valid(int depth)
{
  return depth == 1 || depth == 2 || depth == 4 || depth == 8 ||
         depth == 15 || depth == 16 || depth == 32;
}

/* storage bits per pixel: 15 (32K colours, rgbx5551) still takes 16 */
static int sdl_depth_bpp(int depth)
{
  return (depth == 15) ? 16 : depth;
}

static pixelfmt_t sdl_depth_to_fmt(int depth)
{
  return (depth == 32) ? pixelfmt_bgrx8888
       : (depth == 8)  ? pixelfmt_p8
       : (depth == 16) ? pixelfmt_rgb565
       : (depth == 15) ? pixelfmt_rgbx5551
       : (depth == 4)  ? pixelfmt_p4
       : (depth == 2)  ? pixelfmt_p2
                       : pixelfmt_p1;
}

result_t wuss_frontend_open(int               width,
                            int               height,
                            const colour_t   *palette,
                            int               npalette,
                            int               depth,
                            int               scale,
                            bool              fullscreen,
                            void            **pixels,
                            int              *rowbytes,
                            pixelfmt_t       *fmt,
                            wuss_frontend_t **frontend)
{
  wuss_frontend_t *fe;
  int              stride;

  NOT_USED(palette);
  NOT_USED(npalette);

  if (!sdl_depth_valid(depth))
  {
    fprintf(stderr,
            "Error: unsupported depth %d (want 1, 2, 4, 8, 15, 16 or 32)\n", depth);
    return result_BAD_ARG;
  }

  stride = (width * sdl_depth_bpp(depth) + 7) >> 3;

  fe = calloc(1, sizeof(*fe));
  if (fe == NULL)
    return result_OOM;

  fe->scr_width  = width;
  fe->scr_height = height;
  fe->scale      = scale;
  fe->depth      = depth;
  fe->crt_params = sdl_crt_defaults;

  /* SDL may not send ENTER_FULLSCREEN for a window created full screen */
  if (fullscreen)
    fe->flags = sdl_FLAG_FULLSCREEN | sdl_FLAG_RESIZE_PENDING;
  fe->windowed = SIZE2D(width, height);

  fe->pixels = malloc((size_t) stride * height);
  if (fe->pixels == NULL)
  {
    free(fe);
    return result_OOM;
  }

  fe->conv.base = NULL;
  if (depth != 32)
  {
    fe->conv.base = malloc((size_t) width * sizeof(pixelfmt_bgrx8888_t) * height);
    if (fe->conv.base == NULL)
    {
      free(fe->pixels);
      free(fe);
      return result_OOM;
    }
  }

#ifdef SDL_HINT_MAC_PRESS_AND_HOLD /* SDL 3.4+ */
  /* holding a key repeats it rather than opening macOS's accents menu */
  SDL_SetHint(SDL_HINT_MAC_PRESS_AND_HOLD, "0");
#endif

  if (!SDL_Init(SDL_INIT_VIDEO))
  {
    fprintf(stderr, "Error: SDL_Init: %s\n", SDL_GetError());
    goto failure;
  }

  /* Without this, SDL swallows the very click that gives the window OS
   * input focus -- on macOS especially, launching or re-activating the app
   * drops the first click on it, which looked like a random "missed initial
   * click" bug. */
  SDL_SetHint(SDL_HINT_MOUSE_FOCUS_CLICKTHROUGH, "1");

  /* the default zoom keeps the screen the same size in window units on
   * any display: a Retina display (content scale 2) doubles it */
  if (scale <= 0)
    scale = (int) SDL_lroundf(WUSS_SDL_DEFAULT_SCALE *
                              SDL_GetDisplayContentScale(SDL_GetPrimaryDisplay()));
  fe->scale = CLAMP(scale, WUSS_SDL_MIN_SCALE, WUSS_SDL_MAX_SCALE);

  fe->window = SDL_CreateWindow(WUSS_WINDOW_TITLE,
                                width  * fe->scale + 2 * WUSS_SDL_BORDER,
                                height * fe->scale + 2 * WUSS_SDL_BORDER,
                                SDL_WINDOW_HIGH_PIXEL_DENSITY |
                                (fullscreen ? SDL_WINDOW_FULLSCREEN : 0));
  if (fe->window == NULL)
  {
    fprintf(stderr, "Error: SDL_CreateWindow: %s\n", SDL_GetError());
    goto failure;
  }
  /* the density is only known now the window exists */
  if (!fullscreen)
    sdl_fit_window(fe);

#ifndef __EMSCRIPTEN__
  /* Emscripten's keypress-based TEXT_INPUT is unreliable; its KEY_DOWN
   * already carries the composed character (see wuss_frontend_poll) */
  SDL_StartTextInput(fe->window);
#endif

  if (!sdl_renderer_open(fe))
    goto failure;

  *fmt = sdl_depth_to_fmt(depth);

  if (fe->conv.base != NULL)
    bitmap_init(NULL, &fe->conv, SIZE2D(width, height), pixelfmt_bgrx8888,
               width * sizeof(pixelfmt_bgrx8888_t), NULL, fe->conv.base);

  *pixels   = fe->pixels;
  *rowbytes = stride;
  *frontend = fe;
  return result_OK;


failure:

  sdl_renderer_close(fe);
  if (fe->window)   SDL_DestroyWindow(fe->window);
  SDL_Quit();
  free(fe->conv.base);
  free(fe->pixels);
  free(fe);
  return result_TEST_FAILED;
}

result_t wuss_frontend_resize(wuss_frontend_t *fe,
                              int              width,
                              int              height,
                              int              depth,
                              void           **pixels,
                              int             *rowbytes,
                              pixelfmt_t      *fmt)
{
  int          stride;
  void        *new_pixels;
  void        *new_conv;
  SDL_Texture *new_texture;
  bool         resized;
  int          win_w, win_h;

  if (!sdl_depth_valid(depth))
    return result_BAD_ARG;

  resized = (width != fe->scr_width || height != fe->scr_height);

  stride = (width * sdl_depth_bpp(depth) + 7) >> 3;

  new_pixels = malloc((size_t) stride * height);
  if (new_pixels == NULL)
    return result_OOM;

  new_conv = NULL;
  if (depth != 32)
  {
    new_conv = malloc((size_t) width * sizeof(pixelfmt_bgrx8888_t) * height);
    if (new_conv == NULL)
    {
      free(new_pixels);
      return result_OOM;
    }
  }

  /* the CRT path resizes its own texture on the next present */
  new_texture = NULL;
  if (fe->crt == NULL)
  {
    new_texture = SDL_CreateTexture(fe->renderer, SDL_PIXELFORMAT_ARGB8888,
                                    SDL_TEXTUREACCESS_STREAMING, width, height);
    if (new_texture == NULL)
    {
      free(new_conv);
      free(new_pixels);
      return result_TEST_FAILED;
    }
    SDL_SetTextureBlendMode(new_texture, SDL_BLENDMODE_NONE);
    SDL_SetTextureScaleMode(new_texture, SDL_SCALEMODE_NEAREST);

    SDL_DestroyTexture(fe->texture);
  }
  free(fe->pixels);
  free(fe->conv.base);

  fe->texture    = new_texture;
  fe->pixels     = new_pixels;
  fe->scr_width  = width;
  fe->scr_height = height;
  fe->depth      = depth;

  fe->conv.base = new_conv;
  if (new_conv != NULL)
    bitmap_init(NULL, &fe->conv, SIZE2D(width, height), pixelfmt_bgrx8888,
               width * sizeof(pixelfmt_bgrx8888_t), NULL, new_conv);

  if ((fe->flags & sdl_FLAG_FULLSCREEN) == 0)
  {
    sdl_fit_window(fe);
  }
  else if (resized)
  {
    /* Full screen, the window keeps the display's size (resizing it would
     * feed back through SDL_EVENT_WINDOW_RESIZED). A size picked here wins
     * over a resize the zoom queued, and the zoom becomes the largest that
     * fits it. */
    fe->flags &= ~sdl_FLAG_RESIZE_PENDING;
    SDL_GetWindowSizeInPixels(fe->window, &win_w, &win_h);
    fe->scale = MIN(win_w / width, win_h / height);
    fe->scale = CLAMP(fe->scale, WUSS_SDL_MIN_SCALE, WUSS_SDL_MAX_SCALE);
  }

  *pixels   = fe->pixels;
  *rowbytes = stride;
  *fmt      = sdl_depth_to_fmt(depth);
  return result_OK;
}

bool wuss_frontend_poll(wuss_frontend_t *fe, wuss_input_t *event)
{
  SDL_Event ev;

  for (;;)
  {
    /* hand out a TEXT_INPUT string one code point per call */
    if (fe->text_pos != NULL && *fe->text_pos != '\0')
    {
      event->kind = wuss_INPUT_KEY;
      event->key  = (int) SDL_StepUTF8(&fe->text_pos, NULL);
      event->mods = fe->text_mods;
      return true;
    }

    if (fe->flags & sdl_FLAG_RESIZE_PENDING)
    {
      size2d_t size;
      int      win_w, win_h;

      fe->flags &= ~sdl_FLAG_RESIZE_PENDING;
      size = fe->windowed;
      if (fe->flags & sdl_FLAG_FULLSCREEN)
      {
        SDL_GetWindowSizeInPixels(fe->window, &win_w, &win_h);
        size = SIZE2D(win_w / fe->scale, win_h / fe->scale);
      }

      if (size.w != fe->scr_width || size.h != fe->scr_height)
      {
        event->kind = wuss_INPUT_RESIZE;
        event->size = size;
        return true;
      }
    }

    if (!SDL_PollEvent(&ev))
      return false;

    switch (ev.type)
    {
    case SDL_EVENT_QUIT:
      event->kind = wuss_INPUT_QUIT;
      return true;

    case SDL_EVENT_KEY_DOWN:
      {
        wuss_key_modifiers_t mods;
        int                  key;

        /* Alt-Return toggles full screen; the frontend keeps it */
        if ((ev.key.key == SDLK_RETURN || ev.key.key == SDLK_KP_ENTER) &&
            (ev.key.mod & SDL_KMOD_ALT) && !ev.key.repeat)
        {
          SDL_SetWindowFullscreen(fe->window,
                                  !(SDL_GetWindowFlags(fe->window) &
                                    SDL_WINDOW_FULLSCREEN));
          continue;
        }

        mods = sdl_mods_to_wuss(ev.key.mod);
        key  = sdl_special_key(ev.key.key);
        /* Plain printables arrive via TEXT_INPUT; only take them here when
         * Ctrl or Alt turns them into a command. */
        if (key == 0 &&
            (mods & (wuss_KEY_MOD_CTRL | wuss_KEY_MOD_ALT)) &&
            !(ev.key.key & SDLK_SCANCODE_MASK))
          key = (int) ev.key.key;
#ifdef __EMSCRIPTEN__
        /* no TEXT_INPUT here: SDL keymaps the browser's KeyboardEvent.key
         * under the current modifiers, but ev.key.key is the unshifted key,
         * so look up the shifted/composed one */
        if (key == 0)
        {
          SDL_Keycode k;

          k = SDL_GetKeyFromScancode(ev.key.scancode, ev.key.mod, false);
          if (k >= ' ' && k != 127 && !(k & SDLK_SCANCODE_MASK))
            key = (int) k;
        }
#endif
        if (key == 0)
          continue;

        event->kind = wuss_INPUT_KEY;
        event->key  = key;
        event->mods = mods;
      }
      return true;

    case SDL_EVENT_KEY_UP:
      {
        int key;

        /* no TEXT_INPUT counterpart to a release, so a printable is its
         * unshifted keycode */
        key = sdl_special_key(ev.key.key);
        if (key == 0 && !(ev.key.key & SDLK_SCANCODE_MASK))
          key = (int) ev.key.key;
        if (key == 0)
          continue;

        event->kind = wuss_INPUT_KEY_UP;
        event->key  = key;
        event->mods = sdl_mods_to_wuss(ev.key.mod);
      }
      return true;

    case SDL_EVENT_TEXT_INPUT:
      /* KEY_DOWN already sent Ctrl/Alt combinations (and on macOS Alt would
       * compose a different character here): drop the duplicate. */
      if (sdl_mods_to_wuss(SDL_GetModState()) &
          (wuss_KEY_MOD_CTRL | wuss_KEY_MOD_ALT))
        continue;

      /* ponytail: text past sizeof(fe->text) is dropped; IME bursts that
       * long are not expected in the app */
      SDL_strlcpy(fe->text, ev.text.text, sizeof(fe->text));
      fe->text_pos  = fe->text;
      fe->text_mods = sdl_mods_to_wuss(SDL_GetModState());
      continue;

    case SDL_EVENT_MOUSE_BUTTON_DOWN:
      {
        int x, y;

        sdl_pos_to_scr(fe, ev.button.x, ev.button.y, &x, &y);
        event->kind   = wuss_INPUT_MOUSE_DOWN;
        event->pos    = POINT(x, y);
        event->button = sdl_button_to_wuss(ev.button.button);
        event->mods   = sdl_mods_to_wuss(SDL_GetModState());
      }
      return true;

    case SDL_EVENT_MOUSE_BUTTON_UP:
      {
        int x, y;

        sdl_pos_to_scr(fe, ev.button.x, ev.button.y, &x, &y);
        event->kind   = wuss_INPUT_MOUSE_UP;
        event->pos    = POINT(x, y);
        event->button = sdl_button_to_wuss(ev.button.button);
        event->mods   = sdl_mods_to_wuss(SDL_GetModState());
      }
      return true;

    case SDL_EVENT_MOUSE_MOTION:
      {
        int x, y;

        sdl_pos_to_scr(fe, ev.motion.x, ev.motion.y, &x, &y);
        event->kind = wuss_INPUT_MOUSE_MOVE;
        event->pos  = POINT(x, y);
        event->mods = sdl_mods_to_wuss(SDL_GetModState());
      }
      return true;

    case SDL_EVENT_WINDOW_MOUSE_LEAVE:
      event->kind = wuss_INPUT_MOUSE_LEAVE;
      return true;

    /* a change the user made is a choice; one requested at start-up
     * (--fullscreen) arrives with sdl_FLAG_FULLSCREEN already set, and one
     * made by a reset finds the choice already matching */
    case SDL_EVENT_WINDOW_ENTER_FULLSCREEN:
      if ((fe->flags & sdl_FLAG_FULLSCREEN) == 0)
        fe->windowed = SIZE2D(fe->scr_width, fe->scr_height);
      if ((fe->flags & sdl_FLAG_FULLSCREEN) == 0 &&
          (g_choices.flags & choices_FLAG_FULLSCREEN) == 0)
      {
        g_choices.flags |= choices_FLAG_FULLSCREEN;
        (void) choices_save();
      }
      fe->flags |= sdl_FLAG_FULLSCREEN | sdl_FLAG_RESIZE_PENDING;
      continue;

    case SDL_EVENT_WINDOW_LEAVE_FULLSCREEN:
      if ((fe->flags & sdl_FLAG_FULLSCREEN) &&
          (g_choices.flags & choices_FLAG_FULLSCREEN))
      {
        g_choices.flags &= ~choices_FLAG_FULLSCREEN;
        (void) choices_save();
      }
      fe->flags &= ~sdl_FLAG_FULLSCREEN;
      fe->flags |= sdl_FLAG_RESIZE_PENDING;
      continue;

    case SDL_EVENT_WINDOW_RESIZED:
      /* the full-screen size can settle after ENTER_FULLSCREEN (macOS
       * animates into it), or the display mode can change under it */
      if (fe->flags & sdl_FLAG_FULLSCREEN)
        fe->flags |= sdl_FLAG_RESIZE_PENDING;
      continue;

    case SDL_EVENT_MOUSE_WHEEL:
      {
        int   x, y;
        float wheel;

        sdl_pos_to_scr(fe, ev.wheel.mouse_x, ev.wheel.mouse_y, &x, &y);
        event->mods = sdl_mods_to_wuss(SDL_GetModState());
        wheel       = ev.wheel.y;
        /* macOS and some browsers turn Shift and the wheel into a sideways
         * wheel, whose x SDL counts the other way: put it back */
        if (wheel == 0.0f && (event->mods & wuss_KEY_MOD_SHIFT))
          wheel = -ev.wheel.x;
#ifdef __EMSCRIPTEN__
        wheel *= 4; /* browser wheel steps are small; scale before truncating */
#endif
        if ((int) wheel == 0)
          continue; /* sideways, or too small a step to act on */

        event->kind  = wuss_INPUT_WHEEL;
        event->pos   = POINT(x, y);
        event->wheel = (g_tasks.flags & tasks_FLAG_REVERSE_SCROLL) ?
                       -(int) wheel : (int) wheel;
      }
      return true;

    default:
      continue;
    }
  }
}

void wuss_frontend_present(wuss_frontend_t *fe,
                           const bitmap_t  *bm,
                           const box_t     *dirty)
{
  SDL_FRect screen;
  float     density;
  SDL_Rect  viewport;
  Uint64    now;

  if (fe->depth == 32)
  {
    if (fe->crt == NULL)
      SDL_UpdateTexture(fe->texture, NULL, bm->base, bm->rowbytes);
  }
  else
  {
    result_t rc;
    int      ppb;
    int      x0, y0, x1, y1;
    bitmap_t rows, out;
    SDL_Rect rect;

    /* the CRT path uploads a whole frame from `fe->conv`, so convert it all */
    if (fe->crt != NULL)
      dirty = NULL;

    /* Sub-byte formats (p1/p2/p4) pack several pixels per byte and the
     * converters assume a row starts on a byte, so widen the dirty columns
     * out to whole bytes. */
    ppb = (fe->depth < 8) ? 8 / fe->depth : 1;
    x0  = (dirty != NULL) ? CLAMP(dirty->x0, 0, bm->size.w) : 0;
    y0  = (dirty != NULL) ? CLAMP(dirty->y0, 0, bm->size.h) : 0;
    x1  = (dirty != NULL) ? CLAMP(dirty->x1, 0, bm->size.w) : bm->size.w;
    y1  = (dirty != NULL) ? CLAMP(dirty->y1, 0, bm->size.h) : bm->size.h;
    x0 -= x0 % ppb;
    x1  = MIN(x1 + (ppb - 1) - (x1 + ppb - 1) % ppb, bm->size.w);
    if (x1 <= x0 || y1 <= y0)
      goto present;

    rc = bitmap_init(NULL, &rows,
                     SIZE2D(x1 - x0, y1 - y0),
                     bm->format,
                     bm->rowbytes,
                     NULL,
                     (unsigned char *) bm->base + y0 * bm->rowbytes +
                       (x0 * sdl_depth_bpp(fe->depth) >> 3));
    if (rc != result_OK)
      goto present;

    /* borrow the palette: passing it to bitmap_init would allocate a copy
     * for this stack wrapper on every frame */
    rows.palette = bm->palette;

    /* wuss draws into a paletted bitmap; SDL wants bgrx. bitmap_convert_into
     * reads the palette straight off `bm`, which the caller updates when the
     * palette task's picker menu changes it, so a live palette change just
     * shows up in the next converted frame. `fe->conv`'s buffer is sized for
     * the full screen, so any dirty subset fits packed tightly; only its
     * size/rowbytes need to match this call's crop. */
    bitmap_init(NULL, &out, rows.size, pixelfmt_bgrx8888,
               rows.size.w * sizeof(pixelfmt_bgrx8888_t), NULL, fe->conv.base);

    if (bitmap_convert_into(&rows, pixelfmt_bgrx8888, &out) == result_OK &&
        fe->crt == NULL)
    {
      rect.x = x0;
      rect.y = y0;
      rect.w = x1 - x0;
      rect.h = y1 - y0;

      SDL_UpdateTexture(fe->texture, &rect, out.base, out.rowbytes);
    }
  }

present:
  screen = sdl_screen_rect(fe);

  if (fe->crt != NULL)
  {
    density    = SDL_GetWindowPixelDensity(fe->window);
    viewport.x = (int) (screen.x / density);
    viewport.y = (int) (screen.y / density);
    viewport.w = (int) (screen.w / density);
    viewport.h = (int) (screen.h / density);

    crt_render(fe->crt, fe->window,
               (fe->depth == 32) ? bm->base : fe->conv.base,
               fe->scr_width, fe->scr_height, &viewport, &fe->crt_params);
  }
  else
  {
    SDL_SetRenderDrawColor(fe->renderer, 0, 0, 0, 255);
    SDL_RenderClear(fe->renderer);
    SDL_RenderTexture(fe->renderer, fe->texture, NULL, &screen);
    SDL_RenderPresent(fe->renderer);
  }

  /* Pace to 60 Hz by sleeping only for what's left of this frame's slot, so
   * the frame's own work counts towards it. When running late, restart the
   * schedule from now rather than trying to catch up. */
  now = SDL_GetTicksNS();
  if (fe->next_frame > now)
    SDL_DelayNS(fe->next_frame - now);
  else
    fe->next_frame = now;
  fe->next_frame += SDL_NS_PER_SECOND / 60;
}

void wuss_frontend_zoom(wuss_frontend_t *fe, int delta)
{
  int scale;

  scale = CLAMP(fe->scale + delta, WUSS_SDL_MIN_SCALE, WUSS_SDL_MAX_SCALE);
  if (scale == fe->scale)
    return;

  fe->scale = scale;
  if (fe->flags & sdl_FLAG_FULLSCREEN)
  {
    /* the window can't grow: the resolution follows the zoom instead */
    fe->flags |= sdl_FLAG_RESIZE_PENDING;
    return;
  }
  sdl_fit_window(fe);
}

int wuss_frontend_get_zoom(const wuss_frontend_t *fe)
{
  return fe->scale;
}

void wuss_frontend_set_fullscreen(wuss_frontend_t *fe, bool on)
{
  /* the ENTER/LEAVE_FULLSCREEN events do the rest */
  SDL_SetWindowFullscreen(fe->window, on);
}

bool wuss_frontend_set_crt(wuss_frontend_t *fe, bool on)
{
  if (on == (fe->crt != NULL))
    return on;

  /* the renderer and the GPU device can't share the window's swapchain, so
   * one goes before the other comes */
  if (on)
  {
    sdl_renderer_close(fe);
    fe->crt = crt_create(NULL, fe->window, crt_FORMAT_BGRX8888);
    if (fe->crt != NULL)
      return true;

    fprintf(stderr, "Warning: CRT effect unavailable, drawing plainly\n");
  }
  else
  {
    crt_destroy(fe->crt, fe->window);
    fe->crt = NULL;
  }

  (void) sdl_renderer_open(fe);
  return false;
}

/* crt_params_t is all floats in wuss_CRT_* order, so it copies as an array */
typedef char sdl_crt_params_match[(sizeof(crt_params_t) ==
                                   wuss_CRT__LIMIT * sizeof(float)) ? 1 : -1];

void wuss_frontend_get_crt_params(const wuss_frontend_t *fe,
                                  float                  params[wuss_CRT__LIMIT])
{
  memcpy(params, &fe->crt_params, sizeof(fe->crt_params));
}

void wuss_frontend_set_crt_params(wuss_frontend_t *fe,
                                  const float      params[wuss_CRT__LIMIT])
{
  memcpy(&fe->crt_params, params, sizeof(fe->crt_params));
}

bool wuss_frontend_hide_pointer(wuss_frontend_t *fe, bool hide)
{
  NOT_USED(fe);

  if (hide)
    SDL_HideCursor();
  else
    SDL_ShowCursor();

  return hide;
}

/* Show the cursor for fe's busy state and shape */
static void sdl_update_cursor(wuss_frontend_t *fe)
{
  static const SDL_SystemCursor ids[NELEMS(fe->cursors)] =
  {
    SDL_SYSTEM_CURSOR_DEFAULT,     /* wuss_POINTER_SHAPE_ARROW */
    SDL_SYSTEM_CURSOR_TEXT,        /* wuss_POINTER_SHAPE_CARET */
    SDL_SYSTEM_CURSOR_DEFAULT,     /* wuss_POINTER_SHAPE_MENU: none native */
    SDL_SYSTEM_CURSOR_MOVE,        /* wuss_POINTER_SHAPE_GRAB: a closed hand
                                    * on macOS */
    SDL_SYSTEM_CURSOR_NWSE_RESIZE, /* wuss_POINTER_SHAPE_RESIZE */
    SDL_SYSTEM_CURSOR_CROSSHAIR,   /* wuss_POINTER_SHAPE_CROSSHAIR */
    SDL_SYSTEM_CURSOR_POINTER,     /* wuss_POINTER_SHAPE_POINT */
    SDL_SYSTEM_CURSOR_NOT_ALLOWED, /* wuss_POINTER_SHAPE_NO_ENTRY */
    SDL_SYSTEM_CURSOR_CROSSHAIR,   /* wuss_POINTER_SHAPE_EYEDROPPER: none
                                    * native */
    SDL_SYSTEM_CURSOR_EW_RESIZE,   /* wuss_POINTER_SHAPE_HRESIZE */
    SDL_SYSTEM_CURSOR_MOVE,        /* wuss_POINTER_SHAPE_COPY: none native */
    SDL_SYSTEM_CURSOR_WAIT         /* busy */
  };
  int i;

  if ((fe->flags & sdl_FLAG_BUSY) == 0 && fe->art != NULL)
  {
    (void) SDL_SetCursor(fe->art);
    return;
  }

  i = (fe->flags & sdl_FLAG_BUSY) ? (int) NELEMS(fe->cursors) - 1 : (int) fe->shape;
  if (fe->cursors[i] == NULL)
    fe->cursors[i] = SDL_CreateSystemCursor(ids[i]);

  (void) SDL_SetCursor(fe->cursors[i] != NULL ? fe->cursors[i]
                                              : SDL_GetDefaultCursor());
}

void wuss_frontend_set_busy(wuss_frontend_t *fe, bool busy)
{
  if (busy)
    fe->flags |= sdl_FLAG_BUSY;
  else
    fe->flags &= ~sdl_FLAG_BUSY;
  sdl_update_cursor(fe);
}

/* Make a colour cursor from "image", magnified by the zoom. SDL sizes a
 * cursor in window units, so on a high-density display the device-pixel
 * image goes in as the alternate of one shrunk to window units. NULL on
 * failure, e.g. a paletted image. */
static SDL_Cursor *sdl_make_cursor(wuss_frontend_t *fe,
                                   const bitmap_t  *image,
                                   point_t          hotspot,
                                   float            density)
{
  SDL_Cursor  *cursor;
  bitmap_t     copy;
  SDL_Surface *src;
  SDL_Surface *full;
  SDL_Surface *base;

  cursor = NULL;
  if (bitmap_clone(NULL, image, &copy) != result_OK)
    return NULL;

  src = NULL;
  if (bitmap_convert_in_place(&copy, pixelfmt_bgra8888) == result_OK)
    src = SDL_CreateSurfaceFrom(copy.size.w, copy.size.h,
                                SDL_PIXELFORMAT_ARGB8888, copy.base,
                                copy.rowbytes);
  full = NULL;
  if (src != NULL)
    full = SDL_ScaleSurface(src, src->w * fe->scale, src->h * fe->scale,
                            SDL_SCALEMODE_NEAREST);
  if (full != NULL)
  {
    base = full;
    if (density > 1.0f)
    {
      base = SDL_ScaleSurface(full, (int) SDL_ceilf(full->w / density),
                              (int) SDL_ceilf(full->h / density),
                              SDL_SCALEMODE_NEAREST);
      if (base != NULL)
        (void) SDL_AddSurfaceAlternateImage(base, full);
    }
    if (base != NULL)
      cursor = SDL_CreateColorCursor(base,
                                     (int) (hotspot.x * fe->scale / density),
                                     (int) (hotspot.y * fe->scale / density));
    if (base != full)
      SDL_DestroySurface(base);
    SDL_DestroySurface(full);
  }

  SDL_DestroySurface(src);
  free(copy.base);
  free(copy.palette);
  return cursor;
}

void wuss_frontend_set_cursor(wuss_frontend_t     *fe,
                              wuss_pointer_shape_t shape,
                              const bitmap_t      *image,
                              point_t              hotspot)
{
  float density;
  bool  remake;

  density = MAX(SDL_GetWindowPixelDensity(fe->window), 1.0f);
  remake  = image != fe->art_image ||
            hotspot.x != fe->art_hotspot.x ||
            hotspot.y != fe->art_hotspot.y ||
            fe->scale != fe->art_scale || density != fe->art_density;
  if (!remake && shape == fe->shape)
    return;

  fe->shape = shape;
  if (remake)
  {
    SDL_DestroyCursor(fe->art);
    fe->art         = image ? sdl_make_cursor(fe, image, hotspot, density)
                            : NULL;
    fe->art_image   = image;
    fe->art_hotspot = hotspot;
    fe->art_scale   = fe->scale;
    fe->art_density = density;
  }
  sdl_update_cursor(fe);
}

unsigned int wuss_frontend_ms(wuss_frontend_t *fe)
{
  NOT_USED(fe);

  return (unsigned int) SDL_GetTicks();
}

void wuss_frontend_capture_mouse(wuss_frontend_t *fe, bool capture)
{
  NOT_USED(fe);

  SDL_CaptureMouse(capture);
}

void wuss_frontend_warp_pointer(wuss_frontend_t *fe, point_t p)
{
  float     density;
  SDL_FRect r;

  density = SDL_GetWindowPixelDensity(fe->window);
  r       = sdl_screen_rect(fe);

  /* the inverse of sdl_pos_to_scr, aimed at the middle of the screen pixel
   * so its floor lands back on "p" */
  SDL_WarpMouseInWindow(fe->window,
                        (r.x + (p.x + 0.5f) * r.w / fe->scr_width) / density,
                        (r.y + (p.y + 0.5f) * r.h / fe->scr_height) / density);
}

void wuss_frontend_set_palette(wuss_frontend_t *fe,
                               const colour_t  *palette,
                               int              npalette)
{
  NOT_USED(fe);
  NOT_USED(palette);
  NOT_USED(npalette);
  /* SDL has no physical palette: the p4 -> bgrx conversion in present() reads
   * the palette straight off the caller's bitmap_t, which it has already
   * updated. Nothing to do here. */
}

void wuss_frontend_close(wuss_frontend_t *fe)
{
  int i;

  if (fe == NULL)
    return;

  crt_destroy(fe->crt, fe->window);
  sdl_renderer_close(fe);
  for (i = 0; i < (int) NELEMS(fe->cursors); i++)
    SDL_DestroyCursor(fe->cursors[i]);
  SDL_DestroyCursor(fe->art);
  SDL_DestroyWindow(fe->window);
  SDL_Quit();

  free(fe->conv.base);
  free(fe->pixels);
  free(fe);
}

#endif /* USE_SDL */
#endif /* WUSS_APP */

/* ----------------------------------------------------------------------- */

void wuss_frontend_clipboard_set(wuss_frontend_t *frontend, const char *utf8)
{
  NOT_USED(frontend);
  SDL_SetClipboardText(utf8);
}

void wuss_frontend_clipboard_pull(wuss_frontend_t *frontend, wuss_t *wuss)
{
  char *text;

  NOT_USED(frontend);
  if (!SDL_HasClipboardText())
    return;

  text = SDL_GetClipboardText();
  if (text == NULL)
    return;

  if (strcmp(text, wuss_clipboard_get(wuss)) != 0)
    (void) wuss_clipboard_set(wuss, text);

  SDL_free(text);
}
