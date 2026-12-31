# [Wuss](https://github.com/dpt/Wuss) > resizing

Resizing resamples a PNG or JPEG image to a new size in the `wuss` app. It
offers ten resampling methods, so that you can compare them on the same
image.

The source is `apps/wuss/tasks/resizing/resizing.c`. The resampling is
DPTLib's `bitmap_resize` (`framebuf/bitmap.h`).

## Using it

![Resizing with an image resized to 200% and its Method menu open](../images/tasks/resizing.png)

Drop an image on the Resizing icon to open it. The window fits the resized
image. Drop another image on the window to resize that one instead. The
method and scale stay.

Images with transparent pixels show over a checkerboard. The checkerboard is
not part of the saved image. Drag the image to scroll the window.

Every change to the method, scale or linear light resamples the image at
once. If a resample fails, the window shows the original image.

### Zoom

Press `+` or `-` to zoom in or out. Press `1` to `9` for 100% to 900%. Hold
Ctrl and turn the wheel to zoom at the pointer. The title shows the zoom. The
zoom changes only the view. To change the image, use the **Scale** submenu.

### Menu

- **Save ⇒** (`F3`): saves the resized image as a PNG, named
  `<image>-resized.png`. Drag the Save As icon to another task to send it
  the resized image.
- **Display ⇒**: **Dithering** picks Nearest, Bayer or Blue noise for a
  paletted screen. Blue noise is the default. **Scale view ⇒** opens a
  dialogue that sets the zoom. **Fit to screen** and **Fit to window** set
  the zoom to fit the screen, or the window as it is now. All of these change
  only the view, not the resized image.
- **Method ⇒**: Nearest, Bilinear, Box, B-spline, Gaussian, Hermite,
  Mitchell, Catmull-Rom, Lanczos2 or Lanczos3. Lanczos3 is the default.
- **Scale ⇒**: 25%, 50%, 75%, 100%, 150%, 200%, 300% or 400%. 100% is the
  default. **Other ⇒** opens a dialogue that takes any whole percentage from
  1% to 9999%. **Other** is ticked when the scale is not one of the listed
  ones. **Fit to screen** and **Fit to window** resize the image to fit the
  screen, or its window as it is now. They also set the zoom to 100%.
- **Linear light**: blends the colours in linear light, not as stored sRGB.
  This stops edges going dark when the image shrinks. Nearest ignores it.
  It is on at first.

## Internals

The task keeps the loaded image as its source and resamples from it each
time. Repeated changes do not add up errors.

The new size is the source size times the scale, at least 1 pixel each way.
The scale is reduced, but never below 100%, if the longest side would exceed
16384 pixels. The dialogue then shows the scale used.

There are two dialogues, both the `wuss_scaleview` component: "Scale image"
sets the resize scale and "Scale view" sets the zoom. All Resizing windows
share one of each.
