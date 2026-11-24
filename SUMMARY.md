# Wuss 0.27.0

Unreleased. Changes since 0.26.0; see `CHANGELOG.md` for the full list.

## Breaking

- Wuss tracks DPTLib's `develop` branch until DPTLib's next release.

## Window manager

- **Shaped pointers:** I-beam, menu arrow and grab hand, in five sizes set
  in Configuring's Mousing section.
- **Shutdown protocol:** quitting Wuss broadcasts PreQuit. An app with
  unsaved documents can object and ask its user, then restart the shutdown.
- **Toolsprites:** window furniture drawn from a sprite sheet. The RISC-OS
  theme uses it.
- **Zoom box:** outlines grow from a launched item to the window or icon bar
  icon it opens.
- **Colour ramp editor:** a component that edits colour stops, blended in
  RGB, Linear RGB, HSV, HSL or OKLab.
- **Node view:** nodes list their settings, and a tidy call lays the graph
  out.
- New calls: `wuss_slider_row_value_width()` and `wuss_stringset_delete()`.

## Tasks

- **Unsaved documents:** Painting and Texturing mark a modified title and
  ask before they close or quit. Save writes over the document's file.
- **Painting:** gradient shapes, reflection, colour ramps and tone curves;
  per-channel editing; ellipse select; a Move tool that keeps pixels lifted
  until committed; bundled palettes on the menu.
- **Texturing:** Maths and Ramp nodes, settings shown in the graph and a
  Tidy command.
- **Effecting:** a histogram view. The effect stack's controls move into a
  pane, with Reset and Apply on Escape and Return.
- **Dithering:** a Compare split view that follows the pointer.
- **Chars:** click a glyph to zoom it.
- **Apps:** double-click a running app to bring it forward.
- Duckling has new art. Effecting and Configuring keep their icons in their
  own icon pools.

## Fixes

- Label overhangs, attached toolbar sizes, pane dividers, sprite sausages
  and node view drags all redraw correctly.
- Closing a document with ADJUST works on RISC OS.
