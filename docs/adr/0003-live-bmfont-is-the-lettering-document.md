# 3. The live bmfont is the Lettering document

Status: accepted

## Context

Lettering edits one bitmap font face at a time. The preview and the glyph
grid draw with the face as it is being edited. A single pixel edit must not
rebuild the whole font.

We considered two models:

- **Task-owned bitmap.** The task keeps the face's 2bpp PNG as a `bitmap_t`
  and mirrors every edit into a `bmfont_t` for drawing.
- **Live bmfont.** The `bmfont_t` is the document. DPTLib gains setters that
  change ink, advance widths, the baseline and the row count in place, and a
  writer that saves the face back to the 2bpp PNG format.

## Decision

The live `bmfont_t` is the document. DPTLib's `framebuf/bmfont.h` gains
`bmfont_create_blank`, `bmfont_get_ink` / `bmfont_set_ink`,
`bmfont_get_advance` / `bmfont_set_advance`, `bmfont_set_ascent`,
`bmfont_add_rows` and `bmfont_save_png`.

## Reasons

- One model. There is no second copy to keep in step, and no class of bug
  where the preview and the saved file disagree.
- bmfont already stores packed 1bpp ink and an advance-width array, so a
  pixel or advance edit costs O(1). Only shrinking the widest glyph rescans,
  to fix the cached monospace width.
- The PNG encoding (value-2 advance strip, value-3 sidebearing, baseline and
  bottom rows) stays in DPTLib beside the reader that decodes it.

## Consequences

- The format's reader and writer must agree. A DPTLib test loads and saves
  every font in `resources/bmfonts`. It checks that the glyphs, advance
  widths and metrics load back unchanged, and that a second save gives the
  same bytes. The test does not demand the same pixels: many shipped fonts
  have hand-drawn grid and advance pixels that the writer puts in their
  standard places. So the first save of such a font changes cosmetic pixels
  only.
- The setters leave the cosmetic value-3 pixels to the writer. Lettering
  never paints them.
- Lettering loads its own private face with `bmfont_create`, never through
  `bmfontcache`. Other tasks see the edits only after a save and a reload.
- The cmap is part of the document. A move of a glyph takes its codepoints,
  and the Characters box sets them, each as an undo step. A save writes the
  `.map` with `bmfont_save_map` only if the cmap changed, keeping the old
  file's comment header. Otherwise Save as copies the `.map` unchanged.
  (This replaces the first form of this decision, in which the `.map` was
  never part of the document.)
- The new DPTLib API lands first. Wuss then bumps its DPTLib pin.
