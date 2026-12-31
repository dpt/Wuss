/* wuss/core/types.h -- wuss - data model: constants, flags and the core structs */

#ifndef WUSS_CORE_TYPES_H
#define WUSS_CORE_TYPES_H

#include <stdbool.h>
#include <stddef.h>
#include <string.h>

#include "base/debug.h"
#include "base/utils.h"
#include "datastruct/list.h"
#include "geom/box.h"
#include "geom/packer.h"
#include "geom/point.h"
#include "geom/size.h"
#include "framebuf/screen.h"
#include "framebuf/bmfont.h"
#include "framebuf/bmfontcache.h"
#include "io/filetype.h"
#include "utils/barith.h"

#include "wuss/wuss.h"
#include "wuss/window.h"
#include "wuss/task.h"
#include "wuss/message.h"

#include "../font/font.h"


#ifdef WUSS_FURNITURE
#include "wuss/toolsprites.h"
#include "../furniture.h"
#endif
#ifdef WUSS_ICONBAR
#include "../iconbar.h"
#endif
#ifdef WUSS_ICONS
#include "../icon.h"
#endif
#include "../menu.h"
#include "../component.h"


#define WUSS_TITLE_MAX               255
#define WUSS_DEFAULT_TITLEBAR_HEIGHT 20

#define WUSS_DEFAULT_DOUBLE_CLICK_MS  400
#define WUSS_DEFAULT_DOUBLE_CLICK_PX  4
#define WUSS_DEFAULT_DRAG_THRESHOLD_PX 4

#define WUSS_DRAG_ANTS_ON  4 /* marching-ants dash pattern for a core drag box */
#define WUSS_DRAG_ANTS_OFF 4

/* how far right of and below a dragged bitmap its shadow falls */
#define WUSS_DRAG_SHADOW_OFFSET 4

/* wuss_AUTOSCROLL_PAUSE_DEFAULT, and the most an autoscroll moves per frame
 * on each axis */
#define WUSS_AUTOSCROLL_PAUSE_MS 500
#define WUSS_AUTOSCROLL_MAX      32

#define WUSS_MAX_DIRTY 16 /* dirty regions tracked before the pair whose union adds least area is merged */

/* ponytail: fixed cap; if hit, remaining pieces are carried through
 * unclipped against further occluders rather than growing storage -- safe,
 * just some avoidable redraw work, never wrong */
#define WUSS_MAX_INVALIDATE_PIECES 32

#define WUSS_STACK_COUNT 3 /* wuss_stack_t values; indexes wuss_t::z_order */

#define WUSS_MESSAGE_DRAIN_CAP 256 /* deliveries in one drain before the
                                    * remainder is deferred to the next entry
                                    * point; see wuss__message_drain */

#define WUSS_PLACE_GUTTER 6 /* px left between windows auto-placed by wuss_window_create_at */

/* System font height assumed when no font is loaded */
#define WUSS_FALLBACK_FONT_HEIGHT 10

/* The icon bar's height is a WUSS_ICONBAR_ICON high icon, WUSS_ICONBAR_TEXT_PAD
 * of clear space, a label of the system font, WUSS_ICONBAR_ABOVE above them
 * and WUSS_ICONBAR_BELOW below them, as RISC OS lays out its icon bar. See
 * wuss__iconbar_height */
#define WUSS_ICONBAR_ICON     34
#define WUSS_ICONBAR_TEXT_PAD 2
#define WUSS_ICONBAR_ABOVE    8
#define WUSS_ICONBAR_BELOW    4

/* The safe area wuss_window_create_at places windows in: the screen inset by
 * WUSS_SAFE_INSET, and at the bottom by WUSS_SAFE_INSET_BOTTOM(wuss), which
 * reaches WUSS_SAFE_INSET_OVERLAP down into the icon bar. Icon bar menus open
 * with their bottom edge on the bottom inset, so every icon's menu sits at
 * the same height */
#define WUSS_SAFE_INSET         8
#define WUSS_SAFE_INSET_OVERLAP 20
#define WUSS_SAFE_INSET_BOTTOM(wuss) \
  (wuss__iconbar_height(wuss) - WUSS_SAFE_INSET_OVERLAP)

