# Wuss 0.31.0

Released 2026-12-24. Changes since 0.30.0; see `CHANGELOG.md` for the full
list.

## Breaking

- Wuss needs DPTLib 0.15.0.
- `wuss_scaleview_choice_t` is gone. The Scale view callback takes only a
  percentage.
- The mask editor's `mask-*` icons are gone, as it shares Painting's. The
  `effect_*` icons move to the shared pool. Icon sets that override either must
  rename or move their copies.

## Window manager

- **Wheel:** Shift-wheel scrolls sideways. Ctrl-wheel is left to the task, to
  zoom with.
- **Font fallback:** characters missing from the text font are drawn from the
  symbol font.
- **Scale view:** Fit to screen and Fit to window move to the Display menu.
- **Grids:** a task can turn on range selection with Shift-click.
- **Tree view:** the new `wuss_treeview` gadget shows a collapsible tree of
  text.
- **Menus:** a click outside an open menu closes it and also acts on whatever is
  under it.
- **Icon pool:** icons are grouped into sections, one subdirectory each.
- **Shared dialogues:** quitting an app no longer crashes over Save As, Scale
  view or the prompt box.

## Tasks

- **Framing:** a new app to arrange images on a page, with frames, drop shadows,
  a grid and undo. It saves the page as a PNG.
- **Image tasks:** Ctrl-wheel zooms at the pointer, and `+` and `-` step
  through the same scales everywhere.
- **Mask editing:** toolbars on the image window replace the Mask window.
  Feather has its own radius slider.
- **Painting and Viewing:** load ZX Spectrum screenshots. Viewing flashes
  their flashing cells, and opens the files from Filing.
- **Viewing:** Info shows an animation's frame rate and its full memory use.
- **Painting:** any view scale from 1% to 9999%.
- **Dithering:** a mask limits the pixels that a computed palette comes from,
  and computed palettes are sorted.
- **Resizing:** scales to any percentage, or to fit the screen or window.
- **Lettering:** Face > Populate, range selection, more preview samples with a
  pangram per language, and editing of the Symbols font.
- **Pinboard:** pinned files are kept between sessions.
- **Reading and Jottings:** Markdown headings and code show in their own fonts.
  Reading's background colour fills the window.
- **Shortcuts:** groups the shortcuts in a collapsible tree, lists mouse actions
  and draws keys in keycaps.
- **Task manager:** dialogues are listed under the app that owns them.
- **Titles:** a diamond separates the file and app names.
