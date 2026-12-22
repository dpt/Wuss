# [Wuss](https://github.com/dpt/Wuss) > [painting](painting.md) > Aseprite comparison

What Painting lacks as a pixel art tool, measured against
[Aseprite](https://www.aseprite.org/). Use it as a roadmap: the items are
ranked by how much pixel art needs them.

The "has now" list comes from Painting's code and `wuss-keys.md`, not a full
audit. The Aseprite side is from general knowledge, so check it before acting
on any item.

## What Painting has now

- **Tools:** pencil (any size and nozzle, pixel-perfect at 1 px), paintbrush (seven nozzles,
  runs dry), wobbly brush, eraser that leaves transparency, spray, line,
  rectangle, ellipse and path (each outline or filled), flood fill, gradient,
  colour pick and move or copy.
- **Selection:** rectangle, lasso and magic wand. Shift adds; Alt changes the
  mode. Also select all, invert, fill and clear.
- **Clipboard:** cut, copy and paste of pixels, shared by every canvas.
  Pasted pixels float until the canvas next changes.
- **Transform:** flip the whole canvas or the selection horizontally or
  vertically (Shift-H, Shift-V), or rotate it right, left (Shift-R,
  Shift-L) or by 180°. Nudge the selection with the arrow keys, 8 pixels
  with Shift. Crop to the selection, trim to the content, scale the
  whole canvas by 50%, 200%, 300% or 400%, and resize the canvas about its
  centre.
- **Shapes:** Shift constrains them (square, circle, 22.5° steps for the
  gradient). Ctrl draws them from the centre.
- **Colours:** foreground and background, a palette of up to 32 colours per
  canvas (add, edit, remove, `.hex` load and save) and the colour picker
  (ADJUST on a chip).
- **View:** zoom from 1% to 9999% (`+`/`-` steps from 25% to 6400%, `1`–`9`,
  Menu > View > Display > Scale view, or Fit to screen / Fit to window in
  Display), a pixel grid from 600%, and a user grid of 8, 16 or 32 pixels
  (Menu > View > Grid).
- **History:** 20 undo steps, with redo.
- **Drawing aids:** horizontal, vertical and diagonal symmetry, and a tiled
  mode that wraps drawing across the edges.
- **Layers:** up to 16 per canvas in a layers bar with thumbnails: add,
  delete, raise, lower, select, show or hide, and an opacity each. PNG save
  flattens them.
- **Other:** a stabiliser, PNG and JPEG load, PNG save, a New dialogue for
  canvas size and colour, and a choice of display dither.

## Done since the first comparison

- Pixel-perfect pencil, with a switch on the size bar.
- Pixel grid at high zoom.
- Zoom up to 64× (from 8×).
- Redo (F9).
- Cut, copy and paste of pixels (Ctrl-X, Ctrl-C, Ctrl-V).
- Flip and rotate of the whole canvas (Menu > Transform).
- Crop to selection and resize canvas (Menu > Transform).
- A palette per canvas, with add, edit and remove, and `.hex` load and save
  (Menu > Palette).
- Horizontal and vertical symmetry (size bar), and tiled mode
  (Menu > View > Tiled).
- Diagonal symmetry across either diagonal (size bar).
- Layers with visibility and opacity, in a layers bar.
- Pencil sizes and shapes: any size, stamping the paintbrush's nozzles.
- Flip and 90° rotate of the selection (Menu > Transform).
- Keys for flip and rotate, and nudging the selection with the arrow keys.
- Trim to the content (Menu > Transform).
- A user grid of 8, 16 or 32 pixels (Menu > View > Grid).
- Scale the canvas by a fixed factor (Menu > Transform > Scale).

## Missing, ranked by how much pixel art needs it

### 1. Core for pixel work

- **History list.** Redo exists, but there is no list of steps to jump
  between.
- **Transforms.** No free rotate and no scale of the selection. Each nudge
  is its own undo step.
- **Canvas operations.** Scale takes only the four fixed factors, with
  nearest neighbour: no free size and no smooth resampling. Resize anchors
  only at the centre.
- **User grid.** Only square sizes of 8, 16 and 32, laid from the top left.
  No offset, no other size and no snapping to it.

### 2. Palette

- **Palette editing.** You cannot reorder entries. The palette holds at most
  32 colours and lives only as long as the canvas.
- **Palette files.** Only `.hex` loads and saves. No GPL, PAL, ACT or Aseprite
  palette files.
- **Indexed colour mode.** Everything is RGBA. There is no mode where pixels
  hold palette indices, so recolouring a palette entry cannot update the art.
- **Palette shortcuts.** No keys to step through entries, and no ramps or
  shade generation.
- **Shading ink.** No ink that steps a pixel lighter or darker along a palette
  ramp.

### 3. Animation (Aseprite's main feature)

- No frames, timeline, onion skin, playback or frame timings.
- No tags or loops, and no export to a sprite sheet or animated GIF.

### 4. Layers

- Layers have visibility and opacity only: no blend modes, names, reference
  layer, groups, merge or duplicate. Opacity is set by a click on its bar,
  not a drag. Undo does not cover visibility or opacity changes.

### 5. Drawing aids

- **Symmetry.** Mirrors only about the canvas's centre. Aseprite moves the
  axis. The diagonals stay at 45°, so on a canvas that is not square some
  copies fall off the edge.
- **Tiled mode.** Fill does not flow round the edges, and there is no
  X-only or Y-only tiling.
- **Inks.** No ink modes at all, so no alpha compositing, lock alpha, shading
  or replace.
- **Contiguous option.** Fill and the wand cannot be switched to
  non-contiguous ("all matching pixels").
- **Dithered fills.** No ordered-dither gradients or pattern fills in the
  brush. The dither choice only affects the display.
- **Outline effect.** No one-click outline around a selection or layer.
- **Custom brushes.** You cannot make a brush from a selection.
- **Line options.** The line tool's Shift constrains to 45° only, with no 2:1
  or 3:1 pixel-perfect steps.

### 6. View

- **Preview window.** No second view at 1:1 while editing zoomed.
- **Navigation.** No space-to-pan or fit-to-sprite shortcut.
- **Background.** You cannot change the transparency checkerboard's size or
  colours.

### 7. File handling

- No native document format to keep layers and frames once those exist.
- No import or export for GIF, sprite sheets or per-frame PNGs.
- No export with a scale factor (for example ×4 for sharing).

## Suggested order

1. ~~Pixel grid, higher zoom, redo, pixel-perfect pencil.~~ Done.
2. ~~Clipboard for pixels~~ (done), ~~flip and rotate~~ (done, canvas and selection), ~~crop and resize canvas~~ (done).
3. ~~A palette per document with edit, load and save~~ (done, `.hex` only). Indexed mode later.
4. ~~Symmetry and tiled mode.~~ Done.
5. ~~Layers~~ (done, with opacity), then frames and animation. This is the
   large structural work: the document model changes from a stack of layers
   to a grid of cels.
