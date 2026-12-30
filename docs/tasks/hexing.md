# [Wuss](https://github.com/dpt/Wuss) > hexing

Hexing is the hex editor in the `wuss` app. It shows one file per window:
the offsets, then 16 bytes in hex, then the same bytes as characters. Typing
overwrites bytes. The length of the file never changes.

The sources are in `apps/wuss/tasks/hexing/`:

- `hexing.c`: the window, menu and input.
- `hexing-doc.c` and `hexing-doc.h`: the bytes, the edits and undo. They
  have no wuss dependency, so the `hexingdoc` test runs headless.

## Using it

![Hexing showing the bytes of a Markdown file](../images/tasks/hexing.png)

Drop a file on the Hexing icon to open it. Hexing takes files of any type,
so Filing's **Open with** offers it for every file. The largest file Hexing
opens is 16 MiB. A file is open only once: opening it again brings its
window to the front. Drop a file on a Hexing window to open that file in a
window of its own.

The cursor sits on one byte, in the hex column or the character column. The
byte shows in yellow in the column that has the cursor and in grey in the
other column. A changed byte shows in red until the file is saved. A `*` in
the title shows that the file has changes.

The status bar under the bytes shows the cursor's offset in hex and decimal,
and the byte in hex, in decimal and as a character.

### Keys

| Key                       | Does                                       |
|---------------------------|--------------------------------------------|
| Arrows                    | Move the cursor                            |
| `Page Up` / `Page Down`   | Move the cursor a page                     |
| `Home` / `End`            | Go to the start or end of the row          |
| `Ctrl-Home` / `Ctrl-End`  | Go to the start or end of the file         |
| `Tab`                     | Switch between the hex and character columns |
| `0`-`9`, `A`-`F`          | Type a nibble, high first (hex column)     |
| Printable characters      | Type a byte (character column)             |

In the hex column, the first digit sets the high nibble. The second digit
sets the low nibble and moves the cursor on. The two digits make one undo
step. Click a byte in either column to move the cursor there.

### Menu

- **Info ⇒**: the file's name, its size and how many bytes have changed.
- **Save ⇒** (`F3`): saves the file. Saved bytes are no longer shown as
  changed. The undo history stays.
- **Undo** (`F8`) and **Redo** (`F9`): one step is one byte. The cursor
  goes to the byte that changed.
- **Font ⇒**: the font for this window, from the monospaced fonts. Each
  family has a submenu of its styles. The window changes size to keep the
  same number of rows in view. A new window opens in RISC OS System.
- **Goto offset ⇒** (`F5`): moves the cursor to an offset. Write it in hex
  (`0x1F0`) or in decimal (`496`). A leading `0` does not mean octal.
- **Revert to saved**: asks first, then puts back the saved bytes and drops
  the undo history.

The menu shades **Save** and **Goto offset** for an empty file. It shades
**Undo** and **Redo** when there is no step, and **Revert to saved** when
nothing has changed.

## Internals

`hexingdoc_t` keeps two copies of the bytes: the current bytes and the bytes
as last loaded or saved. It also counts the bytes that differ. So
`hexingdoc_changed` and `hexingdoc_modified` cost no scan. Each undo step
sets one byte. A step that sets a byte to its current value does nothing.

The view draws in a monospaced font, from the font cache, so that the
columns line up. **Font** is the shared font menu with
`wuss_FONTMENU_NESTED` and `wuss_FONTMENU_MONOSPACE`. If RISC OS System does
not load when a window opens, it uses the desktop font.

A big font can make the window wider than the screen. The view then scrolls
sideways to follow the cursor.

On RISC OS, Save takes the file type from the extension. So a save to a new
name is typed Data.
