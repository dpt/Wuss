# [Wuss](https://github.com/dpt/Wuss) > bordering

Bordering makes the tiles that a tile map needs where one texture meets
another, such as grass that ends at sand, in the `wuss` app.

The source is `apps/wuss/tasks/bordering/bordering.c`. The tiles come from
DPTLib's `bordertiles` (`framebuf/bordertiles.h`).

## Using it

![Bordering with a sheet of tiles and its menu open](../images/tasks/bordering.png)

Drop an image on the Bordering icon to open it. This is the inner texture. Drop
another on the window for the outer texture. Until then the outer texture is
transparent. Each later drop replaces the outer texture. To replace the inner
one, choose Swap images, drop the image and choose Swap images again.

Use images that tile, such as those from Texturing or Synthesising. The joins
between tiles show if the images do not. An image that is not square is
stretched to fit.

Transparent pixels show over a checkerboard. The checkerboard is not part of
the saved image. Drag the sheet to scroll the window.

### The sheet

The sheet is 5 tiles across and 3 down.

- The left three columns are an island of the inner texture: four corners, four
  edges and a plain tile in the middle.
- The 2 x 2 block at the top right is a pond of the outer texture: the four
  inside corners.
- The last two tiles are plain: the inner texture, then the outer.

Tiles join without a seam wherever their sides match. This includes tiles from
two sheets, if both use the same textures, settings and seed.

### Menu

- **Save ⇒** (`F3`): saves the sheet as a PNG, named `<inner>-border.png`. Drag
  the Save As icon to another task to send it the sheet.
- **Display ⇒**: **Dithering** picks Nearest, Bayer or Blue noise for a
  paletted screen. Blue noise is the default. It changes only the view, not
  the sheet.
- **Tile size ⇒**: 32, 64, 128 or 256 pixels square. 128 is the default. The
  images are resized to fit.
- **Corners ⇒**: Round or Angled. Round is the default.
- **Configuration ⇒**: **Softness** is the width of the fade from one texture to
  the other, as a percentage of a tile. **Roughness** is how far the border
  wanders.
- **Swap images**: exchanges the inner and outer textures. It needs both.
- **Randomise** (`^R`): makes another rough border with the same settings.
- **Reset** (`R`): puts the corners, configuration and seed back as they started.
  The textures and tile size stay.
