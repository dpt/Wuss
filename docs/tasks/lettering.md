# [Wuss](https://github.com/dpt/Wuss) > lettering

Lettering is the bitmap font editor in the `wuss` app. Each instance edits
one face: one style of a bitmap font family, such as "GrongyUI Bold". Chars
only views fonts. Lettering changes them.

The sources are in `apps/wuss/tasks/lettering/`:

- `lettering.c`: the windows, menus, undo and input.
- `lettering-face.c`: whole-face operations (flip, slant, trim, compact). It
  has no wuss dependency, so `letteringface_test` runs headless.
- `lettering-new.c`: the New face dialogue.
- `lettering-transform.c`: the Transform box.

## Using it

![Lettering with a font's grid and the editor for one glyph](../images/tasks/lettering.png)

Run `wuss -t Lettering` (or pick Lettering from the Apps folder). Its icon bar
menu has:

- **New face...**: opens the New face dialogue.
- **Open face**: a submenu of the installed bitmap fonts, by family. It
  includes the symbol font (Symbols), which text font menus leave out. Picking a
  face opens it. A face is open only once: opening it again brings the open
  copy to the front.

Drop a bitmap font PNG on the icon to open it.

### New face

The dialogue asks for:

- **Cell**: width 3 to 32 pixels by height 3 to 3 x width - 1 pixels.
- **Baseline**: the row of the baseline, counted from the cell's top. The
  dialogue shows how many descender rows that leaves.
- **Rows**: 1 to 64 rows of 32 glyphs. The dialogue shows the character
  count.

It starts at an 8 x 10 cell with its baseline at 8 and three rows. After that
it keeps what you last asked for. **Create** opens a blank face.

### The grid

The grid window shows every glyph of the face, 16 cells across, with each
glyph's first codepoint above its ink. A corner tick marks a glyph that more
than one codepoint maps to. A glyph that no codepoint maps to shows in a
lighter grey, under the codepoint that the implicit map would give it. The
title is the face's leaf name, starred while there are unsaved changes.

- Selection follows the RISC OS rules. SELECT selects one cell, ADJUST
  toggles a cell, and a drag on empty space draws out a rubber band. Arrow
  keys move the selection.
- Shift-click acts on a range: every cell from the last one clicked without
  Shift to this one. Shift-SELECT selects only the range. Shift-ADJUST
  toggles the clicked cell and gives the rest of the range its new state, so
  it adds a range to the selection or takes one out.
- Double-click a cell, or press Return, to open that glyph's editor.
- Drag a cell to another cell to move the glyph there with SELECT, or to copy
  it with ADJUST. A move takes the codepoints with it. A copy takes none, as
  a codepoint maps to one glyph only. A drop on another face's grid, or on
  any glyph editor, copies with either button.
- Hold a dragged cell near the top or bottom edge of the grid, or drag it past
  the edge, to scroll the grid. Over another face's grid, that grid scrolls
  instead.

The grid's menu:

- **Info**: the face's name, cell size, glyph count, character count and
  advance widths.
- **Save** (`F3`): saves the face as a PNG, with its `.map` file beside it.
- **Edit**: acts on the selected glyphs, or on the glyph of the editor that
  the menu opened on. Its title names the target, such as "Edit 'A'".
  - **Undo** (`F8`) and **Redo** (`F9`). There are 100 steps per face.
  - **Copy** (`Ctrl-C`) and **Paste** (`Ctrl-V`). The clipboard holds one
    glyph and every open face shares it. Paste keeps the ink's top left
    corner. The target cell clips it.
  - **Clear** (`Delete`): wipes the ink.
  - **Transform**: opens the Transform box (see below).
  - **Characters**: sets the codepoints that map to the glyph. Write each as
    `U+0041`, as a range such as `U+0391..U+03A9` or as the character itself,
    separated by commas or spaces. A codepoint that another glyph has moves to
    this one. The box takes up to 256 codepoints. The row is shaded unless the
    target is a single glyph.
  - **Select all** (`Ctrl-A`) and **Clear selection** (`Ctrl-Z`).
  - **Find** (`F4`): selects the glyph of the character that you type.
    Write characters as for the Characters box.
- **Preview**: opens the preview window.
- **Scale**: the size of the grid's cells. On the grid, `1` to `4` set it and
  `+` (or `=`) and `-` step it.
- **Face**:
  - **Add row**: adds a row of 32 blank glyphs.
  - **Populate**: gives each character in a Unicode range a box glyph to draw
    over. Write the first character and how many, such as "U+0100, 128". One
    go covers at most 2048 characters. A character whose glyph has ink keeps
    it, and an empty glyph gets a box. New glyphs go after the last cell in
    use, with rows added to fit. Space characters stay blank.
  - **Cell**: adds or removes a column or row at one edge of every glyph's
    cell.
  - **Trim**: removes the blank margin outside every glyph's ink and advance
    width.
  - **Compact**: discards the empty glyphs, sorts the rest by codepoint into
    the first cells, then removes the rows left unused. An empty glyph has no
    ink and is not a space character.
  - **Raise baseline** and **Lower baseline**: move the baseline by one row.

You cannot undo Add row, Cell, Trim or Compact. Cell, Trim and Compact also
clear the undo history, as they move glyphs or change the cell size. Undo after
Populate removes the boxes and their codepoints, but leaves the added rows.

The menu shades the rows that do nothing for the current target.

### Glyph editors

A glyph editor shows one glyph, zoomed, with a pixel grid from 6x up. Blue
rules show the baseline and the advance width. Its title names the glyph's
characters, such as "A (U+0041, U+0391)", or "Glyph 7" for a glyph with no
codepoint. Each face can have 16 editors open.

- SELECT toggles the pixel under the pointer, then paints that state along
  the drag. ADJUST always clears.
- Drag in the strip under the cell to set the advance width.
- The arrow keys nudge the ink by one pixel. A run of nudges is one undo step.
- `+` or `=` zooms in and `-` zooms out. `1` to `9` show the glyph at that
  many times actual size. The zoom goes from 1x to 64x. Ctrl and the wheel
  zoom too, and keep the point under the pointer in place. Over the grid or
  the preview they change its scale.

Each stroke is one undo step. The grid and the preview update when the stroke
ends.

The editor's menu (Glyph) has:

- **Edit**: the Edit menu above, acting on this glyph.
- **Nib**: Pencil (one pixel), Round (a disc) or Italic (a bar at 45
  degrees).
- **Nib size**: 2 to 6 pixels, for Round and Italic.
- **Invert** (`Ctrl-I`), **Flip horizontally** (`Shift-H`) and **Flip vertically**
  (`Shift-V`).

### Transform

The Transform box changes every target glyph as one undo step:

- **Flip horizontally** mirrors the ink within the advance width. **Flip
  vertically** mirrors it top to bottom.
- **Italic** slants the ink.
- A 3 x 3 matrix picks the directions in which to spread the ink by one
  pixel. Presets fill it: **Bold**, **Shadow**, **Cross** and **Square**.
- **Thicken** keeps the old ink with the new. **Outline** keeps only the new
  ink.

The flips come first, then the slant, then the matrix. If any glyph would
lose ink off its cell, the box changes nothing and names the edges to grow
with Face > Cell. The box starts on Bold and Thicken, then keeps what you
last asked for.

### The preview

The preview sets sample text in the face as you edit it. Type in its field,
or pick a sample from the menu button at the field's right: pangrams,
digits and symbols, the C1 Controls and Latin-1 Supplement blocks, the
face's own character set, a quotation from the Quotes submenu, or from the
Languages submenu a pangram in each language that Latin-1 covers. Click a
character of the sample to open its glyph's editor. The title names the
face.

The preview's menu has:

- **Save**: the sample as a PNG, as the preview shows it.
- **Scale**: 1x to 4x.
- **Spacing**: a dialogue that sets the extra pixels after each letter (-2 to
  16) and each word (-2 to 32). Default puts both back to 0.
- **Alignment**: Left, Centre or Right.
- **Colours**: Foreground and Background. The background can be
  transparent.
- **Monospace**: sets every character in the widest advance.
- **Reset**: the options as a face opens.

## The face

The face is a private `bmfont_t`, edited in place. See
[ADR 3](../adr/0003-live-bmfont-is-the-lettering-document.md). A face file is a PNG
of the glyph cells, read and written by DPTLib's `framebuf/bmfont.h`. Its
`.map` sidecar lists the codepoints of each glyph. A face with no `.map` uses
the implicit map, which runs from U+0020.

On save, Lettering writes the `.map` only if the map changed. It keeps the
comment lines at the top of the old `.map`. Saved to a new path, the face
takes a copy of its old `.map` with it.

An undo step holds the ink and advance width of each glyph that the edit
changed, before and after, with a byte per pixel. If the edit changed the map,
the step holds the whole map too.
