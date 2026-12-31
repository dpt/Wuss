# [Wuss](https://github.com/dpt/Wuss) > pinboard

The Pinboard owns the desktop backdrop. It holds pinned files and draws the
backdrop's colour, pattern and image. Other tasks can also show bitmaps,
called actors, on it.

The `wuss` app starts the Pinboard with the other system tasks. It has no
icon and no window frame. To use it, click the empty desktop.

The source is `apps/wuss/tasks/pinboard/pinboard.c`. The "Display" submenu
comes from `apps/wuss/tasks/common/displaymenu.h`.

[Backdrop](../core/backdrop.md) gives the full behaviour and the messages.

## Using it

![Three files pinned to the backdrop with the Pinboard menu open over one](../images/tasks/pinboard.png)

### Pins

- Drag a file or a directory from a Filer window to the desktop to pin it.
  The Pinboard keeps the path. It does not copy the file.
- Drag a PNG to the desktop with SHIFT held to make it the backdrop image.
- SELECT on an icon selects it alone. ADJUST adds it to the selection or
  removes it.
- SELECT on the empty desktop clears the selection.
- Drag on the empty desktop to select the icons inside a box. With SELECT
  the box replaces the selection. With ADJUST the box adds to it.
- Drag a selected icon to move the selection. Drop it on another window to
  send the files to that window. A Filer window copies them into its
  directory, and the icons stay pinned. Filing's icon bar icon copies them
  into the root directory. SHIFT does not make it a move.
- During a drag of an icon, the pointer has a plus sign over a Filer window,
  over Filing's icon bar icon and over a task's main window or icon bar icon
  that lists the file's type. It is a no entry sign over nothing, over the
  empty icon bar, over a Filer window or icon whose directory already holds the
  file, where a directory would go inside itself, and over a task's main window
  or icon that takes no files, or no directories. Elsewhere it is a plain grab: the drop moves the icon, or the
  Pinboard cannot tell what it does.
- Double-click an icon to open it. A directory opens in a Filer window.

The Pinboard takes no keys.

### Menu

MENU on the desktop opens the Pinboard menu. MENU on an icon when nothing is
selected selects that icon.

- **Select all**
- **Clear selection**
- **Display ⇒ Dithering ⇒**: Nearest, Bayer or Blue noise. It sets how the
  backdrop image is drawn on screens with few colours. The default is Blue
  noise.
- **Backdrop ⇒**
  - **Colours ⇒**: the colour picker for the backdrop fill.
  - **Pattern ⇒**: Solid, Grey, Diagonal, Dots, Grid or Crosshatch.
  - **Image ⇒**: None, Centre, Tile or Scale. Centre, Tile and Scale use the
    selected PNG pin, or the current image. They are shaded when there is
    neither.
  - **Clear**: puts back the theme's backdrop. It is shaded while there is no
    image.
- **File 'name' ⇒**, **Dir. 'name' ⇒** or **Selection ⇒**: acts on the
  selection. The label names the pin when one is selected.
  - **Open with ⇒**: the tasks that open every selected file's type, as in
    [Filing](filing.md)'s menu. It skips directories, and is shaded when no
    task fits. Double-click a directory to open it.
  - **Reveal**: opens a Filer window on the directory that holds each
    selected icon.
  - **Remove**: unpins the selected icons. It does not delete the files.
- **Tidy**: moves every icon onto the grid, packed from the top left.

The selection row and **Clear selection** are shaded when nothing is selected.
**Select all** and **Tidy** are shaded when there are no pins.

## Internals

The Pinboard makes one window with the `wuss_WINDOW_BACKDROP` flag. Wuss
keeps that window the size of the screen and at the back of every other
window. A second Pinboard does not start.

Pins sit on a grid of cells 96 pixels wide. The grid keeps clear of the icon
bar. A drop on a filled cell goes to the nearest free cell. Pinning a path
that is already pinned moves its icon.

Other tasks talk to the Pinboard with messages:

- `wuss_MESSAGE_PINBOARD_PIN` pins a path without a drag.
- `wuss_MESSAGE_PINBOARD_ACTOR` adds, moves or removes an actor. The
  Pinboard holds up to 24 actors. It borrows each actor's bitmap and does
  not copy it.
- `wuss_MESSAGE_PINBOARD_ACTOR_CLICK` and `wuss_MESSAGE_PINBOARD_ACTOR_DROP`
  tell the owner about a click or a drag on its actor.

When a task closes, the Pinboard removes that task's actors.

The Pinboard saves the pins after each change and restores them at the next
start. The file is `Pins`, beside the [choices file](../core/choices.md). Each line
is `column,row = path`, in pinning order:

- A pin keeps its cell when the screen is too small to show it. **Tidy**
  brings it back into view.
- A pin whose file is missing stays pinned.
- A path that ends in a space or holds a line break is not saved.
- A run with `--script` neither reads nor writes the file.

The backdrop image and the selection are not saved.
