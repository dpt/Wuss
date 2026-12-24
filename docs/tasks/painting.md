# [Wuss](https://github.com/dpt/Wuss) > painting

Painting is a basic painting task in the `wuss` app. It also shows how a task
draws into its own bitmap, captures the mouse during a stroke and saves and
loads PNG files.

The sources are in `apps/wuss/tasks/painting/`:

- `painting-doc.c`: the canvas, the drawing operations and undo. It has no
  wuss dependency, so `paintingdoc_test` runs headless.
- `painting.c`: the windows, the toolbox and input.
- `painting-new.c`: the New dialogue.

## Using it

![Painting with a duck sprite at 800%, the toolbox, the colours and the layers bar](../images/tasks/painting.png)

Run `wuss -t Painting` (or pick Painting from the app's icon bar) and click the
icon. The New dialogue opens above the icon bar. Menu > New... on the icon
bar opens the same dialogue.

- **Width** and **Height** are 1 to 2048 pixels, starting at 640 x 480. When
  you click Create, Painting clamps a value that is out of range.
- **Colours** sets the colour depth. It comes before **Background**.
- **Background** is a row of three swatches: black, white and
  transparent, shown as a checkerboard. It starts on white. The pen starts
  in black or white, whichever shows on it.
- **Create** opens two windows: the canvas and a toolbox. ADJUST-click Create
  keeps the dialogue open, so you can open several canvases in a row.
  **Cancel** closes the dialogue.

Closing the canvas closes the toolbox and ends that instance. Each Create
makes an instance of its own.

- **SELECT** paints with the foreground colour, **ADJUST** with the
  background colour. Clicking a swatch in the option bar sets the foreground
  (SELECT) or the background (ADJUST). SELECT also selects the swatch.
- Each canvas has its own palette of up to 32 colours, which starts as the
  desktop's. Past 16 the swatches wrap to a second row. Menu > Palette has:
  - Add foreground. If the palette already holds the colour, it selects that
    colour instead.
  - Edit colour: the colour picker on the selected swatch.
  - Remove colour.
  - Desktop palette: start again from the desktop's palette.
  - Load palette: the palettes in `resources/wuss-tasks/palettes`, the
    Palette task's set, in a submenu per number of colours, as in
    Dithering. Painting keeps the first 32 colours of a longer palette.
  - Save palette, which writes a `.hex` file.

  Drop a `.hex` file on the canvas to load it as the palette.
- Tools: brush, wobbly brush, eraser (wipes to transparent), line, rect,
  filled rect, flood fill, spray, select (rectangle), ellipse select, lasso,
  magic wand and colour picker. Press `B` `K` `E` `L` `R` `X` `F` `P` `S`
  `Q` `O` `W` or `I` to
  pick one. Other keys pass on to the app's
  hotkeys. The toolbox groups its buttons: selection tools at the top, then
  painting tools, then shapes, each outline beside its filled form. The
  slider sets the width, 1 to 32 pixels. For spray it sets the
  radius (3 pixels per unit).
- The wobbly brush draws an inked line in the manner of Ellis Nadler's
  drawings. The two edges of the line wander in and out on their own,
  swelling slowly and jittering finely. Each stroke wobbles differently.
- The paintbrush's **Dry** slider makes each stroke run out of paint. At 0%
  (the default) it never does. Above that, the stroke stays solid for the
  first half of its paint. Then it misses more and more pixels, like a dry
  brush, until it paints nothing. Higher settings run dry sooner: at 100% a
  stroke lasts about 40 pixels. Each new stroke starts with a full brush.
  The paint pot after the slider drains as a stroke uses its paint. It shows
  empty when the stroke runs dry. It fills again when the next stroke
  starts.
- The colour picker takes the foreground (SELECT) or the background
  (ADJUST) colour from the canvas pixel clicked.
- Spray scatters dots in a disc round the pointer. Dots build up while you
  hold the button still.
- Select, ellipse select and lasso make a selection, shown with marching
  ants. Ellipse select takes the ellipse that fits the dragged box. The new
  selection replaces the old one. Hold Shift to add the new area to the
  selection instead, or Alt to take it away. A click without a drag drops
  the selection (with Shift or Alt it does nothing). Every drawing tool
  only changes selected pixels.
- The magic wand selects the pixels joined to the one clicked whose every
  channel is close to its colour. The slider sets how close: 1 takes exact
  matches only, and each step above adds 8 to the tolerance. Shift and Alt
  add and take away, as for select and lasso.
- Menu > Selection has Select all, Clear selection and Invert. `Esc` also
  clears the selection. Menu > Edit has Fill (`F`) and Clear (`Delete`).
  Fill paints the selected pixels with the foreground colour. Clear paints
  them with the background colour. Each is one undo step. The menu shades
  Clear selection, Fill, Clear, Undo and Redo when they do not apply. It
  updates them while it stays open. With nothing selected, `F` picks the
  Fill tool instead.
- Menu > Selection > Hard and Soft pick the selection mode. A soft
  selection has a mask: drawing blends through it, so a pixel at half level
  takes half of each change. Feather blurs the selection's edge by its
  radius (default 4) and makes the selection soft. Moving or transforming
  the selection makes it hard first.
- Edit mask (`T`) starts a mask edit: every drawing tool paints the mask in
  grey, white selecting and black not. A red tint shows the unselected
  part. `T` or `Esc` ends it, and the selection becomes the mask's pixels
  at half level and over.
- Menu > Channels has Red, Green, Blue and Alpha, all ticked to begin with.
  Untick a channel to protect it: the drawing tools, Fill and Clear then
  leave that channel as it was. For example, tick only Alpha and paint with
  the eraser to cut a hole without changing the colours under it. Moves,
  pastes and transforms change every channel.
- Line and rect show a rubber band while the button is down. They draw into
  the canvas when you release the button.
- The gradient fills the selection, or the whole canvas, from the
  foreground colour at the drag's start to the background colour at its
  end. ADJUST runs it the other way. The **Shape** pop-up on its size bar
  picks Linear, Radial (circles), Conic (a sweep round the start) or Square
  (diamonds, dragged diagonally). Tick **Reflected** to run the colours out
  and back again before the drag's end. Tick **Ramp** to run it through many
  colours instead. **Edit** opens the ramp editor. The ramp
  starts from the foreground to the background colour. The editor's
  **Blend** pop-up picks the colour model the ramp's stops blend through:
  RGB, Linear RGB (linear light, brighter in the middle), HSV or HSL (round
  the hue wheel the shorter way) or OKLab (even perceived steps). Tick **Tone** to
  bend the colours' spacing per channel with the effects' tone curve. Its
  **Edit** pops up the tone editor and ticks Tone.
- Shift squares a rect or ellipse. Ctrl draws it out from its centre. Some
  diameters (9, 10, 11, 13 and 14 pixels) draw looking like hexagons. Tick
  **Nice circles** on the ellipse tools' size bar to snap a Shift-squared
  ellipse away from those diameters, to the nearest one that does not.
- The pencil draws pixel-perfect lines one pixel wide. Where a stroke turns
  a corner, it leaves an L of three pixels. The pencil puts the corner pixel
  back, so freehand diagonals stay one pixel thin. Untick **Pixel-perfect**
  on the size bar to keep every pixel. Raise its **Size** and it stamps the
  paintbrush's nozzle instead, in paint that never runs dry. The pencil keeps
  its own size, starting at 1. The other tools share theirs.
- `F8` or Menu > Edit > Undo steps back, and `F9` or Menu > Edit > Redo
  steps forward again. There are 20 levels. A new edit drops the steps left to redo.
- Menu > Transform flips the whole canvas horizontally or vertically, or
  rotates it right, left or by 180°. Rotating right or left swaps the
  canvas's width and height. Undo puts the old size back. With a selection
  it flips or rotates the selected pixels instead, about the centre of the
  selection's bounds, leaving the background colour where they were. They
  float, as pasted pixels do, so further flips and turns join the same undo
  step.
  Crop to selection cuts the canvas down to the selection's bounds. Canvas
  size opens a dialogue that grows or shrinks the canvas about its centre,
  filling any new area with the chosen background.
- The size bar's four Symmetry buttons mirror drawing about the canvas's
  centre. The first copies it left to right and the second top to bottom.
  The third mirrors it across the diagonal from top left to bottom right,
  and the fourth across the diagonal from bottom left to top right. The
  diagonals pass through the centre at 45 degrees, so on a canvas that is
  not square some copies fall off the edge. Both axes make four copies, as
  do both diagonals. An axis and a diagonal together make eight. Menu >
  View > Tiled shows the canvas with
  a copy on every side. Drawing that runs over an edge continues from the
  far side, so the tiles join with no seam. Symmetry and Tiled apply to the
  freehand tools, spray, line, shapes, paths and fill, each drawing as one
  undo step. The gradient and the selection tools ignore them, and a fill
  stops at the canvas's edge.
- The view zooms from 1% to 9999% (`+` and `-` step between 25% and 6400%,
  `1` to `9` set 100% to 900%, Menu > View > Display > Scale view sets any
  percentage, and Fit to screen / Fit to window sit directly in Display).
  Ctrl and the wheel zoom too. A zoom keeps the point under the pointer in place.
  From 600% up a grey grid outlines each canvas pixel. Hold Space and drag
  with SELECT to pan the view.
- The layers bar on the canvas's right edge lists the layers, the top one
  first. Its buttons add a layer above the current one, delete the current
  one, and raise or lower it. In a layer's row, click the box to show or hide
  it, the bar to set its opacity, or elsewhere to make it current. Drawing
  goes on the current layer. Transforms and resizes act on every layer.
  Menu > View hides or shows each bar: the toolbox, size bar, option bar
  and layers bar. Menu > View > Display picks the dithering and the zoom.
- Menu > Save (`F3`) opens the Save As dialogue. The PNG holds the layers
  flattened.
- Drop a PNG, JPEG, GIF or ZX Spectrum screenshot (`.scr`) on the canvas
  window or on the Painting icon to load it.

## The canvas

The canvas is a `bgrx8888` bitmap of the size and colour the New dialogue
asks for. The window shows up to 400 x 300 of it and scrolls. Drawing is
opaque and hard-edged. There is no alpha channel because `screen_t` has no
span table for the alpha formats, so drawing straight onto one asserts.

The canvas is a stack of up to 16 layers of that size, each with a visibility
and an opacity. `paintingdoc_bitmap` returns them composited. It keeps a
cache and recomposites only the stale parts. With one visible opaque layer it
returns that layer. The operations draw on the current layer.

Every operation in `painting-doc.h` takes canvas pixels and returns the box it
may have changed. The task passes that box to `wuss_window_invalidate`.

The selection is a `geom/region.h` region (`paintingdoc_select_*`). The lasso
fills its polygon with the even-odd rule, the wand uses `region_from_flood`
and Invert uses `region_invert`. Adding and taking away use `region_union`
and `region_subtract`.
`paintingdoc_selection_outline` gives the boundary boxes that the ants draw.

A soft selection adds a `pixelfmt_y8` mask (`paintingdoc_mask`). Each
operation keeps the pixels it is about to change, draws, then blends old and
new through the mask with DPTLib's `effects_blend_mask`. A mask edit points
the document's screen at the mask instead of the current layer, so every
tool draws on it through `framebuf/paint.h`. See
[ADR 4](../adr/0004-masks-are-y8-bitmaps.md).

Undo keeps RLE-compressed copies of the current layer, or of every layer for
a step that adds, deletes, moves, transforms or resizes them. A stroke takes one
`paintingdoc_checkpoint` when the button goes down. `paintingdoc_rect` and
`paintingdoc_fill` take their own. Symmetry repeats an operation with mirrored
or shifted points inside `paintingdoc_hold`, so only the first copy takes its
checkpoint.

## Loading

`paintingdoc_load` replaces the canvas with a PNG or JPEG and resizes it to
the image. It drops the undo steps, as a saved step cannot apply to a canvas
of another size. It composites an image with an alpha channel over white. It
converts a paletted image to `bgrx8888`, which loses any palette
transparency. On failure the canvas stays as it was.

A file that is no PNG, JPEG or GIF but is exactly 6912 bytes long loads as a
ZX Spectrum screenshot: a 256 x 192 dump of the screen memory, bitmap then
attributes. The format has no signature, so the length is the only test. ZXGame's
virtual Spectrum converts it, so this works only in builds that fetch ZXGame
(not RISC OS, WebAssembly or MSVC). Flashing cells show their unflashed state.

Painting tries a dropped file that is not an image as a `.hex` palette, with
`palettes_load_hex`. The contents decide, not the name, as RISC OS has no
extensions.

## Open points

- There is no dirty tracking: closing the canvas never asks to save.
- The pointer is the same over the canvas and the toolbox. A per-window
  pointer shape would let the canvas show a crosshair.
