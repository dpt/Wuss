/* wuss/icon.h -- wuss work-area icons */

/**
 * \file icon.h
 *
 * Work-area icons: static labels and clickable bevelled buttons that Wuss
 * draws inside a window's content area and hit-tests before the content task
 * sees a click.
 *
 * An icon's bounding box is given in virtual document space -- the same
 * coordinate space as wuss_EVENT_MOUSE's point and wuss_window_invalidate's
 * local_box -- so an icon scrolls with the content it sits on. Its on-screen
 * position is (content.x0 - scroll.x + bbox), using the window's current
 * content bounds and scroll offset.
 *
 * Wuss fills a window's background, draws its icons, then delivers
 * wuss_EVENT_REDRAW, so a task is free to paint over or around icon pixels.
 * A click on a wuss_ICON_TYPE_ACTION reaches the task as wuss_EVENT_ICON;
 * clicks on a label, or on a hidden or disabled icon, fall through as
 * wuss_EVENT_MOUSE.
 */

#ifndef WUSS_ICON_H
#define WUSS_ICON_H

#ifdef __cplusplus
extern "C"
{
#endif

#include "base/result.h"
#include "framebuf/screen.h"
#include "geom/box.h"
#include "geom/inset.h"
#include "geom/point.h"

#include "wuss/wuss.h"

/* The in-content icon subsystem is a compile-time option (CMake WUSS_ICONS).
 * With it off the library has no wuss_icon_* symbols, so this header body is
 * skipped. */
#ifdef WUSS_ICONS

/* ----------------------------------------------------------------------- */

/* wuss_icon_t (opaque, owned by the window it is created on) is forward-declared
 * in wuss.h so wuss_event_t can name it regardless of this option. */

/**
 * What an icon looks like and how it behaves. The enum is left open so
 * further types can be added later without breaking existing specs.
 */
typedef enum wuss_icon_type
{
  /** Static text drawn with the window manager's font. Not interactive: clicks
   *  fall through to the task as wuss_EVENT_MOUSE. */
  wuss_ICON_TYPE_LABEL = 0,
  /** Bevelled rectangle with a centred text label and pressed-state visual
   *  feedback; clicks and hovers are delivered to the task as
   *  wuss_EVENT_ICON. */
  wuss_ICON_TYPE_ACTION,
  /** Bounding box filled with a repeating two-colour 8x8 tile
   *  (spec.u.pattern.tile) in fg/bg, phased to document space so it scrolls
   *  rigidly with content. Not interactive: clicks fall through to the task as
   *  wuss_EVENT_MOUSE. text is ignored. */
  wuss_ICON_TYPE_PATTERN,
  /** A grouping box: a bevelled rectangle around the bounding box,
   *  broken at the top-left for an optional caption (text) drawn over the
   *  window background. Not interactive: clicks fall through to the task as
   *  wuss_EVENT_MOUSE. */
  wuss_ICON_TYPE_FRAME,
  /** A radio button: a small ring at the left of the bounding box, filled when
   *  selected, with the label (text) to its right. Interactive: a click selects
   *  it and clears every other selected radio sharing its non-zero group, then
   *  the task is told via wuss_EVENT_ICON. */
  wuss_ICON_TYPE_RADIO,
  /** An option button: a small box at the left of the bounding box, ticked when
   *  selected, with the label (text) to its right. Interactive: a click toggles
   *  its own selected state (group is ignored), then the task is told via
   *  wuss_EVENT_ICON. */
  wuss_ICON_TYPE_OPTION,
  /** A caller-owned bitmap (spec.u.bitmap.image) drawn at the top-left of the
   *  bounding box, alpha-blended against what is already there, clipped to the
   *  box; no scaling. The bitmap is borrowed, not copied, and must outlive the
   *  icon (unlike text). fg, bg, text and pattern are ignored. Not interactive
   *  unless wuss_ICON_FLAGS_INTERACTIVE is set, in which case clicks raise
   *  wuss_EVENT_ICON like a button. */
  wuss_ICON_TYPE_BITMAP,
  /** A menu row: text left-justified across the bounding box, drawn in fg over
   *  the window background, or inverted (window manager's title colours) while
   *  the pointer is over it. An optional tick at the left edge when the icon is
   *  selected (see wuss_icon_set_selected), and an optional submenu arrow at
   *  the right edge with wuss_ICON_FLAGS_SUBMENU. wuss_ICON_FLAGS_SEPARATOR
   *  marks the entry as following a group boundary: the dashed rule itself is a
   *  separate wuss_ICON_TYPE_RULE icon laid out above the entry, not drawn by
   *  the entry. The entry keeps its label and stays fully interactive.
   *  Interactive: a click raises wuss_EVENT_ICON like a button; a disabled
   *  entry never highlights and its clicks fall through. */
  wuss_ICON_TYPE_MENU_ENTRY,
  /** A horizontal dashed rule centred in the bounding box, drawn in fg over the
   *  window background. Purely decorative: never hit-tested, never highlights.
   *  text, bg and pattern are ignored. Used between menu rows to render the
   *  line a wuss_ICON_FLAGS_SEPARATOR entry sits below. */
  wuss_ICON_TYPE_RULE,
  /** A slider: the bounding box is filled with slider.surround, with a fixed
   *  4px gap (also slider.surround) around an inner sunken groove
   *  (spec.u.slider) that fills the remaining space on both axes; its fill
   *  marks a value between min and max. A click or drag anywhere in the
   *  inner rect -- fill or bare groove, but not the surround or gap -- jumps
   *  the value straight to the pointer position; the task is told via
   *  wuss_EVENT_ICON, continuously while dragging. */
  wuss_ICON_TYPE_SLIDER,
  /** An editable single-line text field: the bounding box filled with bg
   *  inside a 1px fg outline, the text left-aligned in fg. Its buffer is
   *  owned by the icon and holds up to spec.u.writable.size - 1 bytes,
   *  seeded from text; read it back with wuss_icon_get_text. A SELECT or
   *  ADJUST click on a focusable window's writable places the caret (see
   *  wuss_icon_set_caret) at the nearest character. While it holds the
   *  caret, wuss_key edits the buffer -- printable Latin-1 that its
   *  validation rule allows (see wuss_validation_t), Backspace,
   *  Delete, Left, Right, Home and End, Shift+Left / Shift+Right by words,
   *  Ctrl+Left / Ctrl+Right to the start / end and Ctrl+U to clear -- and
   *  Tab / Shift-Tab move the caret to the next / previous writable on the
   *  window; other keys reach the task as wuss_EVENT_KEY. Every edit raises
   *  wuss_EVENT_ICON with button 0. Text wider than the box scrolls to keep
   *  the caret in view. */
  wuss_ICON_TYPE_WRITABLE,

  /** A read-only value field: a bevelled well showing text the task updates
   *  but the user cannot edit. Build with wuss_icon_spec_display. */
  wuss_ICON_TYPE_DISPLAY,
  /** Drawn as wuss_ICON_TYPE_BITMAP (spec.u.bitmap). Once the pointer clears
   *  wuss_config_t::mouse.drag_threshold_px from a SELECT/ADJUST press, starts a
   *  core drag of the icon's image (see wuss_drag_start_bitmap), or with no
   *  image an ants box the size of its bounding box (see wuss_drag_start),
   *  hotspot at the press point; a click with no such movement behaves like
   *  an ordinary press and raises wuss_EVENT_ICON on release as usual. */
  wuss_ICON_TYPE_DRAGGABLE,

  /* The following types are reserved: the enum values and validation exist
   * but no rendering, hit-testing or event routing is wired up yet. A spec
   * using one is accepted and currently draws as a plain
   * wuss_ICON_TYPE_LABEL. */

  /** An editable numeric field, optionally with up/down adjusters. Not yet
   *  implemented. */
  wuss_ICON_TYPE_NUMBER
}
wuss_icon_type_t;

/**
 * The border drawn around a wuss_ICON_TYPE_LABEL, inside its bounding box.
 * Ignored by every other icon type. Uses the window manager's bevel shades
 * (wuss_config_t::bevel), the same as a button.
 */
typedef enum wuss_icon_border
{
  /** No border; the label fills its box as before. The default. */
  wuss_ICON_BORDER_NONE = 0,
  /** A 1px raised bevel: light top/left, dark bottom/right, like a button at
   *  rest. */
  wuss_ICON_BORDER_RIDGE,
  /** A 1px sunken bevel: dark top/left, light bottom/right -- a RISC OS-style
   *  read-only display field. */
  wuss_ICON_BORDER_GROOVE,
  /** A 6px-per-edge "action" surround: a 2px raised outset, a 2px moat filled
   *  with wuss_COLOUR_ACCENT, then a 2px raised inset -- like a RISC OS
   *  default-action button. */
  wuss_ICON_BORDER_ACTION,
  /** A 4px-per-edge "divider": two 2px bevels, an outer sunken ring wrapping an
   *  inner raised one. Drawn in a lighter pair of shades than RIDGE/GROOVE --
   *  bevel.divider against bevel.light rather than the full light/dark
   *  contrast -- so it reads as a soft inset panel rather than a hard button
   *  edge. */
  wuss_ICON_BORDER_DIVIDER,
  /** A 1px outline in the icon's fg colour, as drawn around a
   *  wuss_ICON_TYPE_WRITABLE. */
  wuss_ICON_BORDER_PLAIN
}
wuss_icon_border_t;

/** Icon appearance and behaviour flags, combinable with bitwise OR. */
typedef enum wuss_icon_flags
{
  wuss_ICON_FLAGS_NONE          = 0,
  /** Not drawn, not hit-tested. */
  wuss_ICON_FLAGS_HIDDEN        = 1 << 0,
  /** Drawn greyed, a bitmap (wuss_ICON_TYPE_BITMAP, DRAGGABLE or a radio or
   *  option glyph from the icon set) faded half way toward its ground;
   *  clicks fall through to the task as wuss_EVENT_MOUSE rather than raising
   *  wuss_EVENT_ICON. */
  wuss_ICON_FLAGS_DISABLED      = 1 << 1,
  /** wuss_ICON_TYPE_LABEL: left-align the text in the bounding box. This is
   *  the default (value 0); named for call sites that want to state the
   *  justification explicitly. */
  wuss_ICON_FLAGS_JUSTIFY_LEFT  = 0,
  /** wuss_ICON_TYPE_LABEL: right-align the text in the bounding box instead of
   *  the default left. wuss_ICON_TYPE_RADIO and wuss_ICON_TYPE_OPTION: put
   *  the glyph at the right edge and right-align the label to its left. */
  wuss_ICON_FLAGS_JUSTIFY_RIGHT = 1 << 2,
  /** wuss_ICON_TYPE_LABEL: centre the text in the bounding box. Takes
   *  precedence over wuss_ICON_FLAGS_JUSTIFY_RIGHT. */
  wuss_ICON_FLAGS_JUSTIFY_CENTRE = 1 << 3,
  /** wuss_ICON_TYPE_ACTION: draw as a default action button -- an accent fill
   *  (see wuss_config_t::accent) inside the same 6px "action" surround as
   *  wuss_ICON_BORDER_ACTION, instead of the ordinary 1px bevel. Ignored by
   *  other icon types. */
  wuss_ICON_FLAGS_DEFAULT       = 1 << 4,
  /** wuss_ICON_TYPE_BITMAP: hit-test the icon and raise wuss_EVENT_ICON on a
   *  click, like a button. Without it a bitmap icon is pure decoration and
   *  clicks fall through as wuss_EVENT_MOUSE. Ignored by other icon types
   *  (interactive or not by their nature). */
  wuss_ICON_FLAGS_INTERACTIVE  = 1 << 5,
  /** wuss_ICON_TYPE_MENU_ENTRY: draw a right-pointing arrow at the right edge,
   *  marking an entry that opens a submenu. Ignored by other types. */
  wuss_ICON_FLAGS_SUBMENU      = 1 << 6,
  /** wuss_ICON_TYPE_MENU_ENTRY: the entry follows a group boundary. It stays a
   *  normal interactive row with its own label; the dashed rule above it is
   *  laid out and drawn as a separate wuss_ICON_TYPE_RULE icon. Ignored by
   *  other types. */
  wuss_ICON_FLAGS_SEPARATOR    = 1 << 7,
  /** wuss_ICON_TYPE_MENU_ENTRY: draw a small colour chip
   *  (spec.u.menu_entry.swatch) ahead of the label, at the start of the text
   *  column. The tick gutter stays free, so a selected row shows both.
   *  Ignored by other types. */
  wuss_ICON_FLAGS_SWATCH      = 1 << 8,
  /** Two-bit field (bits 9-10) selecting which of wuss_create's fonts draws
   *  this icon's text: 0 is the system font, 1-3 the further slots (see
   *  wuss_FONT_SLOT_REGULAR). Build it with wuss_ICON_FONT(n); read it with
   *  wuss_ICON_FONT_OF(flags). A slot that was not filled falls back to the
   *  system font. */
  wuss_ICON_FLAGS_FONT_MASK   = 3 << 9
}
wuss_icon_flags_t;

/**
 * Encode font slot \p n (0..3) as icon flags; OR into wuss_icon_spec::flags.
 */
#define wuss_ICON_FONT(n)       (((n) & 3) << 9)

/** Decode the font slot (0..3) from an icon's flags. */
#define wuss_ICON_FONT_OF(f)    (((f) >> 9) & 3)

/**
 * Encode a 0-based icon-set index (from \ref wuss_iconpool_lookup) for
 * wuss_icon_spec_data::bitmap::set. The stored value is offset by one so a
 * zero-initialised spec reads as "no icon-set entry".
 */
#define wuss_ICONPOOL_SET(i)        ((i) + 1)

/**
 * A wuss_ICON_TYPE_SLIDER's axis: which way its groove runs and, so, which
 * end of the groove (inset from the bounding box by the fixed 4px gap on all
 * four sides, filling the rest) is pixel 0 of the value fill.
 */
typedef enum wuss_slider_orientation
{
  /** Groove runs left-to-right; value grows rightward, pixel 0 at the
   *  groove's left. */
  wuss_SLIDER_HORIZONTAL = 0,
  /** Groove runs top-to-bottom; value grows upward (low at the bottom, high
   *  at the top), matching a volume-slider convention -- pixel 0 at the
   *  groove's bottom. */
  wuss_SLIDER_VERTICAL
}
wuss_slider_orientation_t;

/**
 * Per-type payload in a wuss_icon_spec. Exactly one arm applies, selected by
 * wuss_icon_spec::type; the arms mirror the icon's internal storage. Types
 * with no type-specific data (ACTION, FRAME, OPTION, RULE, and the reserved
 * types) touch no arm, so a zero-initialised spec is valid for them. Each
 * arm is its own struct so a type can gain fields without disturbing the
 * others.
 */
typedef union wuss_icon_spec_data
{
  /** wuss_ICON_TYPE_LABEL */
  struct
  {
    /** Border drawn inside the bounding box. Zero (wuss_ICON_BORDER_NONE) is
     *  the default for a zero-initialised spec. */
    wuss_icon_border_t border;
  }
  label;

  /** wuss_ICON_TYPE_PATTERN */
  struct
  {
    /** Repeating two-colour 8x8 tile. Zero (screen_PATTERN_SOLID) is a safe
     *  default for a zero-initialised spec. */
    screen_pattern_t tile;
  }
  pattern;

  /** wuss_ICON_TYPE_BITMAP */
  struct
  {
    /** The image to draw. Borrowed, not copied; must outlive the icon. NULL
     *  (the default) falls back to \c set. */
    const bitmap_t *image;
    /** When \c image is NULL, draw an entry from the window manager's loaded
     *  icon set (see \ref wuss_iconpool_load). Zero (the default for a
     *  zero-initialised spec) means "no icon-set entry"; encode a 0-based
     *  index from \ref wuss_iconpool_lookup with \ref wuss_ICONPOOL_SET. Ignored
     *  when \c image is set. */
    int             set;
    /** Icon-set entry drawn instead while the icon is pressed (see \c set
     *  for the encoding). Zero (the default) draws the normal image
     *  throughout. */
    int             pressed_set;
    /** Image drawn instead while the icon is pressed. Borrowed, not copied;
     *  must outlive the icon. NULL (the default) falls back to \c
     *  pressed_set, then \c pressed_name; if none gives an image, the
     *  normal image is drawn throughout. */
    const bitmap_t *pressed_image;
    /** When \c image is NULL and \c set is zero, draw the icon pool entry
     *  of this name (see \ref wuss_iconpool_lookup). Borrowed until \ref
     *  wuss_icon_create copies the spec, like \c text. NULL (the default)
     *  means none. The icon's task's private pool is searched first (see
     *  \ref wuss_task_iconpool_load), then the shared one. A name neither
     *  pool has logs a warning and the icon draws the placeholder box. */
    const char     *name;
    /** Icon pool entry name drawn instead while the icon is pressed, when
     *  \c pressed_set is zero. NULL (the default) means none; an unknown
     *  name logs a warning and the normal image is drawn throughout. */
    const char     *pressed_name;
    /** wuss_ICON_TYPE_BITMAP: bevel drawn inside the bounding box, with the
     *  image centred in it. Only wuss_ICON_BORDER_NONE (the default, image at
     *  the top-left as before), RIDGE and GROOVE are valid. A selected icon
     *  (see \c group) swaps the two, so RIDGE reads raised at rest and sunk
     *  when latched, and is then filled with the icon's bg colour (a
     *  latched icon with no bg draws unfilled). */
    wuss_icon_border_t border;
    /** wuss_ICON_TYPE_BITMAP with wuss_ICON_FLAGS_INTERACTIVE: non-zero makes
     *  the icon latch like a grouped wuss_ICON_TYPE_RADIO. A click selects it
     *  and clears every other selected bitmap on the window with the same
     *  group. Zero (the default) leaves it a plain button. */
    int             group;
  }
  bitmap;

  /** wuss_ICON_TYPE_RADIO */
  struct
  {
    /** Exclusive-selection group. Selecting a radio clears every other
     *  selected radio on the same window with the same group. Zero (the
     *  default) means "no group": such a radio still toggles but never clears
     *  another. */
    int group;
  }
  radio;

  /** wuss_ICON_TYPE_MENU_ENTRY */
  struct
  {
    /** With wuss_ICON_FLAGS_SWATCH: the colour chip to draw ahead of the
     *  label, as an index into the system palette. Ignored unless that flag
     *  is set. */
    wuss_colour_t swatch;

    /** Non-NULL: a keyboard shortcut label drawn in the bold weight,
     *  right-aligned in the text column. Borrowed; must outlive the icon.
     *  NULL draws none. */
    const char   *shortcut;
  }
  menu_entry;

  /** wuss_ICON_TYPE_SLIDER */
  struct
  {
    /** Which way the groove runs. wuss_SLIDER_HORIZONTAL (0) is the default
     *  for a zero-initialised spec. */
    wuss_slider_orientation_t orientation;
    /** Value at the groove's start (left for wuss_SLIDER_HORIZONTAL, bottom
     *  for VERTICAL). May be greater than max to run the fill backwards. */
    int                       min;
    /**
     * Value at the groove's end (right for HORIZONTAL, top for VERTICAL).
     */
    int                       max;
    /** Initial value, clamped to [min,max] (or [max,min] if min > max). */
    int                       default_value;
    /** Amount one wheel notch over the groove moves the value, towards max
     *  for a positive wuss_scroll delta. 0 (the zero-initialised default)
     *  means 1. */
    int                       step;
    /** Number of entries in detents. 0 (the zero-initialised default) means
     *  none. */
    int                       ndetents;
    /** Values a pointer press or drag snaps to when within 1px of their
     *  position on the groove, in any order. The nearest wins, and values
     *  outside the slider's range are ignored. The wheel and
     *  wuss_icon_set_value do not snap. Borrowed; must outlive the icon (a
     *  static array in practice). May be NULL when ndetents is 0. */
    const int                *detents;
  }
  slider;

  /** wuss_ICON_TYPE_WRITABLE */
  struct
  {
    /** Buffer size in bytes, including the terminator: the field holds at
     *  most size - 1 characters. Must be at least 1. */
    int size;
  }
  writable;
}
wuss_icon_spec_data_t;

/* ----------------------------------------------------------------------- */

/**
 * A run of codepoints, \c lo to \c hi inclusive, in a wuss_validation_t. A
 * single character has lo == hi.
 */
typedef struct wuss_char_range
{
  unsigned long lo;
  unsigned long hi;
}
wuss_char_range_t;

/** wuss_validation_t flags, combinable with bitwise OR. */
typedef enum wuss_validation_flags
{
  wuss_VALIDATION_NONE   = 0,
  /** Allow every printable character except those in the ranges. */
  wuss_VALIDATION_INVERT = 1 << 0
}
wuss_validation_flags_t;

/**
 * A validation rule for a wuss_ICON_TYPE_WRITABLE: which characters the user
 * can type or paste into it, and how its text is shown. A window's rules are
 * set with wuss_window_set_validation; an icon picks one with
 * wuss_icon_spec::validation. Rules check single characters only, never the
 * whole text, and do not apply to the seed text or wuss_icon_set_text.
 */
typedef struct wuss_validation
{
  /** Allowed ranges. Borrowed; must outlive the window (a static array in
   *  practice). May be NULL when nallow is 0. */
  const wuss_char_range_t *allow;
  /** Number of entries in allow. 0 allows every printable character (or,
   *  with wuss_VALIDATION_INVERT, none). */
  int                      nallow;
  /** wuss_validation_flags_t bits. */
  wuss_validation_flags_t  flags;
  /** Non-zero: draw each character as this printable codepoint, e.g. '*'
   *  for a password field. Copy and cut are then refused. Read when the
   *  icon is created. 0 shows the text. */
  unsigned long            display;
}
wuss_validation_t;

/**
 * Encode a 0-based index into the window's rule table (see
 * wuss_window_set_validation) for wuss_icon_spec::validation. The stored
 * value is offset by one so a zero-initialised spec reads as "no rule".
 */
#define wuss_VALIDATION(i)       ((i) + 1)

/** Built-in rule for wuss_icon_spec::validation: digits 0-9. */
#define wuss_VALIDATION_UNSIGNED (-1)
/** Built-in rule: digits 0-9 and '-'. */
#define wuss_VALIDATION_SIGNED   (-2)
/** Built-in rule: digits 0-9, '-' and '.'. */
#define wuss_VALIDATION_DECIMAL  (-3)
/** Built-in rule: hex digits 0-9, A-F and a-f. */
#define wuss_VALIDATION_HEX      (-4)

/**
 * Description of an icon at creation. Copied by value into the icon; the
 * caller keeps ownership of \c text, which is copied.
 */
typedef struct wuss_icon_spec
{
  /** Bounding box, virtual document space, inclusive-exclusive. */
  box_t                 bbox;
  /** Icon type. */
  wuss_icon_type_t      type;
  /** wuss_ICON_TYPE_WRITABLE: the validation rule. 0 (the default for a
   *  zero-initialised spec) is none, wuss_VALIDATION(i) the window's rule i
   *  and wuss_VALIDATION_UNSIGNED etc. a built-in rule. Ignored by other
   *  types. */
  int                   validation;
  /** NUL-terminated label; copied. NULL means "". */
  const char           *text;
  /** Text colour, as an index into the system palette. */
  wuss_colour_t         fg;
  /** Fill/bevel base colour, as an index into the system palette. A label,
   *  frame, radio or option icon may pass wuss_NO_BACKGROUND for no fill behind
   *  its text/glyph; a button or pattern icon must pass a real index. */
  wuss_colour_t         bg;
  /** Appearance/behaviour flags. */
  wuss_icon_flags_t     flags;
  /** Per-type payload, selected by \c type. */
  wuss_icon_spec_data_t u;
}
wuss_icon_spec_t;

/* ----------------------------------------------------------------------- */

/** Standard size (px) of a stock-set glyph: a wuss_ICON_TYPE_RADIO or
 *  wuss_ICON_TYPE_OPTION glyph, a gadget arrow and the like; square. The
 *  bitmap does not scale with the font, so a radio or option row is the
 *  larger of this and wuss_std_height(wuss, wuss_STD_FIELD). */
#define wuss_STD_GLYPH_SIZE              22

/** Per-edge border (px) of a non-default wuss_ICON_TYPE_ACTION button: one
 *  bevel ring. */
#define wuss_STD_SECONDARY_BUTTON_BORDER 2

/** Per-edge border (px) of a wuss_ICON_FLAGS_DEFAULT wuss_ICON_TYPE_ACTION
 *  button: three bevel rings (outset, accent moat, inset). */
#define wuss_STD_PRIMARY_BUTTON_BORDER   (3 * wuss_STD_SECONDARY_BUTTON_BORDER)

/** Standard gap (px) between two sibling icons/components in a layout. */
#define wuss_STD_GAP                     4

/** Standard gap (px) between an icon/component and the window edge. */
#define wuss_STD_INSET                   4

/** wuss_STD_INSET on every edge, e.g. a stack_item_t.pad value for a
 *  window's root item. */
#define wuss_STD_INSETS \
  INSET(wuss_STD_INSET, wuss_STD_INSET, wuss_STD_INSET, wuss_STD_INSET)

/** Standard gap (px) between a wuss_ICON_TYPE_FRAME's contents and the
 *  frame's own border/caption, on every edge except for the top. */
#define wuss_STD_FRAME_INSET             4

/** A standard text-bearing extent that wuss_std_height derives from the
 *  current system font. */
typedef enum wuss_std_height
{
  /** A plain line of text: the font height. */
  wuss_STD_LABEL,
  /** A writable, stringset or colourset field, or any row holding one. */
  wuss_STD_FIELD,
  /** A wuss_ICON_TYPE_SLIDER and the label/value text beside it. */
  wuss_STD_SLIDER,
  /** A non-default wuss_ICON_TYPE_ACTION button, e.g. Cancel. */
  wuss_STD_SECONDARY_BUTTON,
  /** A wuss_ICON_FLAGS_DEFAULT wuss_ICON_TYPE_ACTION button, e.g. OK. */
  wuss_STD_PRIMARY_BUTTON,
  /** The band a wuss_ICON_TYPE_FRAME's caption occupies above its
   *  contents, before wuss_STD_FRAME_INSET. */
  wuss_STD_FRAME_TOP
}
wuss_std_height_t;

/**
 * Standard main-axis size (px) of a text-bearing layout item, derived from
 * the height of the system font (\ref wuss_FONT_SLOT_REGULAR) so that
 * layouts follow a font change. Without a system font a 10px font is
 * assumed.
 *
 * \param[in] wuss  Window manager.
 * \param[in] which Which extent.
 * \return The extent in pixels.
 */
int wuss_std_height(const wuss_t *wuss, wuss_std_height_t which);

/**
 * wuss_STD_FRAME_INSET plus wuss_STD_INSET on every edge except the top,
 * which gets the wuss_STD_FRAME_TOP caption band instead, e.g. a
 * stack_item_t.pad value for a frame's contents below a caption.
 *
 * \param[in] wuss Window manager.
 * \return The insets.
 */
inset_t wuss_std_frame_insets(const wuss_t *wuss);

/* ----------------------------------------------------------------------- */

/**
 * Create an icon on a window. The icon is owned by the window and freed when
 * the window is closed (or the window manager destroyed). Its bounding box
 * is invalidated so the next redraw paints it.
 *
 * \param[in]  window Window to attach the icon to.
 * \param[in]  spec   Icon description; copied.
 * \param[out] out    Filled in with the new icon handle, or NULL if the
 *                    caller does not need it.
 * \return \ref result_OK on success, \ref result_OOM on allocation failure,
 *         \ref result_WUSS_BAD_COLOUR if fg or bg is out of range for the
 *         palette, \ref result_WUSS_BAD_INDEX if a writable's validation
 *         names no rule, or \ref result_WUSS_BAD_ICON if type is unknown, a
 *         button or pattern spec has no fill colour, or a bitmap spec has no
 *         bitmap.
 */
result_t wuss_icon_create(wuss_window_t          *window,
                          const wuss_icon_spec_t *spec,
                          wuss_icon_t           **out);

/**
 * Create several icons on a window in one call, as if by \ref
 * wuss_icon_create for each. Either all \c nspecs icons are created, or none
 * are: on the first failure any icons already created by this call are
 * destroyed and no handles are written.
 *
 * \param[in]  window Window to attach the icons to.
 * \param[in]  specs  Array of \c nspecs icon descriptions; each copied.
 * \param[in]  nspecs Number of entries in \c specs. Zero is a no-op.
 * \param[out] icons  Array of \c nspecs handles, filled in on success, or
 *                    NULL if the caller does not need them. Untouched on
 *                    failure.
 * \return \ref result_OK on success, or the first failing \ref
 *         wuss_icon_create code (\ref result_OOM, \ref
 *         result_WUSS_BAD_COLOUR, \ref result_WUSS_BAD_ICON).
 */
result_t wuss_icon_create_array(wuss_window_t          *window,
                                const wuss_icon_spec_t *specs,
                                int                     nspecs,
                                wuss_icon_t           **icons);

/**
 * Set a window's validation rules, which its writables name with
 * wuss_VALIDATION(i). Call it after creating the window and before creating
 * icons that use the rules. A second call replaces the table; an icon whose
 * index the new table lacks then has no rule.
 *
 * \param[in] window Window to set the rules on.
 * \param[in] rules  Array of \p nrules rules. Borrowed; must outlive the
 *                   window (a static array in practice). May be NULL when
 *                   nrules is 0.
 * \param[in] nrules Number of entries in \p rules.
 * \return \ref result_OK, or \ref result_BAD_ARG if a range has lo > hi or a
 *         display character is a control code.
 */
result_t wuss_window_set_validation(wuss_window_t           *window,
                                    const wuss_validation_t *rules,
                                    int                      nrules);

/**
 * Draw an icon from a spec once, retaining nothing: no allocation, no icon
 * added to the window. For static, non-interactive content a task can redraw
 * cheaply from its own model -- a large grid of swatches, say -- without a
 * live icon per cell.
 *
 * Call only from a task's wuss_EVENT_REDRAW handler, passing that event's \c
 * bounds and \c scroll straight through; the icon is painted through the
 * window manager's screen with the redraw clip already in force. The spec is
 * validated exactly as \ref wuss_icon_create validates it. The icon's \c
 * bbox is in virtual document space, as for a created icon.
 *
 * \param[in] window  Window being redrawn.
 * \param[in] spec    Icon description; not retained.
 * \param[in] content The redraw event's \c bounds (full content box, screen
 *                    space).
 * \param[in] scroll  The redraw event's \c scroll offset.
 * \return \ref result_OK, or the same \ref result_WUSS_BAD_ICON / \ref
 *         result_WUSS_BAD_COLOUR \ref wuss_icon_create would return.
 */
result_t wuss_icon_plot(wuss_window_t          *window,
                        const wuss_icon_spec_t *spec,
                        const box_t            *content,
                        point_t                 scroll);

/**
 * Destroy an icon, unlinking it from its window and invalidating its
 * bounding box so the next redraw clears it. Safe to pass NULL for \p
 * doomed.
 *
 * \param[in] window Window the icon belongs to.
 * \param[in] doomed Icon to destroy, or NULL.
 */
void wuss_icon_destroy(wuss_window_t *window, wuss_icon_t *doomed);

/**
 * Replace an icon's label text. The new text is copied. Invalidates the
 * icon's bounding box, unless a label's text is unchanged. A
 * wuss_ICON_TYPE_WRITABLE truncates the text to its buffer and, if it holds
 * the caret, moves the caret to the end. Allocates only when a label's new
 * text is longer than its current text.
 *
 * \param[in] window Window the icon belongs to.
 * \param[in] icon   Icon to change.
 * \param[in] text   New NUL-terminated label; copied. NULL means "".
 * \return \ref result_OK on success, \ref result_OOM on allocation failure
 *         (the icon keeps its old text).
 */
result_t wuss_icon_set_text(wuss_window_t *window,
                            wuss_icon_t   *icon,
                            const char    *text);

/**
 * Show or hide an icon, toggling wuss_ICON_FLAGS_HIDDEN. Invalidates the
 * icon's bounding box.
 *
 * \param[in] window Window the icon belongs to.
 * \param[in] icon   Icon to change.
 * \param[in] hidden Non-zero to hide the icon, zero to show it.
 */
void wuss_icon_set_hidden(wuss_window_t *window,
                          wuss_icon_t   *icon,
                          int            hidden);

/**
 * Shade or unshade an icon, toggling wuss_ICON_FLAGS_DISABLED. A shaded icon
 * ignores clicks, and its bitmap (BITMAP, DRAGGABLE or a radio or option
 * glyph from the icon set) fades toward its ground. Invalidates the icon's
 * bounding box.
 *
 * \param[in] window   Window the icon belongs to.
 * \param[in] icon     Icon to change.
 * \param[in] disabled Non-zero to shade the icon, zero to unshade it.
 */
void wuss_icon_set_disabled(wuss_window_t *window,
                            wuss_icon_t   *icon,
                            int            disabled);

/**
 * Fetch an icon's bounding box, in virtual document space.
 *
 * \param[in]  icon Icon to query.
 * \param[out] bbox Filled in with the bounding box.
 */
void wuss_icon_get_bbox(const wuss_icon_t *icon, box_t *bbox);

/**
 * Move or resize an icon, e.g. to lay a window out again after a font
 * change. Its text, value, selection and caret are kept. Invalidates the old
 * and the new bounding box, unless they are equal.
 *
 * \param[in] window Window the icon belongs to.
 * \param[in] icon   Icon to change.
 * \param[in] bbox   New bounding box, virtual document space.
 */
void wuss_icon_set_bbox(wuss_window_t *window,
                        wuss_icon_t   *icon,
                        const box_t   *bbox);

/**
 * Fetch an icon's type.
 *
 * \param[in] icon Icon to query.
 * \return The icon's type.
 */
wuss_icon_type_t wuss_icon_get_type(const wuss_icon_t *icon);

/**
 * Fetch an icon's current label text.
 *
 * \param[in] icon Icon to query.
 * \return The label, never NULL (may be ""). Owned by the icon; valid until
 *         the next wuss_icon_set_text or wuss_icon_destroy on it.
 */
const char *wuss_icon_get_text(const wuss_icon_t *icon);

/**
 * Fetch a radio or option icon's selected (latched) state.
 *
 * \param[in] icon Icon to query.
 * \return Non-zero if selected, zero otherwise. Always zero for icon types
 *         that have no latched state.
 */
int wuss_icon_get_selected(const wuss_icon_t *icon);

/**
 * Set a radio or option icon's selected state, invalidating it so the next
 * redraw repaints it. For a radio with a non-zero group, selecting it
 * (passing non-zero) also clears every other selected radio on the same
 * window with that group. No task event is delivered -- this is the
 * programmatic path, distinct from a user click. A no-op for icon types with
 * no latched state.
 *
 * \param[in] window   Window the icon belongs to.
 * \param[in] icon     Icon to change.
 * \param[in] selected Non-zero to select, zero to deselect.
 */
void wuss_icon_set_selected(wuss_window_t *window,
                            wuss_icon_t   *icon,
                            int            selected);

/**
 * Fetch a slider icon's current value.
 *
 * \param[in] icon Icon to query.
 * \return The value, in [min,max] (or [max,min]) as given at creation.
 *         Always 0 for icon types with no value.
 */
int wuss_icon_get_value(const wuss_icon_t *icon);

/**
 * Set a slider icon's value programmatically, invalidating it so the next
 * redraw repaints it. No task event is delivered -- this is the programmatic
 * path, distinct from a user click or drag. A no-op for icon types with no
 * value.
 *
 * \param[in] window Window the icon belongs to.
 * \param[in] icon   Icon to change.
 * \param[in] value  New value; clamped to the icon's [min,max] range.
 */
void wuss_icon_set_value(wuss_window_t *window,
                         wuss_icon_t   *icon,
                         int            value);

/**
 * Place the text caret in a wuss_ICON_TYPE_WRITABLE icon, giving its window
 * the input focus, or remove the caret. There is one caret per window
 * manager; it is removed whenever its window loses the focus. No task event
 * is delivered for the caret move itself.
 *
 * \param[in] window Window the icon belongs to.
 * \param[in] icon   Writable icon to take the caret, or NULL to remove the
 *                   caret if it is on \p window.
 * \param[in] index  Caret position in bytes; negative or past the end of the
 *                   text means the end.
 * \return \ref result_OK, or \ref result_BAD_ARG if \p icon is not a
 *         visible, enabled writable or \p window cannot take the focus.
 */
result_t wuss_icon_set_caret(wuss_window_t *window,
                             wuss_icon_t   *icon,
                             int            index);

/* ----------------------------------------------------------------------- */

/**
 * Scan a directory for PNG images and load them as the window manager's icon
 * set. Each ".png" file becomes one indexed entry: its pixels are loaded and
 * then RLE-compressed in place (see \ref bitmap_compress), and its leafname
 * sans ".png" is recorded so \ref wuss_iconpool_lookup can resolve it back
 * to the index. Non-".png" entries are ignored. Entries are sorted by name
 * (strcmp), so an index is stable across platforms -- but still address
 * entries by name, not by a hardcoded index.
 *
 * A leafname ending "_<w>x<h>" (e.g. "duck_24x24.png") is a sprite sheet: a
 * uniform grid of w x h pixel cells, split into frames at load and named
 * without the suffix ("duck"). See \ref wuss_iconpool_frame. Partial edge
 * cells are dropped. Of two leaves sharing a name, the first in strcmp order
 * wins.
 *
 * Each subdirectory of \p dir is a section, which only groups files: its
 * icons load too, and are named without the section ("files/file_dir.png" is
 * "file_dir"). So names must be unique across sections. Sections do not
 * nest.
 *
 * Calling this again replaces the previous set (the old bitmaps and names
 * are freed). \ref wuss_destroy frees the set.
 *
 * \param[in] wuss Window manager.
 * \param[in] dir  Directory to scan, with its sections, for "*.png".
 * \return \ref result_OK on success (including an empty or missing
 *         directory, which yields a zero-length set), \ref result_OOM on
 *         allocation failure, or a code propagated from the PNG loader or
 *         the compressor (the set is left empty on failure).
 */
result_t wuss_iconpool_load(wuss_t *wuss, const char *dir);

/**
 * Convenience wrapper for \ref wuss_iconpool_load: loads the wuss-wide icon
 * pool from "<resources>/resources/wuss/iconpool", the fixed location every
 * task uses. \p resources is joined via \c pathf and copied before the load,
 * so the caller need not worry about \c pathf's single shared return buffer.
 *
 * If an icon set is chosen (see \ref wuss_set_icon_set), the PNGs in
 * "<resources>/resources/icons/<set>" load first: an icon there overrides
 * the default icon of the same name, and any icon the set lacks falls back
 * to the default one.
 *
 * \param[in] wuss      Window manager.
 * \param[in] resources Resource root, as returned by \ref
 *                      wuss_get_resources.
 * \return As \ref wuss_iconpool_load.
 */
result_t wuss_iconpool_load_resource(wuss_t *wuss, const char *resources);

/**
 * Choose the icon set overlaid on the default icons, then reload the
 * wuss-wide pool with \ref wuss_iconpool_load_resource. A set lives in
 * "<resources>/resources/icons/<set>": shared icons at its top level (not in
 * sections), a task's icons in a subdirectory named after the task in lower
 * case (see \ref wuss_task_iconpool_load_resource). A missing set directory
 * leaves the default icons.
 *
 * Icons and tasks keep pointers to the pool's bitmaps, so call this at
 * start-up, before anything borrows from the pool. Task pools loaded later
 * take the set up.
 *
 * \param[in] wuss Window manager.
 * \param[in] set  Icon set name, or NULL or "" for the default icons only.
 * \return \ref result_BAD_ARG if \p set is too long, else as \ref
 *         wuss_iconpool_load.
 */
result_t wuss_set_icon_set(wuss_t *wuss, const char *set);

/**
 * Number of entries in the loaded icon set (see \ref wuss_iconpool_load).
 * Zero if none has been loaded.
 *
 * \param[in] wuss Window manager.
 * \return The entry count.
 */
int wuss_iconpool_count(const wuss_t *wuss);

/**
 * Resolve an icon-set entry's name to its index.
 *
 * \param[in] wuss Window manager.
 * \param[in] name Entry name: a loaded file's leafname without ".png".
 * \return The 0-based index, or -1 if no entry has that name. Pass the index
 *         through \ref wuss_ICONPOOL_SET to put it in a spec's \c icon_set.
 */
int wuss_iconpool_lookup(const wuss_t *wuss, const char *name);

/**
 * Fetch an icon-set entry's (compressed) bitmap by index.
 *
 * \param[in] wuss  Window manager.
 * \param[in] index 0-based index, 0..\ref wuss_iconpool_count -1.
 * \return The bitmap, owned by the window manager and valid until the next
 *         \ref wuss_iconpool_load or \ref wuss_destroy, or NULL if \p index
 *         is out of range.
 */
const bitmap_t *wuss_iconpool_bitmap(const wuss_t *wuss, int index);

/**
 * Fetch one frame of an icon-set entry by index. A sprite sheet's frames are
 * numbered row-major from 0 at the top left; a plain PNG has only frame 0,
 * which is what \ref wuss_iconpool_bitmap returns.
 *
 * \param[in] wuss  Window manager.
 * \param[in] index 0-based index, 0..\ref wuss_iconpool_count -1.
 * \param[in] frame 0-based frame.
 * \return The bitmap, owned and valid as for \ref wuss_iconpool_bitmap, or
 *         NULL if \p index or \p frame is out of range.
 */
const bitmap_t *wuss_iconpool_frame(const wuss_t *wuss,
                                    int           index,
                                    int           frame);

/**
 * Fetch an icon set entry's name.
 *
 * \param[in] wuss  Window manager.
 * \param[in] index 0-based index, 0..\ref wuss_iconpool_count -1.
 * \return The entry's leafname sans ".png", owned by the pool and valid
 *         until the next \ref wuss_iconpool_load or \ref wuss_destroy, or
 *         NULL if \p index is out of range.
 */
const char *wuss_iconpool_name(const wuss_t *wuss, int index);

#endif /* WUSS_ICONS */

#ifdef __cplusplus
}
#endif

#endif /* WUSS_ICON_H */