#define WUSS_BUTTON_INSET 3  /* shared by close/back/toggle/resize furniture buttons and scrollbar breadth */

#define WUSS_BUTTON_CLICK (wuss_BUTTON_SELECT | wuss_BUTTON_ADJUST) /* either click button; excludes MENU */

/* glyphs of the wuss_FONT_SLOT_SYMBOL font */
#ifndef WUSS_GLYPH_TICK
#define WUSS_GLYPH_TICK    0x2713ul /* CHECK MARK */
#endif
#ifndef WUSS_GLYPH_SUBMENU
#define WUSS_GLYPH_SUBMENU 0x25B6ul /* BLACK RIGHT-POINTING TRIANGLE */
#endif

#ifdef WUSS_ICONS
#define WUSS_FRAME_CAPTION_TOP   4  /* y shift to make frame neatly meet caption, when there is no font */
#define WUSS_FRAME_CAPTION_INSET 8  /* x offset of a wuss_ICON_TYPE_FRAME caption from the frame's left edge */

#define WUSS_SLIDER_BEVEL 2 /* width of a wuss_ICON_TYPE_SLIDER's bevel edge, around its surround */
#define WUSS_SLIDER_GAP   4 /* fixed inset on all four sides of a wuss_ICON_TYPE_SLIDER's surround, between it and the inner (clickable) rect */
#define WUSS_SLIDER_DETENT_PX 1 /* how close to a detent's groove position, either side, the pointer must be to snap to it */

#endif
#define WUSS_MIN_CONTENT  20 /* resize-drag floor: content can never be squeezed smaller than this */
#define WUSS_MIN_WELL     5  /* resize-drag floor: a scrollbar's well can never be squeezed shorter than this */
#define WUSS_SCROLL_INSET 2  /* sausage cross-axis margin from its well's edges, purely cosmetic */
#define WUSS_DIVIDER_PX   1  /* interior rule between the content area and the furniture on its right/bottom */

/* Internal per-window state, distinct from the public wuss_window_flags_t
 * appearance flags a caller sets at creation -- room to grow without
 * widening struct wuss_window by an int per flag. */
typedef enum wuss_window_state
{
  wuss_WINDOW_STATE_NONE    = 0,
  wuss_WINDOW_STATE_TOGGLED = 1 << 0, /* currently at TOGGLE_SIZE's "full" size */
  wuss_WINDOW_STATE_TASK_HIDDEN = 1 << 1, /* hidden by wuss_task_set_hidden */
  wuss_WINDOW_STATE_PARENT_HIDDEN = 1 << 2, /* toolbar hidden along with its parent */
  wuss_WINDOW_STATE_PANE = 1 << 3, /* toolbar attached inside its parent; see wuss_window_attach_pane */
  wuss_WINDOW_STATE_KEEPS_MENU = 1 << 4 /* a press on it leaves an open menu chain open: error reports */
}
wuss_window_state_t;

/* Internal wuss::input.flags bits, copied from wuss_config_t::mouse. */
enum
{
  wuss_INPUT__OUTLINE_DRAGS     = 1u << 0,
  wuss_INPUT__NO_WINDOW_SNAP    = 1u << 1,
  wuss_INPUT__NO_SAFE_AREA_SNAP = 1u << 2
};

/* Internal wuss_task::flags bits. */
enum
{
  wuss_TASK__AUTOCLOSE = 1u << 0, /* self-destruct once the last window closes */
  wuss_TASK__REAPING   = 1u << 1, /* teardown in progress; suppress autoclose */
  wuss_TASK__OWNER     = 1u << 2, /* claimed its alloc_owner slot */
  wuss_TASK__QUIT      = 1u << 3  /* sent QUIT; gets no more events */
};

#ifdef WUSS_ICONS
/* One pool entry: a plain PNG (a 1x1 grid) or a sprite sheet split into
 * cols x rows frames, held row-major at wuss_iconpool::bitmaps[first...]. atom
 * is the entry's name in wuss_iconpool::names (atom values are not array
 * indices, so the position is tracked explicitly). */
