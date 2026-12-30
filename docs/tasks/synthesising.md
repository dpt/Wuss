# [Wuss](https://github.com/dpt/Wuss) > synthesising

Synthesising makes a texture that looks like a sample image, in the `wuss`
app. The texture can be larger than the sample and it always tiles, even if
the sample does not.

The source is `apps/wuss/tasks/synthesising/synthesising.c`. The synthesis is
DPTLib's `synth` (`framebuf/synth.h`).

## Using it

![Synthesising with a texture and its Neighbourhood menu open](../images/tasks/synthesising.png)

Drop an image on the Synthesising icon to open it. The texture forms in the
window, first as coarse blocks and then in finer ones. The window shows the
texture repeated twice each way, so that a seam would show. A small crosshair
marks each tile's top left corner. A SELECT drag moves the tiles.

Drop another image on the window to sample that one instead. The settings stay.

Samples that repeat a small motif work best: gravel, bark, cloth, brick or
leaves. A picture of one large thing does not. The sample must be at least 9
pixels each way.

Transparent pixels show over a checkerboard. The checkerboard is not part of
the saved image.

Every change to a setting starts again, apart from Dithering.

### Menu

- **Display ⇒**: **Dithering** picks Nearest, Bayer or Blue noise for a
  paletted screen. Blue noise is the default. It changes only the view, not
  the texture.
- **Reset origin**: puts the tiles back where they started. It is shaded when
  they are already there.
- **Save ⇒** (`F3`): saves one tile as a PNG, named `<image>-synth.png`.
  Drag the Save As icon to another task to send it the texture. An unfinished
  texture is finished first.
- **Size ⇒**: 64, 128, 256, 512 or 1024 pixels square. 256 is the default.
- **Neighbourhood ⇒**: how much around each pixel is compared, from 3 x 3 to
  9 x 9. 7 x 7 is the default. Larger keeps larger features and is slower.
- **Coherence ⇒**: None, Low, Medium or High. Low is the default. Higher copies
  larger pieces of the sample whole.
- **Passes ⇒**: 1, 2, 4, 8 or 16. 4 is the default. More hides more of the
  joins and is slower.
- **Randomise** (`^R`): makes another texture with the same settings.
- **Reset** (`R`): puts the neighbourhood, coherence, passes and seed back as they
  started. The size and origin stay.

## Internals

A sample with a side longer than 256 pixels is reduced until that side is 256,
but its shorter side is not taken below 48. The features of a large photograph
would otherwise be too big for the neighbourhood.

The task does a fixed amount of work on each idle event, so the desktop stays
responsive. It then redraws only the rows that changed, in each tile on show.
