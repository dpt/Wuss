/* wuss/main.c -- Wuss - interactive minimal window manager app */

#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(_WIN32) && !defined(PATH_MAX)
#define PATH_MAX _MAX_PATH /* MSVC's name for it */
#endif

#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#endif

#ifdef WUSS_MACOS_BUNDLE
#include <SDL3/SDL_filesystem.h>
#endif

#ifdef WUSS_MACMENU
#include "macos/macmenu.h"
#endif

#ifdef FORTIFY
#include "fortify/fortify.h"
#endif

#include "base/debug.h"
#include "base/result.h"
#include "base/utils.h"
#include "framebuf/bitmap.h"
#include "framebuf/bmfont.h"
#include "framebuf/bmfontfamily.h"
#include "framebuf/colour.h"
#include "framebuf/palettes.h"
#include "framebuf/pixelfmt.h"
#include "framebuf/screen.h"
#include "geom/box.h"
#include "io/path.h"
#include "utils/alloc.h"
#include "wuss/icon.h"
#include "wuss/task.h"
#include "wuss/toolsprites.h"
#include "wuss/wuss.h"

#include "wuss/component/error.h"
#include "wuss/component/saveas.h"

#include "choices.h"
#include "frontend.h"
#include "options.h"
#include "pointer.h"
#include "script.h"
#include "tasks/tasks.h"
#include "theme.h"

#include "tasks/apps.h"
#include "tasks/appsfiler/appsfiler.h"
#include "tasks/taskmanager/taskmanager.h"
#include "tasks/common/taskapp.h"
#include "tasks/configuring/configuring.h"
#include "tasks/display/display.h"
#include "tasks/reading/reading.h"
#include "tasks/palette/palette.h" /* palette_load_hex for the startup *.hex */
#ifdef WUSS_ICONBAR
#include "tasks/filing/filing.h" /* filing_set_root for -root */
#endif

/* ----------------------------------------------------------------------- */

/* one iteration of the event/redraw loop; a struct because Emscripten drives
 * it as a callback (emscripten_set_main_loop_arg) rather than a plain while */
struct wuss_frame_ctx
{
  wuss_t          *wuss;
  wuss_frontend_t *frontend;
  bitmap_t        *bm;
  unsigned char   *pixels;
  int              rowbytes;
  int              scr_width;
  int              scr_height;
  colour_t        *palette;
  int              npalette;
};

static struct
{
  /* run_wuss's framebuffer bitmap and the screen_t wrapping it for wuss:
   * file-scope, like g_tasks, since run_wuss runs at most once per process
   * and app_set_mode (called from the Display task, well after run_wuss's
   * own locals have gone out of scope) needs to reallocate and re-derive
   * them. */
  bitmap_t bm;
  screen_t scr;

  /* file scope so app_set_mode (called from the Display task, long after
   * run_wuss's own locals are gone) can update pixels/rowbytes/scr_width/
   * scr_height on the very instance the main loop below is reading */
  struct wuss_frame_ctx frame_ctx;

  /* --script given: script_poll feeds input ahead of the frontend's own */
  bool         scripted;

  /* wuss_set_time's clock while scripted, in place of the frontend's */
  unsigned int script_ms;
}
g;

/* Redraw the whole screen one pixel at a time: each wuss_redraw_dirty call is
 * flushed before the next pixel is invalidated, so no two pixels are ever
 * coalesced into one redraw. A task whose drawing routine assumes it always
 * gets a multi-pixel/aligned clip (rather than trusting scr->clip) will
 * visibly misdraw here even though it looks fine under larger dirty regions. */
static void pixel_stress(wuss_t *wuss, int scr_width, int scr_height)
{
  int x, y;

  for (y = 0; y < scr_height; y++)
  {
    for (x = 0; x < scr_width; x++)
    {
      box_t px;

      px.x0 = x;     px.y0 = y;
      px.x1 = x + 1; px.y1 = y + 1;

      wuss_invalidate(wuss, &px);
      wuss_redraw_dirty(wuss);
    }
  }
}

/* ----------------------------------------------------------------------- */

#ifndef __EMSCRIPTEN__
/* Save the framebuffer as wuss-N.png in the current directory, N being the
 * first number not already taken. */
static void save_screenshot(void)
{
  char  name[32];
  FILE *f;
  int   n;

  for (n = 1; n < 10000; n++)
  {
    snprintf(name, sizeof(name), "wuss-%d.png", n);
    f = fopen(name, "rb");
    if (f == NULL)
      break;

    fclose(f);
  }

  if (script_save_png(&g.bm, name) != result_OK)
    logf_error("screenshot save failed: %s", name);
}
#endif

/* Next input for this frame: the script's until it ends its part of the
 * frame, then the frontend's. */
static bool frame_poll(struct wuss_frame_ctx *c,
                       bool                  *scripting,
                       wuss_input_t          *ev)
{
  if (*scripting && script_poll(c->wuss, c->bm, ev))
    return true;

  *scripting = false;
  return wuss_frontend_poll(c->frontend, ev);
}

/* the loop drops what its calls return, bar running out of memory */
static void frame_check(wuss_t *wuss, result_t rc)
{
  if (rc == result_OOM)
    wuss_oom(wuss);
}

