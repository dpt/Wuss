# Wuss 0.31.0

Unreleased. Changes since 0.30.0; see `CHANGELOG.md` for the full list.

## Breaking

- Wuss needs DPTLib 0.15.0.
- `wuss_scaleview_choice_t` is gone. The Scale view callback takes only a
  percentage.

## Window manager

- **Wheel:** Shift-wheel scrolls sideways. Ctrl-wheel is left to the task, to
  zoom with.
- **Font fallback:** characters missing from the text font are drawn from the
  symbol font.
- **Scale view:** Fit to screen and Fit to window move to the Display menu.
- **Grids:** a task can turn on range selection with Shift-click.
- **Save As and Scale view:** quitting an app no longer crashes over these
  shared dialogues.

## Tasks

- **Image tasks:** Ctrl-wheel zooms at the pointer, and `+` and `-` step
  through the same scales everywhere.
- **Mask editing:** toolbars on the image window replace the Mask window.
- **Painting and Viewing:** load ZX Spectrum screenshots. Viewing flashes
  their flashing cells.
- **Painting:** any view scale from 1% to 9999%.
- **Dithering:** a mask limits the pixels that a computed palette comes from,
  and computed palettes are sorted.
- **Resizing:** scales to any percentage, or to fit the screen or window.
- **Lettering:** Face > Populate, range selection, more preview samples with a
  pangram per language, and editing of the Symbols font.
- **Pinboard:** pinned files are kept between sessions.
- **Shortcuts:** lists mouse actions, draws keys in keycaps and flows into
  columns.
- **Titles:** a diamond separates the file and app names.
