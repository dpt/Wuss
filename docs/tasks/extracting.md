# [Wuss](https://github.com/dpt/Wuss) > extracting

Extracting cuts a tile out of a photograph, such as one of a brick wall, in the
`wuss` app. It corrects the perspective, evens the light and makes the tile
join itself without a seam.

The source is `apps/wuss/tasks/extracting/extracting.c`. The tile comes from
DPTLib's `quadtile` (`framebuf/quadtile.h`).

## Using it

![Extracting with a patch of a wall marked and its tile](../images/tasks/extracting.png)

Drop a photograph on the Extracting icon to open it. An outline marks the patch
to cut. A second window shows the tile. A photograph dropped on the window
replaces the one there.

Drag with SELECT to change the patch:

- a corner handle moves that corner
- an edge handle moves the two corners of that edge
- anywhere else inside the patch moves all of it.

A corner stops where the patch would no longer have four sides that bulge
outwards.

Drag with ADJUST, or with SELECT outside the patch, to scroll the window.

Put the corners on four points that form a rectangle on the real surface, such
as the joints between bricks. The tile then has straight lines, even if the
photograph was taken at an angle. For the best join, make the patch a whole
number of bricks across and down.

### Menu

- **Save ⇒** (`F3`): saves the tile as a PNG, named `<photo>-tile.png`. Drag the
  Save As icon to another task to send it the tile.
- **Display ⇒**: the scale of the photograph and the **Dithering** for a
  paletted screen. They change only the view, not the tile. The keys `+`, `-`
  and `1` to `9` zoom, as does the wheel with Ctrl held.
- **Tile size ⇒**: 64, 128, 256, 512 or 1024 pixels square. 256 is the default.
- **Configuration ⇒**: **Even light** is how far to remove broad differences in
  brightness, such as a shadow across the wall. **Overlap** is how much of the
  tile, as a percentage, to mix with what lies just beyond its far side, which
  hides the seam. **Sharpness** makes the detail crisper.
- **Reset patch** (`R`): puts the patch back in the middle of the photograph.
- **Show tile**: opens the tile's window again after it is closed.
- **Shift tile**: shows the tile moved by half its size, so that its seams cross
  the middle of the window. The saved tile does not move.
