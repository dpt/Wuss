# [Wuss](https://github.com/dpt/Wuss) > effecting

Effecting runs a stack of bitmap effects over a PNG or JPEG image in the
`wuss` app. Every change applies again at once. A mask can limit where the
effects reach.

The sources are:

- `apps/wuss/tasks/effecting/effecting.c`: the image window, the menu and
  files.
- `apps/wuss/tasks/common/effectstack.c`: the effect stack window and its
  edit dialogues. Texturing's Effects nodes use it too.
- `apps/wuss/tasks/common/maskedit.c`: the mask toolbars. See
  [maskedit](maskedit.md).
- `apps/wuss/tasks/common/histview.c`: the Histogram window.

The effects themselves are in DPTLib's `framebuf/effects.h`.

## Using it

![Effecting with a Tone effect in the stack and its settings open](../images/tasks/effecting.png)

Drop an image on the Effecting icon to open it. The image window and the
effect stack window open together. Drop another image on the image window
to work on that one instead. The stack stays, and runs over the new image.

SELECT on the image toggles between the result and the original. Any change
to the stack shows the result again.

The title has a star while the result has unsaved changes. A change to the
stack, its settings, the level or the mask sets it. Saving clears it. So does
emptying the stack, if that gives back the image as loaded or last saved.
Closing a starred image window asks Discard, Cancel or Save. So does quitting,
with Discard or Cancel. Save writes over the PNG that the result was last saved
as. If there is none, it opens Save As. It never writes over the original image
by itself.

A new image dropped on the window replaces the old one without asking.

### The effect stack window

The window lists the effects, top to bottom, in the order they run. Under
the list is a pane:

- **Add** opens a menu of effects: Clear, Tone, Grey, Blur, Sharpen, Expand,
  Equalise, Hue, Invert, Median, Erode, Dilate and Edges. The pick goes on the
  end of the stack.
- **Edit** opens the settings of the selected effect. These have settings:
  Clear (a colour), Tone (a tone map), Blur (Box or Gaussian, and an amount),
  Hue (a turn in degrees, saturation and lightness), Median, Erode and Dilate
  (a radius) and Edges (a strength). Edit is shaded unless one such effect is
  selected.
- **Delete** removes the selected effects.
- **Level** (-100% to 200%) mixes the result with the original. 100% is the
  stack's own result, 0% is the original and values beyond extrapolate. A
  level change does not run the stack again.
- **Reset** empties the stack.
- **Apply** makes the result the new original and empties the stack.

Level, Reset and Apply are shaded while the stack is empty.

| Key      | Does                                  |
|----------|---------------------------------------|
| `Delete` | Deletes the selected effects          |
| `Return` | Applies the stack                     |
| `Escape` | Resets the stack                      |

### Menu

- **Save ⇒** (`F3`): saves the result as a PNG, named
  `<image>-effects.png`. Drag the Save As icon to another task to send it
  the result as an image, which does not count as saving. After a save, the
  title and Save As show the saved file.
- **Undo** (`F8`): goes back to the stack before the last add, delete, move,
  Mutate, Randomise or Reset. A second Undo returns to the newer stack. A
  change of settings or level has no undo of its own. Apply clears the undo.
- **Histogram**: opens a histogram of the result. It shows Luma, Red, Green
  or Blue, and can be cumulative.
- **Display ⇒**: **Dithering** picks Nearest, Bayer or Blue noise for a
  paletted screen. Blue noise is the default. **Scale view** sets the zoom,
  and **Fit to screen** and **Fit to window** fit the image to the screen or
  its window.
- **Mask ⇒**: **Edit mask** (`T`), **Save mask ⇒** and **Clear mask**. See
  [maskedit](maskedit.md).
- **Mutate** (`M`): moves the settings of every effect in the stack a little.
  It is shaded when no effect has settings.
- **Randomise** (`Ctrl-R`): replaces the stack with two to four different
  effects at random settings. It never picks Clear, which would hide the image.
- **Reset** (`R`): empties the stack, as the pane's Reset does.

`+` or `=` zooms in and `-` zooms out, through 25% to 6400%. `1` to `9` set
the zoom to 100% to 900%. Ctrl and the wheel zoom too. A zoom
keeps the point under the pointer in place.

## Internals

`effectstack_run` runs each effect into a chain bitmap, then blends the
chain with the source by the level through `effects_blend_extrapolate`. A
mask then blends that with the source through `effects_blend_mask`. A level
drag only blends, so it stays quick on a long stack.

`effectstack_apply_element`, in `effectstack-apply.c`, runs one effect. When
the stack's `wrap` is set, as Texturing does, it gives the bitmap a border of
its own opposite edges before an effect that looks at nearby pixels, then crops
the result.

A new image resets the mask, as a mask belongs to one image.

Closing the image window closes the stack and histogram windows and the mask toolbars too,
so the task frees the instance.

Every Effecting window shares one Scale view dialogue. The window that last
opened its menu owns it.
