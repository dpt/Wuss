# [Wuss](https://github.com/dpt/Wuss) > filing

Filing is the file manager in the `wuss` app, modelled on the RISC OS Filer.
Each window shows one directory. You open files, copy and move them by drag,
and manage them from the window's menu. Filing is also the target of Save As:
a file dragged out of a task's save box lands in the directory it is dropped
on.

The sources are in `apps/wuss/tasks/filing/`:

- `filing.c`: the windows, menus, drags, messages and file operations.
- `filing.h`: the task block and the menu row enums. It also has the hooks
  that `main.c` sets: the root directory, the run function and the Open with
  functions.
- `filing-test.c`: the `filing` test (Open with and the save target).

The listing, sorting and file operations come from DPTLib's `io/dirlist.h`
and `io/fileops.h`. Each window is a `wuss_gridview_t`.

## Using it

![A Filing window with the menu open over a file](../images/tasks/filing.png)

Filing starts with the app. Its icon is the outermost on the left of the
icon bar. Click it to open a window on the root directory, or to bring that
window to the front. The root is the current directory (`/` in the browser).
Give `--root DIR` to change it.

The icon bar menu has:

- **Info**: the program information box.
- **Open root**: opens the root window.
- **Open filedrop** (browser build only): opens `/tmp/filedrop`, where files
  dropped on the page go.
- **Close all**: closes every Filing window.
- **Hide** (`Ctrl-H`): hides every Filing window. The row then reads
  **Show**.

Close all and Hide shade when no window is open.

### Windows

A window lists one directory, titled with its full path. A directory is open
in one window only: opening it again brings that window to the front. A
directory with a window open shows an open folder glyph in its parent's
window. At most 16 windows are open at once.

- Selection follows the RISC OS rules. SELECT selects one item, ADJUST
  toggles an item, and a drag on empty space draws out a rubber band.
- The arrow keys move the cursor and Return opens the item under it.
  `Home`, `End`, `Page Up` and `Page Down` scroll.
- Double-click a directory to open it in a new window. Double-click with
  ADJUST to open it in this window's place and close this window. Double-click
  with Shift to close the directory's open window.
- Double-click a file to open it. Filing broadcasts a DataOpen for a running
  task to claim. If none claims it, Filing starts the task for the file's
  type and tries once more. If that fails too, it reports that no
  application opens the file's type.
- ADJUST on the close icon opens the parent in this window's place and
  closes this one. With Shift held it opens the parent and keeps this one.

A new window takes the display mode and sort order of the window that
opened it.

### Drags

Drag an item to another Filing window to copy it into that directory. Hold
Shift to move it. A move renames the item, or copies then deletes it where a
rename fails (as across devices). A dragged item that is selected takes the
rest of the selection with it. An ADJUST drag closes the window it came from
once every item succeeds.

The icon bar icon stands for the root directory. A drop on it copies or moves
the item there, whether or not the root window is open.

Drag a file to a window of another task to load it there. Filing sends the
window a DataLoad with the file's full path. A dragged selection sends a
FilerSelection message first, then one DataLoad per item.

A drop on nothing, on the window it came from, or after Escape does nothing.

A pin dragged from the Pinboard to a Filing window is copied into that
directory. A pin dropped on the icon bar icon is copied into the root. The pin
arrives as a DataLoad. Filing copies the file unless it is already in the
directory, as it is when a save completes.

The pointer has a plus sign over another Filing window or the icon bar icon
where a drop copies the item, and over another task's main window or icon bar
icon that lists the file's type. It is a no entry sign over nothing, over the
empty icon bar, where a directory would go inside itself, and over another
task's main window or icon that takes no files, or no directories. Elsewhere it is a plain grab: a drop moves the item, or Filing
cannot tell what it does. A type that a task does not list can still load, as
most loaders go by content.

### Save target

A file dragged out of a Save As box lands in the directory of the window it
is dropped on, wherever in the window it lands. A file dropped on the icon
bar icon goes to the root. Filing checks the leaf name and refuses a path
that is too long. It replaces a file of the same name without asking. The
window rescans when the save completes.

### The window menu

The menu acts on the window it opened over. Its rows:

- **Display**: the display mode and sort order, each ticked.
  - **Large icons** (`F2`), **Small icons** (`F3`) and **Full info** (`F4`).
    Full info adds each file's size, type and date.
  - **Sort by name** (`Shift-F1`), **type** (`Shift-F2`), **size**
    (`Shift-F3`) and **date** (`Shift-F4`).
