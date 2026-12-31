# Wuss 0.32.0

Unreleased. Changes since 0.31.0; see `CHANGELOG.md` for the full list.

## Breaking

- Wuss needs a DPTLib newer than 0.15.0.
- Greebling's Random palettes key moves from `R` to `P`, as `R` is now Reset.

## Window manager

- **Pointers:** the pointer shows what a click or drag does, with new resize,
  crosshair, pointing hand, no entry, eyedropper and copy shapes. A task sets
  the shape for its window with `wuss_window_set_pointer`.
- **Dragging:** the wheel scrolls a window during a drag. Sliders and icon drags
  keep up with a fast pointer.
- **Overlays:** `wuss_window_set_overlay` keeps something in the corner of a
  window while its content scrolls.
- **Node view:** nodes can snap to a grid and avoid each other, and a legend
  names the types of link.
- **Save as:** `wuss_saveas_is_unsafe` tells a task that a save went to a scrap
  file, so the document stays marked as unsaved.
- **Font menu:** can list only the monospaced fonts.

## New tasks

- **Bordering:** makes the edge and corner tiles between two textures.
- **Extracting:** cuts a tile out of a photograph, corrects its perspective,
  evens its light and hides the seams.
- **Synthesising:** makes a tiling texture from a sample image.
- **Sparking:** makes looping particle animations and saves them as GIFs.
- **Flowing:** a toy fluid simulation drawn in characters or pixels.

## Tasks

- **Texturing:** saves and loads its node graphs. New generators are Scatter,
  Tiles, Turbulence, Water and Scratches. New nodes are Curve, Relief, Warp,
  Move, Caustics, Seamless, Normals, Erosion, Wind, Regions and Expression.
  Nodes can be duplicated and muted.
- **Effects:** Effecting and Texturing gain Hue, Invert, Median, Erode, Dilate
  and Edges.
- **Effecting:** Randomise, Mutate, Reset and Undo for the effect stack. It asks
  before unsaved changes are lost.
- **Dithering:** the painted mask scales the strength of the dither, and K-means
  refines a computed palette.
- **Orbing:** bump-mapped textures and faster shading.
- **Resizing:** zooms the view without resizing the image.
- **Viewing:** Pause holds an animation.
- **Filing:** Refresh, and drops from the Pinboard and on the icon bar icon.
- **Pinboard:** Open with lists the apps that open the selected files.
- **Hexing:** a choice of monospaced font.
- **Lettering:** the grids scroll while a glyph is dragged.
- **Reading and Lettering:** sliders set the letter and word spacing.
- **Toys and visuals:** Doughnut, Fireworks, Oscillating and Sofa have a speed
  control.
- **Apps:** a Textures folder holds Texturing, Bordering, Extracting and
  Synthesising.
- **Menus:** task menus follow one standard order, with the same labels
  throughout.

## Builds

- **Size:** new build settings cut about 20% from the executable in the macOS
  bundle.