static void wuss_frame(void *arg)
{
  struct wuss_frame_ctx *c = arg;
  bool                 scripting;
  wuss_input_t         ev;
  bool                 move_pending;
  point_t              move_pos;
  wuss_key_modifiers_t move_mods;
  point_t              hotspot;
  const bitmap_t      *cursor;
  bool                 garbage;
  bool                 stress;
  bool                 redraw_all;
  box_t                old_pointer;
  bool                 had_pointer;
  box_t                new_pointer;
  bool                 has_pointer;

  /* before anything below can draw: see pointer.h */
  had_pointer = pointer_undraw(c->bm, &old_pointer);

  /* a script runs on a synthetic 50Hz clock so its double-clicks (and their
   * absence across a "wait") don't depend on how fast frames go headless */
  if (g.scripted)
    g.script_ms += 20;
  wuss_set_time(c->wuss, g.scripted ? g.script_ms
                                    : wuss_frontend_ms(c->frontend));

  /* A move is only delivered once the pointer has stopped for a poll, or
   * another event needs it in place first. A frontend that samples the
   * pointer (RISC OS) reports a fresh move on every poll while it travels,
   * and handling each one -- a window drag blits and queues dirty slivers
   * per move -- keeps this loop spinning, so the dirty list overflows and
   * nothing is redrawn until the pointer stops. */
  move_pending = false;
  move_pos     = POINT(0, 0);
  move_mods    = wuss_KEY_MOD_NONE;

  scripting = g.scripted;
  while (frame_poll(c, &scripting, &ev))
  {
    if (ev.kind == wuss_INPUT_MOUSE_MOVE ||
        ev.kind == wuss_INPUT_MOUSE_DOWN ||
        ev.kind == wuss_INPUT_MOUSE_UP ||
        ev.kind == wuss_INPUT_WHEEL)
      ev.pos = pointer_clamp(c->wuss, ev.pos, g.scripted);

    if (ev.kind == wuss_INPUT_MOUSE_MOVE)
    {
      pointer_moved(ev.pos);
      move_pos     = ev.pos;
      move_mods    = ev.mods;
      move_pending = true;
      continue;
    }

    if (move_pending)
    {
      wuss_set_modifiers(c->wuss, move_mods);
      frame_check(c->wuss, wuss_mouse_move(c->wuss, move_pos, NULL));
      move_pending = false;
    }

    switch (ev.kind)
    {
    case wuss_INPUT_MOUSE_DOWN:
    case wuss_INPUT_MOUSE_UP:
    case wuss_INPUT_WHEEL:
      pointer_moved(ev.pos);
      break;
    case wuss_INPUT_MOUSE_LEAVE:
      pointer_left();
      break;
    default:
      break;
    }

    switch (ev.kind)
    {
    case wuss_INPUT_QUIT:
      /* a script has nobody to answer an objection, so it quits outright */
      if (scripting)
        g_tasks.flags |= tasks_FLAG_QUIT;
      else
        (void) tasks_shutdown();
      break;

    case wuss_INPUT_MOUSE_DOWN:
      wuss_set_modifiers(c->wuss, ev.mods);
      frame_check(c->wuss, wuss_mouse_click(c->wuss, ev.pos, ev.button,
                                            wuss_MOUSE_DOWN, NULL));
      break;

    case wuss_INPUT_MOUSE_UP:
      wuss_set_modifiers(c->wuss, ev.mods);
      frame_check(c->wuss, wuss_mouse_click(c->wuss, ev.pos, ev.button,
                                            wuss_MOUSE_UP, NULL));
      break;

    case wuss_INPUT_WHEEL:
      wuss_set_modifiers(c->wuss, ev.mods);
      frame_check(c->wuss, wuss_scroll(c->wuss, ev.pos, ev.wheel, NULL));
      break;

    case wuss_INPUT_KEY:
      {
        int          claimed;
        unsigned int gen;

        /* system chords, then the focused window, then the launcher menu's
         * shortcuts */
        if (tasks_system_key(ev.key, ev.mods))
          break;

#ifndef __EMSCRIPTEN__
        /* Ctrl-Shift-3: save the screen as wuss-N.png */
        if ((ev.mods & wuss_KEY_MOD_CTRL) && (ev.mods & wuss_KEY_MOD_SHIFT) &&
            (ev.key == '3' || ev.key == '#'))
        {
          save_screenshot();
          break;
        }
#endif

        /* paste reads the host clipboard; copy/cut publish to it */
        if ((ev.mods & wuss_KEY_MOD_CTRL) && (ev.key == 'v' || ev.key == 'V'))
          wuss_frontend_clipboard_pull(c->frontend, c->wuss);
        else if (ev.key == wuss_KEY_INSERT)
          wuss_frontend_clipboard_pull(c->frontend, c->wuss);

        gen = wuss_clipboard_generation(c->wuss);
        frame_check(c->wuss, wuss_key(c->wuss, ev.key, ev.mods, &claimed));
        if (wuss_clipboard_generation(c->wuss) != gen)
          wuss_frontend_clipboard_set(c->frontend, wuss_clipboard_get(c->wuss));

        if (!claimed)
          frame_check(c->wuss, tasks_launcher_key(ev.key, ev.mods));
      }
      break;

    case wuss_INPUT_KEY_UP:
      frame_check(c->wuss, wuss_key_up(c->wuss, ev.key, ev.mods));
      break;

    case wuss_INPUT_RESIZE:
      /* app_set_mode leaves the screen alone if it fails */
      frame_check(c->wuss, app_set_mode(ev.size, app_get_depth()));
      display_refresh(); /* a full screen zoom changes the resolution */
      break;

    default:
      break;
    }
  }

  if (move_pending)
  {
    wuss_set_modifiers(c->wuss, move_mods);
    frame_check(c->wuss, wuss_mouse_move(c->wuss, move_pos, NULL));
  }

  frame_check(c->wuss, wuss_idle(c->wuss));
  tasks_reap_apps();

  wuss_frontend_capture_mouse(c->frontend,
                              wuss_is_dragging(c->wuss) || wuss_is_capturing(c->wuss));
  cursor = pointer_image(false, &hotspot);
  wuss_frontend_set_cursor(c->frontend, wuss_get_pointer_shape(c->wuss),
                           cursor, hotspot);

  /* the launcher's Debug picks only set flags; act on them once per frame */
  garbage        = (g_tasks.flags & tasks_FLAG_DEBUG_GARBAGE) != 0;
  stress         = (g_tasks.flags & tasks_FLAG_DEBUG_PIXEL_STRESS) != 0;
  redraw_all     = (g_tasks.flags & tasks_FLAG_DEBUG_REDRAW_ALL) != 0;
  g_tasks.flags &= ~(tasks_FLAG_DEBUG_GARBAGE |
                     tasks_FLAG_DEBUG_PIXEL_STRESS |
                     tasks_FLAG_DEBUG_REDRAW_ALL);

  if (garbage)
  {
    /* corrupt the whole framebuffer and present it, then leave it alone --
     * wuss only repaints what it knows is dirty, so the junk stays put
     * until something else invalidates the screen */
    unsigned char *p;
    size_t         n;
    size_t         i;

    p = c->pixels;
    n = (size_t) c->rowbytes * c->scr_height;
    for (i = 0; i < n; i++)
      p[i] = (unsigned char) rand();

    (void) pointer_draw(c->bm, &new_pointer);
    wuss_frontend_present(c->frontend, c->bm, NULL);
  }
  else if (stress)
  {
    pixel_stress(c->wuss, c->scr_width, c->scr_height);
    (void) pointer_draw(c->bm, &new_pointer);
    wuss_frontend_present(c->frontend, c->bm, NULL);
  }
  else
  {
    box_t dirty, region, touched;
    int   ndirty, i, have_touched, have_any;

    ndirty = wuss_get_dirty_count(c->wuss);
    dirty  = (box_t) BOX_INIT;
    for (i = 0; i < ndirty; i++)
    {
      wuss_get_dirty(c->wuss, i, &region);
      box_union(&dirty, &region, &dirty);
    }

    /* Pixels a fast blit path (window move/resize, scroll) slid to a new
     * position without a repaint: wuss_redraw_dirty won't touch them, but
     * present() still has to re-upload them -- fold them into the same
     * bounding box before wuss_clear_touched drops them. */
    have_touched = wuss_get_touched_extent(c->wuss, &touched);
    have_any     = (ndirty > 0) || have_touched;
    if (have_touched)
      box_union(&dirty, &touched, &dirty);

    wuss_redraw_dirty(c->wuss);
    wuss_clear_touched(c->wuss);

    /* where the pointer was and now is need presenting too */
    has_pointer = pointer_draw(c->bm, &new_pointer);
    if (had_pointer)
      box_union(&dirty, &old_pointer, &dirty);
    if (has_pointer)
      box_union(&dirty, &new_pointer, &dirty);
    have_any = have_any || had_pointer || has_pointer;

    /* a Debug > Redraw earlier this frame repainted the whole pixel
     * buffer; any dirty/touched region collected afterwards (e.g. a mouse
     * move) is narrower than that and must not shrink the present rect
     * below full-screen, or the frontend only re-uploads the narrow rect
     * and leaves the rest of the previous frame's pixels on screen. */
    wuss_frontend_present(c->frontend, c->bm,
                          (have_any && !redraw_all) ? &dirty : NULL);
  }

#ifdef __EMSCRIPTEN__
  if (g_tasks.flags & tasks_FLAG_QUIT)
    emscripten_cancel_main_loop();
#endif
}