struct wuss_iconpool_entry
{
  int atom;
  int first;
  int cols;
  int rows;
};

/* A set of named, RLE-compressed icons loaded from a directory of PNGs: the
 * wuss-wide shared pool (wuss::icon) and, optionally, one private pool per
 * task (wuss_task::iconpool). Entry i is the i-th name in strcmp order (still
 * address by name). names interns the entry names; bitmaps holds every
 * entry's frames. All owned; freed by wuss__iconpool_clear. NULL / 0 until
 * loaded. */
struct wuss_iconpool
{
  struct atom_set            *names;
  struct wuss_iconpool_entry *entries;
  bitmap_t                   *bitmaps;
  int                         nentries;
  int                         nbitmaps;
};
#endif

/* A registered task. Owns a list of windows (linked through each window's
 * second embedded list_t, task_link) and is the single delivery target for
 * their events plus the app-wide IDLE/PALETTE/MENU_SELECT notifications.
 * Tasks are chained through wuss::tasks in registration order. */
struct wuss_task
{
  list_t             link;      /* anchor node in wuss::tasks; must be first */
  wuss_t            *wuss;
  wuss_window_fn_t  *handle;    /* nullable: no events delivered */
  void              *task_data;
  const char        *name;      /* borrowed, may be NULL */
  list_t             windows;   /* anchor; nodes are window->task_link */
  unsigned int       flags;     /* wuss_TASK__* */
  int                alloc_owner; /* alloc_counting owner slot charged while it
                                   * handles events: its own, or a child's
                                   * parent's at its creation */
  wuss_task_t       *parent;    /* NULL, or the task whose destruction takes
                                 * this one with it; see wuss_set_task_parent */
#ifdef WUSS_ICONS
  struct wuss_iconpool iconpool; /* private pool, empty until loaded; looked up
                                  * ahead of the shared pool for this task's
                                  * windows. See wuss_task_iconpool_load. */
#endif
};

/* A walk over wuss::tasks that delivers events. A handler can free any task,
 * not only its own, so wuss__task_free moves each walk's next off the node it
 * frees. Lives on the walker's stack; a handler's own broadcast nests. */
typedef struct wuss__task_walk
{
  list_t                 *next;
  struct wuss__task_walk *outer;
}
wuss__task_walk_t;

struct wuss
{
  screen_t                   *scr;
  /* Borrowed root path from wuss_create, for wuss_get_resources; caller
   * convention only, unused internally. */
  const char                 *resources;
  /* Font slots from wuss_create, indexed by wuss_FONT_SLOT_*. See
   * font/font.h */
  struct wuss_fontset         fonts;
  /* Owned; shared loader for fonts tasks pick beyond the fixed fonts[] slots
   * above, e.g. via a font-picker menu. See wuss_get_font_cache. */
  bmfontcache_t              *font_cache;
  /* malloc/realloc/free hooks, copied in by wuss_create; used for every heap
   * block this wuss_t owns. */
  alloc_t                     alloc;

  /* ----- palette and colours ----- */

  /* Owned. */
  colour_t                   *palette;
  int                         npalette;
  /* Bumped by every wuss_clipboard_set, so a frontend can tell when to push
   * the clipboard text to the host. (Placed here to pack with npalette.) */
  unsigned int                clipboard_gen;

  /* ----- clipboard ----- */

  /* Owned UTF-8 text; NULL while empty. See wuss_clipboard_set. */
  char                       *clipboard;

