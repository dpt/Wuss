# Wuss 0.29.0

Released 2026-12-10. Changes since 0.28.0; see `CHANGELOG.md` for the full
list.

## Breaking

- Wuss needs DPTLib 0.13.0.
- `wuss_error_report` takes a kind: error, warning, information or question.
- `wuss_rubberband_autoscroll` is gone. Use `wuss_autoscroll_start`.

## Window manager

- **Autoscroll:** drags and captures near a window's edges scroll it, as
  RISC OS's `Wimp_AutoScroll` does.
- **Pan:** Alt-MENU-drag pans any window that has a scroll bar.
- **Open on press:** menus and dialogue buttons open on the press.
- **Choices file:** settings persist between runs. Configuring's Defaults
  item resets them.
- **Band select:** a band can start in an icon's padding and selects only
  what it touches.
- **Reports:** each kind of report has its own image and title.
- **Program information:** the dialogue shows the app's icon.
- **Theme changes:** windows at the screen edge move to fit their new size. A
  paletted screen takes the new theme's colours. Reading's text follows the
  system font and palette.
- **Quit:** quitting with several Effecting windows open no longer crashes.

## Tasks

- **Hexing:** a new hex editor with unbounded undo.
- **Filing:** drag between directory displays to copy or move. Open with
  lists the apps that can open a selection. A drop on another task sends the
  whole selection.
- **Lettering:** flip glyphs, trim the cell to fit and compact the face. The
  preview gains spacing, alignment, colours, more samples and a save to PNG.
- **Painting:** new images can have 2, 4, 16 or 256 colours. Drawing can
  mirror across the diagonals.
- **Sofa:** a Solid mode with lit faces, and 22 more models.
- **Task manager:** the Apps window shows each app's memory.
- **Display:** a dialogue sets the CRT shader's knobs.