- **File 'name'**, **Dir. 'name'** or **Selection**: acts on the selection.
  The label names the item when one is selected. It shades when nothing is.
  - **Open with**: the tasks that open every selected file's type. The
    default task comes first, then those that list the type, then those that
    take any type. It shows at most 16 tasks.
  - **Copy** (`Ctrl-C`): a Save As box named "Copy as". Save copies the item
    into the same directory under the new name. Drag the icon to copy it
    elsewhere.
  - **Rename** (`Ctrl-R`): asks for the new name.
  - **Delete** (`Delete` or `Ctrl-X`).
  - **Access**: toggles **Locked** (RISC OS only), **Owner read**, **Owner
    write**, **Public read** and **Public write** on every selected item.
    The ticks show the first item's bits. Every item takes the first item's
    new state.
  - **Count** (`Ctrl-N`): reports the files, directories and bytes in the
    selection, counted through every directory.
  - **Help** (`F1` or `Backspace`): opens the selected directory's help file,
    the first of `!Help`, `README.md` and `README`. It shades when there is
    none.
  - **Info** (`Ctrl-I`): the item's name, type, size, access and date.
    The type shows its name and number, such as `Text (&FFF)`. Access shows
    as on RISC OS, such as `WR/r`.
  - **Find** (`Ctrl-F`): asks for a leaf name to search for. `*` matches any
    run of characters and `#` matches one, and case does not matter. The
    search runs depth first, through the selected directory or else the
    window's. Filing opens the first match's directory and selects the
    match.
  - **Set type** (`Ctrl-T`): asks for a type, as a RISC OS number such as
    `&FFF` or as an extension such as `txt`. Off RISC OS the type is the
    extension, so Filing renames the file.
  - **Stamp** (`Ctrl-S`): sets the modification time to now.
- **Select all** (`Ctrl-A`) and **Clear selection** (`Ctrl-Z`).
- **Options**: task-wide toggles.
  - **Confirm all** (`F5`): asks before Delete and Stamp.
  - **Confirm deletes** (`F9`): asks before Delete.
  - **Verbose** (`F6`): does nothing yet.
  - **Force**: lets a copy replace an existing item.
  - **Newer** (`F8`): with Force, replaces only an older item. It shades
    without Force. A move keeps the original if any of it was not copied.
  - **Faster**: always shaded. It has no meaning here.
- **New directory** (`Insert` or `Ctrl-D`): asks for the name, which starts
  as "Directory".
- **Open parent** (`Ctrl-B`): opens the parent directory. It shades at the
  top of the tree.
- **Refresh**: lists the directory again, to show changes made outside Filing.
  It clears the selection.
- **Download** (browser build only): hands each selected file to the browser
  as a download. Directories are skipped.

Copy, Rename, Help, Info and Set type act on one item and shade unless one
item is selected. Set type also shades for a directory.

The name box serves New directory, Rename, Find and Set type. Its title and
its OK button change with the row: Create, Rename, Find or Set. ADJUST on
Cancel leaves the box open.

A key that picks a row which opens a box shows the box on its own, centred
on the pointer.

Filing reports the first failure of an operation on a selection. Success is
silent, except for Count.

## Opening files

Filing does not know which task opens a type. `main.c` gives it four hooks:

- `filing_set_run_fn`: starts the task for a type, as RISC OS runs
  `Alias$@RunType_XXX`. Filing calls it when a DataOpen bounces.
- `filing_set_open_with_fns`: lists the tasks for a type and opens a file in
  a named task. Without them, Open with stays shaded.
- `filing_set_drop_shape_fn`: the pointer for a drag over another task's
  window. `taskapp_drop_shape` gives it from the task's `taskapp_desc_t`.
- `filing_set_root`: the directory that Open root and the icon bar icon
  open.

`filing_editors_common` builds the Open with list for a selection of mixed
types: the tasks that every type lists, with the shared default first. The
`filing` test checks it with a fake editors function.

## Internals

The task block holds a fixed array of 16 window slots, so it needs no
allocation per window. A closed window's slot stays, with a NULL window, for
reuse. Slots never move, as each slot's address is its gridview's opaque.

Each window keeps its full path, canonicalised with `realpath` (or
`_fullpath`), so the same directory reached two ways finds the same window.
The path is also the title. A window rescans its listing when it opens, when
a DataLoad arrives and after each operation that changes it. Deleting,
moving or renaming a directory closes every window on it or below it.

The selection is by index into the listing. An operation that can reorder
the listing (Delete, or Stamp while sorted by date) clears the selection
before the rescan.

The name box, the Info box and Copy's Save As box live on a task of their
own, made when the menu first opens. A dialogue cannot live on a task that
has other windows to hide.

Paths join with DPTLib's `path_join`, not `pathf`, as a leaf can contain `.`.
