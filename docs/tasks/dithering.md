# [Wuss](https://github.com/dpt/Wuss) > dithering

Dithering reduces an image to a small palette in the `wuss` app. It offers
ordered and error-diffusion methods, palettes computed from the image or
fixed ones, and a split view that compares the result with the original.
Every change dithers the image again at once.

The source is `apps/wuss/tasks/dithering/dithering.c`. The dithers come from
DPTLib's `framebuf/dither.h`. The computed palettes come from
`framebuf/octree.h` and `framebuf/wu.h`.

## Using it

![Dithering with a dithered colour gradient and its menu open](../images/tasks/dithering.png)

Drop a PNG or JPEG on the Dithering icon to open it in a new window. Drop
another image on the window to replace the one shown.

The window starts with Floyd-Steinberg, serpentine, at full strength, to a
16-colour Octree palette.

- Click the image to show the original. Click again to show the dither.
  "(Dither disabled)" shows over the original.
- `+` or `=` zooms in and `-` zooms out, through 25% to 6400%. `1` to `9` set
  the zoom to 100% to 900%. Ctrl and the wheel zoom too. A zoom
  keeps the point under the pointer in place.

In a paletted screen mode the screen may not be able to show the dither's
colours. Then "(Screen mode can't show this palette)" shows over the image.

### Menu

- **Save ⇒** (`F3`): saves the dither as a PNG.
- **Display ⇒**: **Dithering** sets how the result is drawn on a paletted
  screen: Nearest, Bayer or Blue noise. **Scale view**, **Fit to screen**
  and **Fit to window** set the zoom. None changes the dither itself.
- **Compare**: splits the view. The original is to the left of the split
  and the dither to the right. The split follows the pointer.
- **Palette ⇒**:
  - **Computed ⇒**: **Octree** or **Wu**, built from the image. **Colours**
    sets their size, from 2 to 256. Each doubling gets the same slider
    travel. **Mask ⇒** limits the area they are built from (see
    [Palette mask](#palette-mask)).
  - **Fixed ⇒**: **Desktop** (the desktop palette), **Current** (the screen
    mode's own palette) and one submenu per palette size, from the `*.hex`
    files in `resources/palettes`.
  - **Show palette**: opens or closes the Target palette window.
- **Method ⇒**:
  - **Nearest**: no dither. Each pixel takes the nearest colour.
  - **Ordered ⇒**: Clustered dot, Random, Bayer 2x2, 4x4, 8x8 and 16x16,
    Blue noise, Knoll and Yliluoma.
  - **Error diffusion ⇒**: **Serpentine**, then Floyd-Steinberg,
    Jarvis-Judice-Ninke, Stucki, Atkinson, Burkes, Sierra, Sierra Two-Row,
    Sierra Lite, Fan, Shiau-Fan, Riemersma, Ostromoukhov and Zhou-Fang.
  - **Linear light**: dithers in linear light. It applies to both families.
- **Strength**: a slider from 0% to 100%.
- **Pause** (`Space`): stops the strength animation. When it is off, the
  strength bounces between 0% and 100%, one step each idle tick. Pause is on
  at first.

The menu shades **Colours** and **Mask** unless Octree or Wu is in use. It shades
**Current** in a direct-colour mode. It shades **Serpentine** for the
ordered methods and Riemersma, which do not work in rows.

A palette's tick shows on its own row and on each row that leads to it. A
method's tick shows on its row and on its family's row.

### Palette mask

A mask picks the area of the image that Octree and Wu consider. Use it to
spend the palette on the part that matters, such as a face. The dither still
covers the whole image.

**Palette ⇒ Computed ⇒ Mask ⇒** has:

- **Edit mask** (`T`): shows or removes the mask toolbars. While they are up,
  the pointer paints the mask on the image, and a red tint shows the area left
  out. A click does not show the original, and the Compare split stays still.
- **Save mask ⇒**: saves the mask as a greyscale PNG.
- **Clear mask**: drops the mask, so that the whole image counts.

There is no mask until the first edit, which starts from the whole image. To
pick out a small area, click **None** in the pane, then paint the area. The
palette is built again when each edit ends. A pixel counts if its level is at
least half. If no pixel counts, the whole image does. A new image drops the
mask. See [maskedit.md](maskedit.md) for the tools.

### Target palette

**Show palette** opens a window of swatches for the palette that the last
dither used. Click a swatch to select it. Double-click a swatch to edit it
in a colour picker. The image dithers again as the colour changes. An edit
lasts until something builds a new palette, such as a pick from **Palette**.
A change of method keeps the palette and its edits.

## Internals

A change of method, Serpentine, Linear light or strength keeps the last
palette. When the image size is the same, the dither goes into the last
result with `dither_bitmap_into`, with no new allocation. A change of
palette builds a new one and dithers with `dither_bitmap`. The hourglass
shows during a dither, but not during the strength animation's dithers.

The task sorts a computed palette before use: greys first, then by hue in 30
degree bands, and by luma within each band. The Target palette window and the
saved PNG show this order.

For a masked palette, the task copies the pixels that count into a one-row
bitmap and gives that to the quantiser. Starting or ending a mask edit keeps
the palette and its edits.

The Current palette sends no event when the screen mode or its palette
changes. So on each idle tick the task compares its palette with the
screen's, and dithers again if they differ. An edited palette differs on
purpose and is not compared.

The screen warning checks each target colour against its nearest screen
palette entry. A miss of more than `DITHERING_SCREEN_TOLERANCE` (32) in any
channel shows the warning. This is a plain RGB distance, not a perceptual
one.