/* wuss_hourglass_fn_t: opaque is the frontend */
static void hourglass(int busy, void *opaque)
{
  wuss_frontend_set_busy(opaque, busy != 0);
  pointer_set_busy(busy != 0);
}

/* fonts[]/descs[] below are indexed by font slot: wuss_FONT_SLOT_REGULAR
 * (system font), wuss_FONT_SLOT_BOLD, wuss_FONT_SLOT_SYMBOL (menu tick /
 * submenu arrow), wuss_FONT_SLOT_ITALIC and wuss_FONT_SLOT_BOLD_ITALIC; kept
 * <= wuss_MAX_FONTS so wuss_create's own nfonts check is never reached with
 * arrays it can no longer fit in */
#define WUSS_MAIN_NFONTS (wuss_FONT_SLOT_BOLD_ITALIC + 1)
#if WUSS_MAIN_NFONTS > wuss_MAX_FONTS
#error WUSS_MAIN_NFONTS exceeds wuss_MAX_FONTS
#endif

/* a wuss_saveas_drop_shape_fn_t: Filing saves into its directory, the Pinboard
 * takes no saves and the apps answer for their own windows and icons */
static wuss_pointer_shape_t save_drop_shape(const wuss_window_t       *window,
                                            const wuss_iconbar_icon_t *icon,
                                            filetype_t                 type)
{
#ifdef WUSS_ICONBAR
  if (filing_takes_drop(window))
    return wuss_POINTER_SHAPE_COPY;
  if (icon != NULL)
    return taskapp_save_icon_shape(icon, type);
#else
  NOT_USED(icon);
#endif
  if (pinboard_is_window(window))
    return wuss_POINTER_SHAPE_NO_ENTRY;

  return taskapp_save_shape(window, type);
}

