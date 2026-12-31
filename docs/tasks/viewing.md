# [Wuss](https://github.com/dpt/Wuss) > viewing

Viewing shows PNG, JPEG and GIF images, and ZX Spectrum screenshots
(`.scr`), in the `wuss` app. Animated GIFs play and loop. An image can sit
on a stage (a page with a border and a shadow), or it can tile the window
edge to edge.

The source is `apps/wuss/tasks/viewing/viewing.c`. DPTLib's `geom/stage.h`
lays out the stage.

## Using it

![Viewing showing an image on its stage](../images/tasks/viewing.png)

Drop an image on the Viewing icon to open it in a new window. Viewing is
the only task that opens image files, so a double-click on an image in
Filing opens it here. The window fits the image. Drop another image on the
window to show that one in its place. Viewing does not acknowledge a file
that does not load.

A double-click also opens a ZX Spectrum screenshot named `.scr`. Drop one with
any other name on the icon or on a window. Its flashing cells flash.

Images with transparent pixels show over a checkerboard. Drag the image to
scroll the window.

### Keys

| Key                     | Does                                              |
|-------------------------|---------------------------------------------------|
| `Space` / `Shift-Space` | Shows the next or previous image in the directory |
| `P`                     | Pauses or resumes an image that moves             |
| `+` or `=` / `-`        | Zooms in or out, through 25% to 6400%             |
| `1`-`9`                 | Zooms to 100% to 900%                             |
| `Ctrl`-wheel            | Zooms in or out                                   |
| `Shift`-wheel           | Scrolls sideways                                  |
| Arrows                  | Scroll by 20 pixels                               |
| `Page Up` / `Page Down` | Scroll by a window                                |
| `Home` / `End`          | Go to the top left or the bottom                  |

`Space` goes through the directory in leafname order. It wraps at either
end and skips files that do not load. A zoom keeps the point under the pointer
in place, or the centre if the pointer is outside the image. Zoom does nothing while the image is
tiled.

### Menu

- **Info ⇒**: the image's name, format, dimensions, transparency, file size
  and memory use.
- **Display ⇒**: **Dithering** sets how the image is drawn on a paletted
  screen: Nearest, Bayer or Blue noise. Blue noise is the default. **Scale
  view** sets the zoom. **Fit to screen** scales the image to fit the screen.
  **Fit to window** scales it to fit the window as it is now.
- **Colours ⇒**: the stage's **Pasteboard**, **Paper**, **Shadow** and
  **Border** colours.
- **Stage**: draws the stage behind the image. When it is off, a plain band
  of the paper colour surrounds the image. Stage is on at first.
- **Tile**: repeats the image over a window the size of the screen. Drag
  with SELECT to move the tiles.
- **Reset origin**: puts the tiles back where they started.
- **Pause**: holds an animated GIF on the frame it shows, or stops the flashing
  of a ZX Spectrum screenshot. Each window pauses on its own, and the next
  image shown in it starts unpaused.

The menu shades **Stage**, **Scale view**, **Fit to screen** and **Fit to
window** while the image is tiled, and **Reset origin** while it is not. It
shades **Pause** when the image does not move.

## Internals

An animated GIF loads through `bitmap_anim_load_gif`. Each idle tick steps
it on once its frame's delay is up. Any other image loads with
`bitmap_load_deep` as `rgba8888`.

A file that none of these load, but that is exactly 6912 bytes long, loads as
a ZX Spectrum screenshot through `zxscreen_load`
(`apps/wuss/tasks/common/zxscreen.c`), which Painting shares. This works only
in builds that fetch ZXGame (see [painting](painting.md)). `Space` tries only
the screenshots named `.scr`, which have the file type
`filetype_RISCOS_ZXSCREEN`.

If any cell of a screenshot flashes, `zxscreen_load` also gives a second
bitmap with the ink and paper of those cells swapped. The idle tick swaps the
two every 320ms, which is the Spectrum's 16 frames at 50Hz.

The menu is built from a descriptor string on each open. `viewing_menu_update`
sets its ticks and shading, then and after each change. Its **Display** and **Colours** rows then point at submenus that
the task built once. They are marked `wuss_MENU_ITEM_BORROWED_SUBMENU`, so
`wuss_menu_destroy` leaves them alone.

Every Viewing window shares one Scale view dialogue. The window that last
opened its menu owns the dialogue.

Fit to screen assumes that the stage's margins do not change with the scale.
