# Wuss 0.28.0

Released 2026-12-04. Changes since 0.27.0; see `CHANGELOG.md` for the full
list.

## Breaking

- Wuss needs DPTLib 0.12.0.
- Many API signatures changed. Callbacks return `result_t`. The program
  information dialogue, colour menu and font menu belong to each `wuss_t`.
  Task and send calls find the window manager through the task. Several
  functions are renamed: `wuss_iconbar_open_menu`, `wuss_task_cycle_apps`,
  `wuss_stringset_remove`, `wuss_set_font_n` and `wuss_proginfo_destroy`.

## Window manager

- **Nested font menu:** font families list their faces in a submenu.
- **Palette colour menu:** `wuss_colourmenu_open` opens it as a submenu.
- **Windows stay on-screen:** a resize brings a window back into view.
- **Error window:** reports wrap to 8:3 and appear in front of a menu.

## Tasks

- **Lettering:** Transform thickens or outlines glyphs. Find (F4) locates a
  character. A glyph's editor sets its characters, and Save writes the map.
- **Viewing:** opens GIF images and plays animated GIFs. It has an Info box.
- **Filing:** copies through a Save As box. The Filer's stub rows work.
- **Menus:** ticks and shading stay live across many tasks.

## Platforms

- **macOS:** `WUSS_MACOS_BUNDLE` builds a self-contained `Wuss.app`.