/* click windows to bring to front, drag titlebars to move; the redraw-all
 * input redraws the whole screen, the pixel-stress input does it one pixel at
 * a time to catch tasks that misbehave under a 1x1 clip; the palette task's
 * picker menu swaps the system palette live (wuss_set_palette; the physical
 * palette stays); the quit input or closing the
 * window exits. font_style names the system font's face in theme's font
 * family, or is NULL for its regular face. */
static result_t run_wuss(const char    *resources,
                         const theme_t *theme,
                         const char    *font_style,
                         int            depth,
                         int            scale,
                         bool           fullscreen,
                         int            scr_width,
                         int            scr_height,
                         const char    *tasks)
{
  static const char symbols_name[] = "Symbols Regular";

  result_t            rc;
  const char         *palette_name;
  const char         *font_family;
  bmfontfamily_t     *family;
  const bmfontface_t *regular;
  const bmfontface_t *bold;
  const bmfontface_t *italic;
  const bmfontface_t *bold_italic;
  const char         *filename;
  char                font_path[512];
  char                names_buf[WUSS_MAIN_NFONTS][128];
  const char         *names[WUSS_MAIN_NFONTS];
  bmfont_t           *fonts[WUSS_MAIN_NFONTS];
  int                 nfonts;
  int                 i;
  void               *pixels;
  int                 rowbytes;
  pixelfmt_t          fmt;
  colour_t            palette[wuss_SYSTEM_PALETTE_LENGTH]; /* fixed-size UI */
  colour_t            scr_palette[256]; /* palette[] padded out to whatever
                                         * count the chosen depth's bitmap
                                         * needs (p8 reads all 256) */
  wuss_t          *wuss;
  wuss_frontend_t *frontend;
  int              scr_nentries;
  bitmap_t        *tile;
  wuss_config_t    live;

  palette_name = theme->palette;
  font_family  = theme->font;

  /* everything the Failure path frees, so an early goto frees nothing */
  nfonts    = 0;
  family    = NULL;
  frontend  = NULL;
  wuss      = NULL;
  tile      = NULL;

  {
    /* palette_name names a *.hex file under resources/wuss-tasks/palettes,
     * extension stripped, e.g. "RISC-OS"; chrome is keyed by it (see
     * theme_fill_config) */
    rc = palette_load_hex(resources, palette_name, palette);
    if (rc != result_OK)
    {
      logf_error("wuss: palette_load_hex(\"%s\") failed, rc=0x%X (%s)",
                palette_name, rc, wuss_result_string(rc));
      goto Failure;
    }
  }

  logf_info("wuss: resources root = \"%s\"", resources);

  {
    /* the regular, bold, italic and bold italic slots come from the
     * font_family family (-f); bold is the next heavier face than regular,
     * italic the italic of regular's weight (regular itself if there is
     * none), bold italic the italic of bold's weight (italic if none) */
    rc = bmfontfamily_scan(NULL,
                           pathf("%s/resources/bmfonts/%s", resources,
                                 font_family),
                           &family);
    if (rc != result_OK)
    {
      logf_error("wuss: bmfontfamily_scan(\"%s/resources/bmfonts/%s\") failed, "
                 "rc=0x%X (%s)",
                 resources, font_family, rc, wuss_result_string(rc));
      goto Failure;
    }
    regular = NULL;
    if (font_style != NULL)
      for (i = 0; i < bmfontfamily_count(family); i++)
        if (strcmp(bmfontfamily_face(family, i)->style, font_style) == 0)
          regular = bmfontfamily_face(family, i);
    if (regular == NULL)
      regular = bmfontfamily_find(family, bmfontfamily_WEIGHT_REGULAR,
                                  bmfontfamily_SLANT_UPRIGHT);
    if (regular == NULL)
    {
      logf_error("wuss: font family \"%s\" has no regular upright face",
                 font_family);
      rc = result_NOT_FOUND;
      goto Failure;
    }
    /* every slot takes regular's size: a family with size folders gives the
     * smallest unless font_family names one, e.g. "DPT-Digits/20" */
    bold   = bmfontfamily_heavier(family, regular);
    italic = bmfontfamily_find_sized(family, regular->size, regular->weight,
                                     bmfontfamily_SLANT_ITALIC);
    if (italic == NULL)
      italic = regular;
    bold_italic = bmfontfamily_find_sized(family, bold->size, bold->weight,
                                          bmfontfamily_SLANT_ITALIC);
    if (bold_italic == NULL)
      bold_italic = italic;

    bmfontfamily_face_label(font_family, regular,
                            names_buf[wuss_FONT_SLOT_REGULAR],
                            sizeof(names_buf[wuss_FONT_SLOT_REGULAR]));
    bmfontfamily_face_label(font_family, bold,
                            names_buf[wuss_FONT_SLOT_BOLD],
                            sizeof(names_buf[wuss_FONT_SLOT_BOLD]));
    bmfontfamily_face_label(font_family, italic,
                            names_buf[wuss_FONT_SLOT_ITALIC],
                            sizeof(names_buf[wuss_FONT_SLOT_ITALIC]));
    bmfontfamily_face_label(font_family, bold_italic,
                            names_buf[wuss_FONT_SLOT_BOLD_ITALIC],
                            sizeof(names_buf[wuss_FONT_SLOT_BOLD_ITALIC]));
    names[wuss_FONT_SLOT_REGULAR]     = names_buf[wuss_FONT_SLOT_REGULAR];
    names[wuss_FONT_SLOT_BOLD]        = names_buf[wuss_FONT_SLOT_BOLD];
    names[wuss_FONT_SLOT_SYMBOL]      = symbols_name;
    names[wuss_FONT_SLOT_ITALIC]      = names_buf[wuss_FONT_SLOT_ITALIC];
    names[wuss_FONT_SLOT_BOLD_ITALIC] =
      names_buf[wuss_FONT_SLOT_BOLD_ITALIC];

    nfonts = 0;
    for (i = 0; i < WUSS_MAIN_NFONTS; i++)
    {
      if (i == wuss_FONT_SLOT_REGULAR)
      {
        filename = regular->path;
      }
      else if (i == wuss_FONT_SLOT_BOLD)
      {
        filename = bold->path;
      }
      else if (i == wuss_FONT_SLOT_ITALIC)
      {
        filename = italic->path;
      }
      else if (i == wuss_FONT_SLOT_BOLD_ITALIC)
      {
        filename = bold_italic->path;
      }
      else
      {
        rc = bmfontfamily_label_path(pathf("%s/resources/bmfonts", resources),
                                     names[i], font_path, sizeof(font_path));
        if (rc != result_OK)
          goto Failure;
        filename = font_path;
      }
      logf_info("wuss: loading font \"%s\"", filename);
      rc = bmfont_create(NULL, filename, &fonts[i]);
      if (rc != result_OK)
      {
        logf_error("wuss: bmfont_create(\"%s\") failed, rc=0x%X (%s)", filename,
                   rc, wuss_result_string(rc));
        goto Failure;
      }
      nfonts++;
    }
  }

  /* grey is an 8bpp screen with a grey ramp, as app_set_mode makes it */
  if (depth == app_DEPTH_GREY256)
    g_tasks.flags |= tasks_FLAG_GREY;
  else
    g_tasks.flags &= ~tasks_FLAG_GREY;
  /* the screen's own slot, for the Task Manager; 0 if none is free */
  g_tasks.screen_owner = alloc_counting_claim_owner();
  alloc_counting_set_owner(g_tasks.screen_owner);
  rc = wuss_frontend_open(scr_width, scr_height, palette, NELEMS(palette),
                          (g_tasks.flags & tasks_FLAG_GREY) ? 8 : depth,
                          scale, fullscreen,
                          &pixels, &rowbytes, &fmt, &frontend);
  alloc_counting_set_owner(0);
  logf_info("wuss: wuss_frontend_open -> rc=0x%X (%s)", rc, wuss_result_string(rc));
  if (rc != result_OK)
    goto Failure;

#if defined(WUSS_MACMENU) && defined(WUSS_ICONBAR)
  /* "Open root" reveals the Filer root, and Filing needs the icon bar */
  macmenu_install(filing_root);
#endif

  /* bitmap_set_palette reads every entry a paletted format's bitmap_init
   * needs (up to 256 for p8); pad scr_palette with palette's 16 UI colours,
   * then the web-safe 216 (so a p8 screen has real range beyond the UI
   * colours for nearest-match), then black for what's left. Also done on
   * a live palette change; see task_handle_event. 1/2bpp get a grey ramp
   * instead. Unpaletted formats ignore it, so fill the lot. */
  scr_nentries = pixelfmt_paletted_nentries(fmt);
  if (scr_nentries <= 0)
    scr_nentries = NELEMS(scr_palette);
  tasks_build_screen_palette(scr_palette, scr_nentries,
                             palette, NELEMS(palette));
  wuss_frontend_set_palette(frontend, scr_palette, scr_nentries);

  alloc_counting_set_owner(g_tasks.screen_owner);
  rc = bitmap_init(NULL, &g.bm, SIZE2D(scr_width, scr_height), fmt, rowbytes,
                   scr_palette, pixels);
  alloc_counting_set_owner(0);
  logf_info("wuss: bitmap_init -> rc=0x%X (%s)", rc, wuss_result_string(rc));
  if (rc != result_OK)
    goto Failure;

  bitmap_clear(&g.bm, palette[palette_PICO8_WHITE]);

  screen_for_bitmap(&g.scr, &g.bm);

  {
    wuss_config_t    config;
    wuss_font_desc_t descs[WUSS_MAIN_NFONTS]; /* slot classes/names for the
                                * picker menus -- Symbols is chrome-only,
                                * never a text font choice */

    theme_fill_config(theme, &config);
    tile                    = theme_load_tile(resources, theme);
    config.body.window_tile = tile;

    /* the user's choices, over the theme's */
    config.mouse.double_click_ms   = g_choices.double_click_ms;
    config.mouse.double_click_px   = g_choices.double_click_px;
    config.mouse.drag_threshold_px = g_choices.drag_threshold_px;
    config.mouse.outline_drags     =
      (g_choices.flags & choices_FLAG_SOLID_DRAGS) == 0;
    config.mouse.no_window_snap    =
      (g_choices.flags & choices_FLAG_SNAP_EDGES) == 0;
    config.mouse.no_safe_area_snap =
      (g_choices.flags & choices_FLAG_SNAP_SAFE_AREA) == 0;
    if (g_choices.backdrop_fg >= 0)
      config.backdrop.fill =
        wuss_BACKDROP_PATTERN(g_choices.backdrop_fg,
                              g_choices.backdrop_pattern,
                              g_choices.backdrop_bg).fill;

    for (i = 0; i < nfonts; i++)
    {
      descs[i].font       = fonts[i];
      descs[i].font_class = (i == wuss_FONT_SLOT_SYMBOL)
                          ? wuss_FONT_CLASS_SYSTEM
                          : wuss_FONT_CLASS_NONE;
      descs[i].name       = names[i];
    }

    rc = wuss_create(&g.scr, descs, nfonts, palette, NELEMS(palette), &config,
                     NULL, resources, &wuss);
    logf_info("wuss: wuss_create -> rc=0x%X (%s)", rc, wuss_result_string(rc));
    if (rc != result_OK)
      goto Failure;

    wuss_saveas_set_drop_shape_fn(wuss, save_drop_shape);

    /* swap in the theme's icon set before anything borrows from the pool
     * wuss_create loaded; task pools loaded later take it up too */
    if (theme->icons[0] != '\0')
    {
      rc = wuss_set_icon_set(wuss, theme->icons);
      if (rc != result_OK)
        goto Failure;
    }
    if (theme->toolsprites[0] != '\0')
    {
      rc = wuss_set_toolsprites(wuss, pathf("%s/resources/%s", resources,
                                            theme->toolsprites));
      if (rc != result_OK)
        logf_error("wuss: toolsprites '%s' unavailable -- flat furniture",
                   theme->toolsprites);
    }
    theme_set_current(theme->name);

    /* the desktop logo and the pointer arrow live in the icon pool, which
     * wuss_create has just loaded */
    config.backdrop.image = wuss_iconpool_bitmap(wuss,
                              wuss_iconpool_lookup(wuss, "wuss"));
    if (config.backdrop.image == NULL)
      logf_error("%s",
                 "wuss: icon 'wuss' unavailable -- backdrop drawn without it");
    else
      (void) wuss_set_backdrop(wuss, &config.backdrop);

    pointer_load(wuss);

    /* built now, while there is memory, so it can show when there is not */
    rc = wuss_error_reserve(wuss);
    if (rc != result_OK)
      goto Failure;  }

  g_tasks.wuss           = wuss;
  g_tasks.frontend       = frontend;
  g_tasks.bm             = &g.bm;

  wuss_set_hourglass_handler(wuss, hourglass, frontend);

  /* --crt: the frontend opens plain; switch over now so the Display
   * window's option agrees */
  if (g_tasks.flags & tasks_FLAG_CRT)
    tasks_set_crt(true);

  /* --pointer likewise */
  if (g_tasks.flags & tasks_FLAG_POINTER)
    tasks_set_pointer(true);

  {
    wuss_task_desc_t desc;

    desc.handle    = task_handle_event;
    desc.task_data = NULL;
    desc.name      = "Menu";
    rc = wuss_task_create(wuss, &desc, &g_tasks.menu_task);
    logf_info("wuss: wuss_task_create(menu) -> rc=0x%X (%s)", rc,
              wuss_result_string(rc));
    if (rc != result_OK)
      goto Failure;
  }

  g_tasks.flags &= ~tasks_FLAG_QUIT;

  /* the Pinboard owns the backdrop window, so it starts before anything
   * else can open; a second spawn from the -tasks list does nothing. Jottings
   * follows so it sees a DataOpen for a note before Reading does. */
  tasks_spawn("Pinboard,Jottings");

#ifdef WUSS_ICONBAR
  /* Filing's icon goes on the bar ahead of AppsFiler's; installing it is
   * idempotent so the -tasks list below does not add a second */
  tasks_spawn("Filing");

  rc = appsfiler_create(wuss);
  if (rc != result_OK)
    logf_error("wuss: appsfiler_create -> rc=0x%X (%s)", rc,
               wuss_result_string(rc));

  rc = taskmanager_create(wuss);
  if (rc != result_OK)
    logf_error("wuss: taskmanager_create -> rc=0x%X (%s)", rc,
               wuss_result_string(rc));

  /* always present, like the Task Manager; idempotent as above */
  tasks_spawn("Display,Palette");
#endif

  tasks_spawn(tasks);

#ifdef __EMSCRIPTEN__
  (void) configuring_open(wuss);
  (void) display_open(wuss);
  /* show the About text on load */
  (void) reading_open_file(wuss, pathf("%s/resources/text/About_Wuss.md",
                                       wuss_get_resources(wuss)));
#endif

  /* creating a task charges what follows to it: stop charging the last */
  alloc_counting_set_owner(0);

  wuss_redraw(wuss);
  wuss_frontend_present(frontend, &g.bm, NULL);

  g.frame_ctx.wuss       = wuss;
  g.frame_ctx.frontend   = frontend;
  g.frame_ctx.bm         = &g.bm;
  g.frame_ctx.pixels     = pixels;
  g.frame_ctx.rowbytes   = rowbytes;
  g.frame_ctx.scr_width  = scr_width;
  g.frame_ctx.scr_height = scr_height;
  g.frame_ctx.palette    = palette;
  g.frame_ctx.npalette   = NELEMS(palette);

#ifdef __EMSCRIPTEN__
  /* the browser owns the loop; simulate_infinite_loop=1 means this call
   * never returns -- fine, the page dies on navigation. fps=0 asks for
   * requestAnimationFrame pacing. */
  emscripten_set_main_loop_arg(wuss_frame, &g.frame_ctx, 0, 1);
#else
  while ((g_tasks.flags & tasks_FLAG_QUIT) == 0)
    wuss_frame(&g.frame_ctx);
#endif

  rc = result_OK;

  /* Shared by the normal exit and every early failure: each resource is
   * either NULL/unset (see above) or live. */
Failure:

  if (rc != result_OK)
    printf("run_wuss: failed (rc=0x%X: %s)\n", rc, wuss_result_string(rc));

  /* ponytail: wuss_destroy() force-closes every still-open window and frees
   * every registered task node, but not the per-instance task_data block a
   * spawn_* calloc'd, so any task window left open at quit leaks that block.
   * Harmless at process exit. */
  /* a theme change in Configuring may have swapped the tile */
  if (wuss != NULL)
  {
    wuss_get_config(wuss, &live);
    tile = (bitmap_t *) live.body.window_tile;
  }

  wuss_destroy(wuss); /* also sweeps g.menu_task and closes any open chain,
                       * including the shared proginfo singleton's window */

  pointer_free();
  bitmap_destroy(NULL, tile);

  for (i = 0; i < nfonts; i++)
    bmfont_destroy(fonts[i]);
  bmfontfamily_destroy(family);

  wuss_frontend_close(frontend);

  return (rc == result_OK) ? result_TEST_PASSED : result_TEST_FAILED;
}

