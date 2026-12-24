# [Wuss](https://github.com/dpt/Wuss) > task manager

The Task Manager is the "Tasks" icon at the right end of the icon bar. It
owns the Wuss menu. It also shows which tasks run and how much memory they
use.

The `wuss` app starts the Task Manager when it starts. The icon stays until
the app quits.

The source is `apps/wuss/tasks/taskmanager/taskmanager.c`. The Wuss menu is
in `apps/wuss/tasks/tasks.c`.

## Using it

![The Task Manager's Apps window with the Wuss menu open](../images/tasks/taskmanager.png)

- MENU on the icon opens the Wuss menu.
- SELECT on the icon opens the Apps window.
- ADJUST on the icon does nothing.

### Wuss menu

- **Info ⇒**: the program information window.
- **Apps**: opens the Apps window.
- **Stats**: opens the Stats window.
- **Debug ⇒**: aids for driver work.
  - **Redraw** (`Shift-F1`): redraws the whole screen.
  - **Garbage** (`Ctrl-Shift-F1`): fills the screen with random bytes. Wuss
    redraws only dirty areas, so the garbage stays until something redraws
    it.
  - **Pixel Stress** (`Shift-F3`): redraws the whole screen one pixel at a
    time. Code that draws outside its clip box then shows wrong pixels.
- **Quit Wuss** (`Ctrl-Shift-Q`): quits the app. Each app with unsaved
  documents can object first. This row is not in the WebAssembly build.

### Apps window

The Apps window lists every task by name, in two groups:

- **System**: the tasks that are part of Wuss, and the dialogues that all apps
  share (Error, Save As and Prompt). A "Screen" row for the framebuffer and the
  frontend comes last.
- **Apps**: all other tasks. Jottings is here, although it starts with Wuss.

A child task shows indented under its parent. Each top-level task shows its
memory in K and a bar. The memory of a child is in its parent's figure. Each
group has a subtotal, and the last row is the total. The longest bar is the
total, and the other bars are in proportion to it.

The window is as wide as the screen's safe area. It grows and shrinks as
tasks start and stop.

### Stats window

The Stats window shows these counts, each with its current, lowest and
highest value:

- Running apps
- Tasks
- Windows
- Visible windows
- Bytes
- Blocks

It then shows the current number of allocations, the total allocations and
the total frees.

The memory figures need the `DPTLIB_ALLOC_COUNT` build option. `BUILD_APPS`
turns it on unless `USE_FORTIFY` is set.

The Task Manager takes no keys.

## Internals

There is only one Task Manager. It keeps its state in one static struct.

On each idle event, the Task Manager takes the counts again. The lowest and
highest values start from the counts at startup. It takes the counts once
each frame, so it does not see a window that opens and closes in the same
frame. When the counts change, it redraws the open windows.

The list of system tasks is a fixed list of names in `taskmanager.c`. When you
add a system task or a shared dialogue, add its name to the list.

A dialogue that belongs to one app must be a child of that app. If the app
creates the dialogue from an event handler, it must call
`wuss_set_task_parent` before and after. If not, the Task Manager lists the
dialogue as an app.