  /* Concrete 0..npalette-1 index for each symbolic wuss_colour_t, indexed by
   * (c - wuss_COLOUR_SYMBOLIC). Unused slots hold wuss_COLOUR_SYMBOLIC so a
   * stray symbolic still fails a range check. Rebuilt by
   * wuss__rebuild_palettecache on create and every palette/config change. */
  wuss_colour_t               palettecache[128];
  /* User fill override for each palette index (palettes hold at most 128
   * entries); colour==wuss_NO_BACKGROUND: none, use the automatic fill. See
   * wuss_set_colour_fill. */
  wuss_fill_t                 fills[128];
  /* Automatic fill for each palette index, matched against the screen's
   * physical palette (see wuss__rebuild_fills): a dither tile, or -- when
   * autosolid[i] -- just the solid physical colour in autofill[i].fg. Used
   * where fills[i].colour is wuss_NO_BACKGROUND. */
  pattern_t                   autofill[128];
  bool                        autosolid[128];
#ifdef WUSS_FURNITURE
  wuss_furniture_palette_t    furniture_colours;
#endif
#if defined(WUSS_FURNITURE) || defined(WUSS_ICONS)
  /* Work-area bevel edge shades. */
  struct
  {
    /* Button top/left edge. */
    wuss_colour_t light;
    /* Button bottom/right edge. */
    wuss_colour_t dark;
    /* Lighter edge for a DIVIDER border. */
    wuss_colour_t divider;
  }
  bevel;
  /* Work-area button colours. */
  struct
  {
    /* Button face when the spec bg is NONE. */
    wuss_colour_t bg;
    /* Button label. */
    wuss_colour_t fg;
    /* Button face while held. */
    wuss_colour_t pressed;
  }
  button;
  /* Default action button fill. */
  wuss_colour_t               accent;
#endif
#ifdef WUSS_ICONS
  /* Slider icon colours. */
  struct
  {
    /* Groove ground. */
    wuss_colour_t track;
    /* Fill. */
    wuss_colour_t value;
    /* Bounding box and gap. */
    wuss_colour_t surround;
  }
  slider;
#endif
  /* Conventional body fills; read back as wuss_COLOUR_WINDOW / _MENU. */
  struct
  {
    /* Work-area body fill. */
    wuss_colour_t window;
    /* Menu body fill. */
    wuss_colour_t   menu;
    /* Tiled over window backgrounds of the window colour, or NULL. */
    const bitmap_t *window_tile;
  }
  body;
  /* Desktop backdrop; colour==wuss_NO_BACKGROUND: none. */
  wuss_backdrop_t             backdrop;

  /* ----- input thresholds ----- */

  /* Resolved by wuss__apply_config; all > 0. */
  struct
  {
    int          double_click_ms;
    int          double_click_px;
    int          drag_threshold_px;
    unsigned int flags; /* wuss_INPUT__* */
  }
  input;
#ifdef WUSS_FURNITURE
  int                         titlebar_height;
  /* The config's own titlebar height, or 0 for auto. Restored when
   * toolsprites, which fix the height, are removed. */
  int                         titlebar_height_config;
  /* Owned; furniture drawn from sprites, or NULL for flat colours. Sets the
   * titlebar height and the button layout (see wuss__button_inset). */
  wuss_toolsprites_t         *toolsprites;
#endif

  /* ----- windows and tasks ----- */

  /* Anchor per wuss_stack_t, frontmost stack first; head = frontmost window
   * of that stack. */
  list_t                      z_order[WUSS_STACK_COUNT];
  /* Anchor; registered tasks, in wuss_task_create order. */
  list_t                      tasks;
  /* Innermost walk of tasks in progress, or NULL. */
  wuss__task_walk_t          *task_walks;
  /* Parent given to each task at wuss_task_create; see wuss_set_task_parent. */
  wuss_task_t                *task_parent;
  /* >0 while wuss__relayout_all delivers wuss_EVENT_RELAYOUT; a resize then
   * moves the window to fit the screen, see wuss_window_resize. */
  int                         relayout_depth;
  /* Set by wuss_window_reveal_now / wuss_menu_open_window_now while a
   * wuss_EVENT_PRE_SHOW is being delivered, to opt in to the reveal; read and
   * cleared by wuss__window_set_hidden_ex once delivery returns. */
  int                         pre_show_proceed;

  /* ----- message queue ----- */