/* ----------------------------------------------------------------------- */

/* Give the framebuffer bitmap 'palette', charging the copy to the screen. */
static void set_screen_palette(const colour_t *palette)
{
  int owner;

  owner = alloc_counting_set_owner(g_tasks.screen_owner);
  bitmap_set_palette(NULL, &g.bm, palette);
  alloc_counting_set_owner(owner);
}

/* Rebuild a paletted screen's own palette from the desktop palette and push
 * it to any physical palette. The caller then calls wuss_resize. */
static void rebuild_screen_palette(void)
{
  const colour_t *palette;
  int             npalette;
  colour_t        scr_palette[256];
  int             scr_nentries;

  palette      = wuss_get_palette(g_tasks.wuss, &npalette);
  scr_nentries = pixelfmt_paletted_nentries(g.bm.format);
  if (scr_nentries <= 0)
    return;

  tasks_build_screen_palette(scr_palette, scr_nentries, palette, npalette);
  set_screen_palette(scr_palette);
  wuss_frontend_set_palette(g_tasks.frontend, scr_palette, scr_nentries);
}

static result_t app_set_mode_unowned(size2d_t size, int depth)
{
  result_t   rc;
  void      *pixels;
  int        rowbytes;
  pixelfmt_t fmt;

  alloc_counting_set_owner(g_tasks.screen_owner);
  rc = wuss_frontend_resize(g_tasks.frontend, size.w, size.h,
                            (depth == app_DEPTH_GREY256) ? 8 : depth,
                            &pixels, &rowbytes, &fmt);
  alloc_counting_set_owner(0);
  if (rc != result_OK)
    return rc;

  if (depth == app_DEPTH_GREY256)
    g_tasks.flags |= tasks_FLAG_GREY;
  else
    g_tasks.flags &= ~tasks_FLAG_GREY;

  /* drop the old palette buffer: it's sized for the old format, and
   * bitmap_init would otherwise copy out of it (overrunning if the new
   * format has more entries) and leak it. Rebuilt below. */
  set_screen_palette(NULL);
  alloc_counting_set_owner(g_tasks.screen_owner);
  rc = bitmap_init(NULL, &g.bm, size, fmt, rowbytes, NULL, pixels);
  alloc_counting_set_owner(0);
  if (rc != result_OK)
    return rc;

  rebuild_screen_palette();

  screen_for_bitmap(&g.scr, &g.bm);

  rc = wuss_resize(g_tasks.wuss, &g.scr);
  if (rc != result_OK)
    return rc;

  g.frame_ctx.pixels     = pixels;
  g.frame_ctx.rowbytes   = rowbytes;
  g.frame_ctx.scr_width  = size.w;
  g.frame_ctx.scr_height = size.h;

  return result_OK;
}

