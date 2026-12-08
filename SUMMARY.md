# Wuss 0.29.0

Unreleased. Changes since 0.28.0; see `CHANGELOG.md` for the full list.

## Breaking

- Wuss needs DPTLib 0.13.0 (the pin is not yet bumped).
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

## Tasks

- **Hexing:** a new hex editor with unbounded undo.
- **Lettering:** flip glyphs, trim the cell to fit and shade edits that
  would fail.
- **Painting:** new images can have 2, 4, 16 or 256 colours.
- **Display:** a dialogue sets the CRT shader's knobs.