  struct
  {
    /* Owned; array grown by array_grow_alloc, FIFO -- consumed from the
     * front, see wuss__message_drain. */
    wuss_message_t       *queue;
    int                   count;
    int                   cap;
    /* Next my_ref to hand out; skips 0 on wrap, see wuss__message_next_ref. */
    unsigned int          next_ref;
    /* >0 while inside a public entry point's call tree; sends queue rather
     * than deliver inline, queue drains only back at depth 0. */
    int                   dispatch_depth;
    /* The recorded message currently being handled by its recipient's
     * wuss_EVENT_MESSAGE handler, NULL otherwise; wuss_send /
     * wuss_send_recorded / wuss_acknowledge with your_ref == acking->my_ref
     * mark it acknowledged. */
    const wuss_message_t *acking;
    /* Set while acking != NULL if it has been acknowledged; read after the
     * handler returns to decide whether to bounce it. */
    int                   acked;
  }
  msg;
#ifdef WUSS_FURNITURE
  /* Drag state. */
  struct wuss__furniture      furniture;
  /* core->furniture dispatch; wuss_create defaults it to
   * wuss__furniture_default_ops. */
  const wuss__furniture_ops_t *furniture_ops;
#endif

  /* ----- redraw regions ----- */

  /* Accumulated by wuss_invalidate; reset by a redraw. */
  struct
  {
    box_t box[WUSS_MAX_DIRTY];
    int   n;
  }
  dirty;
  /* Accumulated by wuss__touch; reset by wuss_clear_touched. */
  struct
  {
    box_t box[WUSS_MAX_DIRTY];
    int   n;
  }
  touched;

  /* ----- pointer and focus ----- */

  /* Last pointer position, screen space, from any mouse click/move. */
  point_t                     pointer;
  /* Modifier keys held, from wuss_set_modifiers. */
  wuss_key_modifiers_t        modifiers;
  /* Set by wuss_set_time; arbitrary epoch, only differences matter. */
  unsigned int                now_ms;
  /* The last plain (non-double) DOWN, for double-click detection; see
   * mouse-click.c. */
  struct
  {
    /* now_ms at the DOWN. */
    unsigned int  ms;
    point_t       point;
    wuss_button_t button;
    /* Cleared to NULL by wuss_window_destroy like pointer_window/focus, so a
     * reused allocation can never false-match. */
    wuss_window_t *window;
  }
  last_down;
  /* Window whose on-screen footprint the pointer was last inside (content or
   * furniture), NULL if none; drives wuss_EVENT_POINTER_ENTER/EXIT. */
  wuss_window_t              *pointer_window;
  /* Window holding the input focus, NULL if none; see wuss_set_focus. */
  wuss_window_t              *focus;
  /* Window that took a SELECT/ADJUST DOWN on its plain content (no icon hit);
   * it receives every mouse event, wherever the pointer goes, until the
   * matching MOUSE_UP. NULL when none. See capture.c. */
  wuss_window_t              *capture;
  /* Screen box the host should keep the pointer in while a press is held
   * (see wuss_get_pointer_bounds); empty when none. Set by a slider, scroll
   * sausage or resize press, or by wuss_set_pointer_bounds; reset by the
   * next press made with nothing held and by wuss_drag_start. */
  box_t                       pointer_bounds;
  /* Hourglass nesting depth and the host's handler; see hourglass.c. */
  struct
  {
    int                  depth;
    wuss_hourglass_fn_t *fn;
    void                *opaque;
  }
  hourglass;
  /* Out-of-memory handler, and whether it is running; see oom.c. */
  struct
  {
    int            busy;
    wuss_oom_fn_t *fn;
    void          *opaque;
  }
  oom;
#ifdef WUSS_ICONS
  /* Button icon held down; released on any MOUSE_UP even if a new window now
   * covers its owner. */
  struct
  {
    /* NULL when idle. */
    wuss_icon_t   *icon;
    /* The window icon is on; NULL iff icon is NULL. */
    wuss_window_t *window;
    /* Screen point of the DOWN that set icon; a DRAGGABLE measures
     * input.drag_threshold_px from here before starting a core drag. */
    point_t        point;
    /* Button held from that DOWN; carried into drag.button if the press turns
     * into a core drag. */
    wuss_button_t  button;
  }
  pressed;
  /* Icon the pointer is currently over; drives hover-highlight repaint of
   * menu-entry icons. */
  struct
  {
    /* NULL when none. */
    wuss_icon_t   *icon;
    /* The window icon is on; NULL iff icon is NULL. */
    wuss_window_t *window;
  }
  hover;
  /* Writable holding the text caret. */
  struct
  {
    /* NULL when none. */
    wuss_icon_t   *icon;
    /* The window icon is on; NULL iff icon is NULL, and always the focus
     * window. */
    wuss_window_t *window;
    /* Caret byte offset into icon's text. */
    int            index;
    /* Other end of the selection: the text between anchor and index is
     * selected. Equal to index when nothing is. */
    int            anchor;
  }
  caret;
  /* Shared icon pool loaded by wuss_iconpool_load. */
  struct wuss_iconpool       icon;
  /* Icon set overlaid on the default icons by the *_load_resource calls,
   * under resources/icons; "" for none. See wuss_set_icon_set. */
  char                       icon_set[32];
#endif
#ifdef WUSS_MENUS
  /* Opaque; defined in menu/impl.h, reached only via wuss__menu_* (menu.h). */
  struct wuss__menu_session *menu;
#endif
#ifdef WUSS_COMPONENTS
  /* Opaque; per-wuss colour and font menus, built lazily (component.h). */
  struct wuss__colourmenu   *colourmenu;
  struct wuss__fontmenu     *fontmenu;
  struct wuss__proginfo      proginfo;
  /* Opaque; the one Save As dialogue, made with the first wuss_saveas_t and
   * freed with the last (component/saveas.c). */
  struct wuss__saveas       *saveas;
  /* wuss_saveas_set_drop_shape_fn's callback, or NULL; outlives saveas. */
  wuss_pointer_shape_t     (*saveas_drop_shape)(const wuss_window_t       *window,
                                                const wuss_iconbar_icon_t *icon,
                                                filetype_t                 filetype);
#endif
#ifdef WUSS_ICONBAR
  struct
  {
    /* Pinned, chromeless window hosting the bar; created lazily on the first
     * wuss_iconbar_icon_create, NULL until then. */
    wuss_window_t        *window;
    /* Internal task owning window; created lazily alongside it, freed by
     * wuss_destroy's task sweep like menu.task. */
    wuss_task_t          *task;
    /* Owned; array of owned icon pointers, left-to-right slot order. */
    wuss_iconbar_icon_t **icons;
    int                   n;
    int                   cap;
    /* Held down, NULL when idle; released on any MOUSE_UP regardless of where
     * the pointer now is. */
    wuss_iconbar_icon_t  *pressed;
    /* Horizontal scroll offset in pixels; non-zero only while the icons
     * overflow the bar. */
    int                   scroll;
    /* Non-zero while the pointer dwells at the bottom of the screen over a
     * covered bar; pop_since is now_ms when the dwell began. */
    int                   pop_armed;
    unsigned int          pop_since;
  }
  iconbar;
#endif