result_t app_set_mode(size2d_t size, int depth)
{
  result_t rc;
  int      owner;

  /* the screen belongs to no task: the task whose handler changes the mode
   * would otherwise keep the new buffers on its figure. The buffers are
   * charged to the screen's slot, wuss's own to slot 0, and a task's
   * RELAYOUT to that task, as delivery sets its owner. */
  owner = alloc_counting_set_owner(0);
  rc    = app_set_mode_unowned(size, depth);
  alloc_counting_set_owner(owner);

  return rc;
}

result_t tasks_set_screen_palette(const colour_t *palette, int npalette)
{
  set_screen_palette(palette);
  wuss_frontend_set_palette(g_tasks.frontend, palette, npalette);

  /* same screen, new physical palette: wuss_resize rematches the fills and
   * icons to it and invalidates the whole screen */
  return wuss_resize(g_tasks.wuss, &g.scr);
}

result_t tasks_reset_screen_palette(void)
{
  rebuild_screen_palette();

  return wuss_resize(g_tasks.wuss, &g.scr);
}

int app_get_depth(void)
{
  switch (g.bm.format)
  {
  case pixelfmt_rgbx5551: return 15;
  case pixelfmt_rgb565:   return 16;
  case pixelfmt_p8:       return (g_tasks.flags & tasks_FLAG_GREY) ?
                                 app_DEPTH_GREY256 : 8;
  default:                return 1 << pixelfmt_log2bpp(g.bm.format);
  }
}

