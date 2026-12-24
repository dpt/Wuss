# [Wuss](https://github.com/dpt/Wuss) > chars

Chars shows the glyphs of a bitmap font in the `wuss` app. It shows one
Unicode page of 256 codepoints at a time, as a grid, so that you can see a
font at a glance.

The source is `apps/wuss/tasks/chars/chars.c`. The grid is a
`wuss_gridview_t` gadget and the font picker is the shared
`wuss_fontmenu` (`wuss/component/fontmenu.h`).

## Using it

![Chars showing the first page of the system font](../images/tasks/chars.png)

Run `wuss -t Chars` (or pick Chars from the Apps folder). The window opens
on page 0 of the system font, with 16 columns, or fewer on a small screen.
A resize sets the columns to the largest power of two that fits.

Each cell shows:

- the codepoint's low two hex digits, in Tiny Regular, at the top left
- the glyph, on a dashed baseline
- a blue line under the glyph, as long as its advance.

A codepoint with no glyph shows only its number. The grid leaves out rows at
the top and bottom of the page that have no glyphs.

A click on a glyph opens a zoom window beside the grid. It shows the glyph
scaled up by whole pixels, with a pixel grid and a blue baseline. Its title
is the codepoint, e.g. `U+0041`. A click on another glyph shows that glyph
in the same window.

A click elsewhere in the grid steps the page. SELECT goes to the next page
that has glyphs in the font, and ADJUST goes to the previous one. Both wrap.
Chars looks through the pages up to the end of plane 1 (`U+1FF00`).

### Menu

- **Save ⇒** (`F3`): saves the grid window as a PNG, named `chars.png`.
- **Font ⇒**: the fonts in `resources/bmfonts`, by family and then style.
  System-class fonts, such as the one for menu ticks, are left out.
  The shown font is ticked. A pick shows that font in the grid and in the
  zoom window. If the font has no glyphs on the shown page, the grid goes
  to page 0.
- **Page ⇒**: the pages that have glyphs in the font, as `U+XXXX`, up to
  16 of them. The shown page is ticked.
- **Edit font**: opens the shown font in
  [Lettering](lettering.md).

## Internals

Chars loads a font when you first pick it, and keeps it until the task
quits. It does not release the system font, which belongs to the wuss.

The Page menu is rebuilt each time it opens. It looks up every codepoint up
to `U+1FFFF`, about 130,000 lookups.

The Font menu is shared with other tasks, which can rebuild it. Chars fetches
it again each time its submenu opens, and ticks the current font then.

Closing the grid closes the zoom window too.