  /* ----- core drag ----- */

  struct
  {
    /* wuss_EVENT_DRAG_END recipient; NULL when no core drag is active -- the
     * sole "is a drag running" flag, see drag.c. */
    wuss_window_t *window;
    /* Ants box size, set at wuss_drag_start. */
    size2d_t       size;
    /* Button that started the drag, copied from pressed.button; reported in
     * wuss_EVENT_DRAG_END so a client can tell a SELECT drag from an ADJUST
     * one. */
    wuss_button_t  button;
    /* Offset within the box that tracks the pointer. */
    point_t        hotspot;
    /* Current ants box, screen space; recomputed on every move. */
    box_t          box;
    /* Box the ants are painted at: caught up with box once a frame by
     * wuss__drag_tick, which invalidates both boxes' edges (only) as it
     * does. */
    box_t          drawn;
    /* Counts wuss_idle calls while dragging, for the ants' marching phase. */
    int            frame;
    /* Solid image drawer, called with "opaque"; NULL draws the ants.
     * wuss_drag_start_bitmap sets a built-in that plots the bitmap passed
     * as "opaque". */
    wuss_drag_draw_fn_t *draw;
    void                *opaque;
    /* Set by wuss_drag_start_grab: moves scroll the window instead. The box
     * stays empty, so nothing is painted or invalidated for it. */
    int                  grab;
    /* Pointer and window scroll offset as the grab started. */
    point_t              grab_pointer;
    point_t              grab_scroll;
  }
  drag;