/* ----------------------------------------------------------------------- */

int main(int argc, char *argv[])
{
  /* pathf splices the root and each branch with the platform separator, so
   * the "here" root differs: "." on Unix, but on RISC OS the
   * currently-selected directory is "@" ("." there would give "..resources"). */
#ifdef __riscos
  const char *default_resources = "@";
#else
  const char *default_resources = ".";
#endif
  result_t       rc;
#ifdef WUSS_MACOS_BUNDLE
  const char *base;
  size_t      len;
  static char bundle_resources[1024];
#endif
  const char    *choice_theme;
  wuss_options_t opts;
#ifndef __riscos
  static char    full_resources[PATH_MAX];
#endif
  theme_t     theme;
  const char *font_style;
  char        font_family[64];

#ifdef WUSS_MACOS_BUNDLE
  /* In Wuss.app the root is Contents/Resources, not the current directory
   * (Finder starts apps in "/"). SDL gives it with a trailing '/'. */
  base = SDL_GetBasePath();
  if (base != NULL)
  {
    len = strlen(base);
    if (len > 1 && base[len - 1] == '/')
      len--;
    if (len < sizeof(bundle_resources))
    {
      memcpy(bundle_resources, base, len);
      bundle_resources[len] = '\0';
      default_resources = bundle_resources;
    }
  }
#endif

  /* a script must run the same for everyone, so it ignores the choices
   * file and never writes it */
  choices_load(!options_scripted(argc, argv));

  /* the defaults, then the choices, then the command line */
  opts.resources    = default_resources;
  choice_theme      = (g_choices.theme[0] != '\0') ? g_choices.theme
                                                    : "Default";
  opts.theme        = choice_theme;
  opts.palette_name = NULL; /* NULL: the theme's */
  opts.font_family  = NULL;
  opts.depth        = g_choices.depth;
  opts.scale        = g_choices.scale; /* 0 = let the frontend pick its
                                        * default */
  opts.fullscreen   = (g_choices.flags & choices_FLAG_FULLSCREEN) != 0;
  opts.res_width    = g_choices.res_width;
  opts.res_height   = g_choices.res_height;

  g_tasks.flags &= ~(tasks_FLAG_SWAP_MOUSE_BUTTONS |
                     tasks_FLAG_REVERSE_SCROLL |
                     tasks_FLAG_CRT |
                     tasks_FLAG_POINTER);
  if (g_choices.flags & choices_FLAG_SWAP_BUTTONS)
    g_tasks.flags |= tasks_FLAG_SWAP_MOUSE_BUTTONS;
  if (g_choices.flags & choices_FLAG_REVERSE_SCROLL)
    g_tasks.flags |= tasks_FLAG_REVERSE_SCROLL;
  if (g_choices.flags & choices_FLAG_CRT)
    g_tasks.flags |= tasks_FLAG_CRT;
  if (g_choices.flags & choices_FLAG_POINTER)
    g_tasks.flags |= tasks_FLAG_POINTER;
  g_tasks.pointer_size = g_choices.pointer_size;
#ifdef __EMSCRIPTEN__
  opts.tasks        = "Filing,Configuring,Display,Reading"; /* browser has no command line */
#else
  opts.tasks        = "Filing,Display";
#endif
  opts.root       = NULL; /* NULL: leave filing_set_root's own default */
  opts.script       = NULL;

  if (!options_parse(argc, argv, &opts))
    return EXIT_FAILURE;

#ifndef __riscos
  /* a full root, so a document opened from under it (a face from the font
   * menu) has a full path, which Save As saves back to on RETURN */
#ifdef _WIN32
  if (_fullpath(full_resources, opts.resources, sizeof(full_resources)))
#else
  if (realpath(opts.resources, full_resources))
#endif
    opts.resources = full_resources;
#endif

#ifdef WUSS_ICONBAR
  filing_set_root(opts.root);
  filing_set_run_fn(tasks_run_type);
  filing_set_open_with_fns(tasks_editors, tasks_open_with);
  filing_set_drop_shape_fn(taskapp_drop_shape);
#endif

  if (opts.script != NULL)
  {
    if (script_open(opts.script) != result_OK)
      return EXIT_FAILURE;
    g.scripted = true;
  }

  /* a chosen theme that has gone falls back to the default */
  rc = theme_load(opts.resources, opts.theme, &theme);
  if (rc != result_OK && opts.theme == choice_theme)
  {
    logf_warning("wuss: chosen theme \"%s\" missing", opts.theme);
    rc = theme_load(opts.resources, "Default", &theme);
  }
  if (rc != result_OK)
  {
    fprintf(stderr, "wuss: no theme \"%s\" (%s)\n", opts.theme,
            wuss_result_string(rc));
    return EXIT_FAILURE;
  }

  /* the chosen palette and font belong with the chosen theme, so a
   * --theme drops them; -p and -f override them */
  font_style = NULL;
  if (opts.theme == choice_theme)
  {
    if (g_choices.palette[0] != '\0' &&
        path_exists(pathf("%s/resources/wuss-tasks/palettes/%s.hex",
                          opts.resources, g_choices.palette)))
      snprintf(theme.palette, sizeof(theme.palette), "%s",
               g_choices.palette);
    if (g_choices.font[0] != '\0' &&
        bmfontfamily_split_label(g_choices.font, font_family,
                                 sizeof(font_family), &font_style) ==
        result_OK &&
        path_is_dir(pathf("%s/resources/bmfonts/%s", opts.resources,
                          font_family)))
      snprintf(theme.font, sizeof(theme.font), "%s", font_family);
    else
      font_style = NULL;
  }
  if (opts.palette_name != NULL)
    snprintf(theme.palette, sizeof(theme.palette), "%s", opts.palette_name);
  if (opts.font_family != NULL)
  {
    snprintf(theme.font, sizeof(theme.font), "%s", opts.font_family);
    font_style = NULL;
  }

  rc = run_wuss(opts.resources, &theme, font_style, opts.depth, opts.scale,
                opts.fullscreen, opts.res_width, opts.res_height, opts.tasks);

  if (g.scripted && script_close() != result_OK)
    rc = result_TEST_FAILED;

  return rc == result_TEST_PASSED ? EXIT_SUCCESS : EXIT_FAILURE;
}
