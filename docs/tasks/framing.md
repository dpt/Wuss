# [Wuss](https://github.com/dpt/Wuss) > framing

Framing arranges images on a page in the `wuss` app. It can align images,
space them out and put frames and shadows on them. Save writes the page as a
PNG.

The sources are in `apps/wuss/tasks/framing/`:

- `framing.c`: the task.
- `framing-arrange.c`: the Arrange dialogue, the arranging and the snap to
  the grid.
- `framing-frame.c`: draws the frames and shadows.
- `framing-history.c`: undo and redo.

## Using it

![A Framing page with three images in gilt frames](../images/tasks/framing.png)

Run `wuss -t Framing` (or pick Framing from the Apps folder). Each window is a
new page, at first 640 x 480 pixels. Drop PNG, JPEG or GIF files on the window
to add them. Each image keeps its own size and goes in front of the others,
centred where you drop it. Images that land on the same point step down and to
the right by 16 pixels.

An image can overhang the page. At least 16 pixels of it, or all of a smaller
image, stay on the page so that you can reach it.

### Selecting

A red outline shows each selected image, even if another image covers it.

- Click SELECT on an image to select only that image. If it is already
  selected, the selection stays as it is.
- Click ADJUST on an image to add it to the selection or take it out.
- Drag from the background to select every image that the box touches. SELECT
  replaces the selection and ADJUST adds to it.
- `Tab` selects the next image in front, and `Shift-Tab` the next one behind.
  They wrap round, reach covered images and scroll the window to show the
  image.
- Click MENU on an image with nothing selected to select it while the menu is
  open.

### Moving

Drag a selected image to move the whole selection. The selection stops when
any of its images reaches its limit. The window scrolls when the pointer goes
past an edge. `Escape` cancels a drag and puts the images back.

The arrow keys move the selection by 1 pixel. With `Shift` they move it by 8
pixels. A run of these moves is one undo step.

**Lock to grid** makes a drag or an arrow key move the selection from grid line
to grid line. One image stays on the grid: the one that you drag or, for the
arrow keys, the frontmost one selected. The other images keep their places
around it. The grid works on an image's top left corner, including its frame.

### Menu

- **Info ⇒**: the page's size, the number of images and the memory that they
  use.
- **Save ⇒** (`F3`): saves the page as a PNG. **Selection** saves only the
  area around the selected images, with their frames and shadows. Other images
  in that area are saved too. Parts of images that overhang the page, the grid
  and the selection outlines are not saved.
- **Edit ⇒**

  | Row                 | Key      | Does                                      |
  |---------------------|----------|-------------------------------------------|
  | **Undo**            | `F8`     | Takes back the last change, up to 32      |
  | **Redo**            | `F9`     | Puts back the last change undone          |
  | **Duplicate**       | `Ctrl-D` | Copies the selected images to the front   |
  | **Delete**          | `Delete` | Removes the selected images               |
  | **Select all**      | `Ctrl-A` | Selects every image                       |
  | **Clear selection** | `Ctrl-Z` | Selects nothing                           |

  The copies go 16 pixels down and to the right, or one grid space if locked
  to the grid. They become the selection.
- **View ⇒**

  | Row                | Key | Does                                            |
  |--------------------|-----|-------------------------------------------------|
  | **Show grid**      | `G` | Draws the grid on the page, behind the images   |
  | **Lock to grid**   | `L` | Keeps moves on the grid, shown or not           |
  | **Grid spacing ⇒** |     | 4 to 64 pixels. 16 at first                     |
  | **Dithering ⇒**    |     | Nearest, Bayer or Blue noise                    |
  | **Colours ⇒**      |     | **Pasteboard**, **Paper**, **Shadow**, **Border** |

  Dithering sets how the images show on a paletted screen. It does not change
  the saved PNG. **Paper** is the page's own colour, so it is saved and can be
  undone. The other colours are only for show.
- **Canvas ⇒**: sets the page's size and background colour. Images keep their
  distance from the page's top left, unless that puts them out of reach.
- **Image ⇒**

  | Row                | Key      | Does                                       |
  |--------------------|----------|--------------------------------------------|
  | **Bring to front** | `Ctrl-F` | Puts the selection in front of the rest    |
  | **Send to back**   | `Ctrl-B` | Puts the selection behind the rest         |
  | **Snap to grid**   | `S`      | Moves each selected image to the grid      |
  | **Arrange ⇒**      |          | Opens the Arrange dialogue                 |
  | **Frame ⇒**        |          | Sets the selected images' frames           |

### Arrange

The Arrange dialogue places the selected images on the page. It has a
**Horizontal** and a **Vertical** set of choices:

- **None** leaves the images where they are.
- **Left**, **Right**, **Top** and **Bottom** put each image against that edge
  of the page.
- **Centre** centres each image on the page.
- **Width** and **Height** put the images one after another, in the order that
  they are in now. **Spacing** is the gap between them in pixels, and the
  first image stays where it is. A spacing of 0 packs them together. Leave
  **Spacing** empty to spread them evenly from edge to edge of the page.

Arrange counts an image's frame as part of the image, but not its shadow.

### Frame

A frame goes around the outside of an image. The submenu ticks the settings
that all the selected images share.

- **None** removes the frame.
- **Plain** draws a rounded frame. **Width**, **Offset** (the gap between the
  image and the frame) and **Radius** set its shape. **Colours ⇒ Exterior** is
  the frame's colour. **Colours ⇒ Interior** fills the gap and can be None.
- **Bitmap ⇒** lists the frame artworks. Pick one to draw the frame from it.
- **Shadow ⇒ Drop shadow** turns a shadow on or off, with or without a frame.
  **Offset**, **Blur**, **Opacity** and **Colours** set how it looks.

A pick from **Width**, **Offset**, **Radius** or **Colours** makes the frame
plain. A pick from the shadow's settings turns the shadow on. The task
remembers each setting for the next frame or shadow that you turn on.

## Internals

The page is drawn on the same stage as in [viewing](viewing.md). An image's
position is relative to the page's top left and does not include its frame.

Undo keeps whole documents: the page's size and colour, and the list of
images. The documents share the images' pixels, so a step costs little. The
pixels are freed when the last document that holds them goes. A deleted image
thus uses memory until its undo step is forgotten. Duplicates share pixels in
the same way, and Info counts shared pixels once. A change to only the
selection adds no step, but undo and redo restore the selection.

`framing_history_begin` notes the document before a change.
`framing_history_end` makes the change an undo step and
`framing_history_cancel` abandons it. A drag stays between the two calls until
the button comes up, which is how `Escape` puts the images back.

Bitmap frames use the PNG and JPEG files in `resources/wuss-tasks/framing/`.
Each new window scans the directory. To add a frame, put a file there: its
name, less the extension, is its row in the menu. If no artwork loads, the menu
shades **Bitmap**. Each artwork is a grid of square cells, and its size sets its
layout:

- A multiple of 5 is a 17-patch, a 5x5 grid. The middle cell of each edge is
  drawn once, centred on that side of the frame. The cells beside it repeat to
  fill the gaps to the corners.
- Any other multiple of 3 is a 9-patch, a 3x3 grid. The middle cell of each
  edge repeats from corner to corner.

A multiple of 15 thus counts as a 17-patch. Frames do not draw the centre of
the artwork, because the image is there.

`tools/gen_framing_frames.py` draws most of the stock artwork. To change one of
those frames, edit its function there and run the script from the repo root.

The task keeps the last shadow that it made and makes a new one only when the
settings change. A paletted screen cannot blend, so its shadows are stippled.

The tests are `framingarrange`, `framingframe` and `framinghistory`.