  /* ----- autoscroll ----- */

  struct
  {
    /* Window to scroll; NULL when off. See autoscroll.c. */
    wuss_window_t          *window;
    wuss_autoscroll_flags_t flags;
    /* Pause zone widths, screen pixels. */
    inset_t                 zones;
    int                     pause_ms;
    /* Idle, pausing or scrolling; see autoscroll.c. */
    int                     state;
    /* now_ms as the pause started. */
    unsigned int            since_ms;
  }
  autoscroll;

  /* ----- zoombox ----- */

  struct
  {
    /* Box set by wuss_zoombox_arm, screen space; empty when not armed. */
    box_t from;
    /* Start and end of the running animation. */
    box_t start;
    box_t end;
    /* Leading step of the running animation; -1 when none runs. See
     * zoombox.c. */
    int   step;
    /* Frames the leading step has been held for. */
    int   hold;
  }
  zoombox;
};

struct wuss_window
{
  list_t              link;   /* z-order chain; must be first member */
  list_t              task_link; /* chain through the owning task's window
                                  * list (wuss_task::windows) */
  wuss_t             *wuss;
  box_t               visible; /* full on-screen footprint: content expanded
                                * outward by any titlebar/outline furniture */
  wuss_task_t        *task;   /* owning task, set at create, immutable; never
                              * NULL */
  wuss_backdrop_t     bg; /* content background; colour==wuss_NO_BACKGROUND: none */
  wuss_fill_t         bg_raw; /* bg.fill as given, symbolic colours kept so a
                               * theme switch can resolve them again */
  wuss_window_flags_t flags;
  wuss_pointer_shape_t pointer_shape; /* over the content; see
                                       * wuss_window_set_pointer */
  wuss_stack_t        stack;  /* which wuss_t::z_order list link is on */
  point_t             scroll; /* offset into virtual content space of the
                               * content box's top-left; see wuss_window_set_scroll */
  size2d_t            doc;    /* virtual document extent, set at creation */
  size2d_t            min_doc; /* resize floor, set at creation; see
                                * wuss__min_content */
  size2d_t            overlay; /* 0x0 for none; see wuss_window_set_overlay */
  wuss_window_t      *focus_lender; /* gets the focus back when this window
                                     * hides holding it, or NULL; see
                                     * wuss__window_borrow_focus */
  /* Toolbar links; see wuss_window_attach. A window is either a toolbar
   * (parent set) or may have toolbars (first set), never both. */
  struct
  {
    wuss_window_t    *parent; /* attached to, or NULL if not a toolbar */
    wuss_window_t    *first;  /* own toolbars in attach order, or NULL */
    wuss_window_t    *next;   /* next toolbar of the same parent */
    wuss_edge_t       edge;
    wuss_align_t      align;
    int               offset; /* along the edge, after aligning */
    int               thick;  /* a pane's own thickness, which layout may
                               * thin while its parent lacks the room */
  }
  toolbar;
  box_t               panes;  /* room the visible panes take in from each
                               * edge of the inner box (x0 left, y0 top, x1
                               * right, y1 bottom), dividers included */
#ifdef WUSS_FURNITURE
  box_t               pre_toggle;   /* visible bounds to restore on the next toggle */
  char                title[WUSS_TITLE_MAX + 1];
  wuss__furniture_layout_t furniture_layout; /* lazily built; see furniture.h */
#endif
#ifdef WUSS_ICONS
  wuss_icon_t       **icons;        /* owned; array of owned icon pointers */
  int                 nicons;
  int                 cap_icons;
  /* borrowed; see wuss_window_set_validation */
  const wuss_validation_t *rules;
  int                 nrules;
#endif
  wuss_window_state_t state;        /* see wuss_window_state_t; last, to pack
                                     * with nrules */
};

static inline int wuss__window_keeps_menu(const wuss_window_t *window)
{
  return (window->state & wuss_WINDOW_STATE_KEEPS_MENU) != 0;
}

static inline void wuss__window_set_keeps_menu(wuss_window_t *window)
{
  window->state |= wuss_WINDOW_STATE_KEEPS_MENU;
}

#endif /* WUSS_CORE_TYPES_H */
