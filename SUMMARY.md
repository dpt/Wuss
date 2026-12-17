# Wuss 0.30.0

Released 2026-12-17. Changes since 0.29.1; see `CHANGELOG.md` for the full
list.

## Breaking

- Wuss needs DPTLib 0.14.0.
- `DPT-DigitsLg` is now `DPT-Digits/20`. Font families can come in sizes,
  named `Family/Size`.
- A theme's `icons` key names an icon set, not a directory.

## Window manager

- **Icon sets:** a theme names a set of icons that overrides the defaults
  one by one. RISC-OS has its own set.
- **Writable validation:** rules limit what a field accepts, and can hide
  its text. Numeric fields take digits only.
- **Focus:** a transient dialogue with a writable takes the input focus, and
  gives it back when it hides.
- **Save As:** one dialogue serves every Save As handle.
- **Fonts:** italic and bold italic slots, and font menus with a submenu of
  sizes.
- **Text pointer:** the pointer becomes a caret over text windows.
- **Ordered grids:** a drag moves the whole selection and shows where it
  will land.
- **Drags:** a dragged bitmap casts a shadow.
- **Zoom keys:** keys 1 to 9 set the zoom in the image tasks.

## Tasks

- **Painting:** soft selections with a mask editor. Drawing goes through
  DPTLib's paint operations. A new image's background can be black, white
  or transparent.
- **Effecting:** a mask limits where the effect stack applies.
- **Texturing:** Stripes, Dots and Bricks generators, and eight more
  presets.
- **Orbing:** six presets.
- **Lettering:** round and italic nibs, an Italic transform, and glyphs that
  drag between faces.
- **Jottings:** each note chooses its font family.
- **Filing and AppsFiler:** the RISC OS Filer's keys, and a Shift
  double-click closes an open viewer. AppsFiler gains Filing's window menu.
- **Sofa:** Reversals, Easing and Move light.
- **Task manager:** system tasks and apps under separate headings, and a
  Screen row.
- **Menus:** more tasks follow the menu standard.
- **RISC-OS theme:** the RISC-OS-SystemTall font.
