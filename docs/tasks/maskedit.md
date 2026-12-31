# [Wuss](https://github.com/dpt/Wuss) > maskedit

`maskedit` (`apps/wuss/tasks/common/maskedit.{c,h}`) is a set of three
toolbars that paint a mask over a task's image. A mask is a `pixelfmt_y8` bitmap of the
image's size: 255 lets the task's change through, 0 keeps the image as it
was. Effecting uses it to limit its effect stack. Dithering uses it to
scale the strength of the dither at each pixel, and to pick the area that a
computed palette is built from (see [dithering.md](dithering.md)). See
[ADR 4](../adr/0004-masks-are-y8-bitmaps.md) for why masks are y8 bitmaps.

## Using it

![The mask toolbars around an Effecting image, where a circular mask limits a Grey effect](../images/tasks/maskedit.png)

In Effecting, Menu > Mask has:

- **Edit mask** attaches the mask toolbars to the image window, or removes
  them. It is ticked while they are up.
- **Save mask ⇒** saves the mask as a greyscale PNG.
- **Clear mask** drops the mask, so that the effects reach every pixel.

Save mask and Clear mask are shaded while there is no mask. A new image drops
the mask. Apply and Reset keep it.

The tools are in one column, outside the left edge of the window. The Level and
Size sliders are in a pane at the top of the window, and the buttons are in a
pane at the bottom, with Feather's slider. Size shows only for the Brush and
the Eraser. The window grows to make room for the panes, and to at least their
width. It returns to its size when the edit ends. The window keeps its place
on the screen and in the window stack:

- Where the screen has no room for the window to grow, less of the image shows
  during the edit.
- If the tools fit only at the right edge of the window, they go there. If
  they fit at neither edge, they cover part of the left of the window.
- The window moves up only if it is too near the bottom of the screen to show
  the panes and a little of the image.

During the edit, the image shows a red tint where the mask is below
255, and the pointer paints the mask on the image. SELECT no longer toggles
the original. SELECT paints the **Level** (0 to 100%) and ADJUST paints 0.
The eraser does the opposite. There is no mask until the first edit, which
makes one of all 255.

The tools, from the top:

- **Brush** and **Eraser** paint round strokes of the **Size** (1 to 64).
- **Rectangle** and **Ellipse** fill the dragged box. They show the shape
  while the button is down.
- **Lasso** fills the freehand shape drawn, when you release the button.
- **Linear** and **Radial** replace the whole mask with a gradient from the
  painted level at the press to the other level at the release.
- **Fill** floods the joined pixels of the same level.

The buttons:

- **None** sets the whole mask to 0, and **All** to 255.
- **Invert** takes each level from 255.
- **Feather** blurs the mask by the radius on the slider beside it (2 to 48).
- **Undo** puts back the mask as it was before the last stroke or button.
  Press it again to redo.
- **Done** ends the edit, as Edit mask does. The mask stays.

To load a mask, drop a PNG or JPEG on a toolbar. Its luma becomes the mask,
resized to the image if the sizes differ.

## Using it from a task

Embed a `maskedit_t` and call `maskedit_init` with a callback. `maskedit`
calls it when an edit is complete: apply the mask again and redraw the image.
It also calls it when editing starts or ends. Mid-stroke it does not call it:
`maskedit` itself redraws only the part of the image window that changed.

- Call `maskedit_reset` with the image's size whenever the image changes.
  This drops the mask.
- Create the image window with `wuss_NO_BACKDROP`. Pass the size of the image
  as shown through `maskedit_fit` each time you fit the window to it. During
  an edit this keeps the window as wide as the panes.
- `maskedit_mask` gives the mask, or NULL if there is none. Pass it to
  `effectstack_run`, or blend with `effects_blend_mask`.
- In the image window's redraw, call `maskedit_draw` after drawing the image,
  at the same origin and scale, while `maskedit_editing` is true.
- Route the image window's `wuss_EVENT_MOUSE` to `maskedit_mouse` while
  editing, and every event to `maskedit_event` first. It handles the
  toolbars' icons and drops.
- Call `maskedit_destroy` on the image window's `wuss_EVENT_CLOSE`. Wuss closes
  the toolbars with their parent and sends no event for them.
- `maskedit_saveas` gives the Save As handle, to bind a menu row with
  `wuss_saveas_attach`.

The tools' images are in the `painting` section of the Wuss-wide icon pool,
`resources/wuss/iconpool/painting`. Painting's toolbox uses them too.

Painting does not use `maskedit`. Its own tools draw on its soft selection's
mask during a mask edit (see [painting.md](painting.md)).
