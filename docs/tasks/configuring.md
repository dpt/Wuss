# [Wuss](https://github.com/dpt/Wuss) > configuring

Configuring holds the desktop settings of the `wuss` app: the mouse, the
system font, the backdrop, the theme and window snapping. Each change takes
effect at once and goes straight into the choices file (see
[Choices](../core/choices.md)). There is no Save button.

The sources are in `apps/wuss/tasks/configuring/`:

- `configuring.c`: the windows, their layout and the settings they apply.
- `configuring.h`: the task block and the section enum.

The task uses `apps/wuss/choices.c` to keep the settings and
`apps/wuss/theme.c` to load themes.

## Using it

![The Configuring window with an icon for each group of settings](../images/tasks/configuring.png)

Run `wuss -t Configuring` (or pick Configuring from the Apps folder). There
is one Configuring only: opening it again brings its window to the front.

The root window shows one icon per section, then **Defaults**. Click a
section's icon to open its window.

### Mousing

The **Buttons** frame:

- **Swap right/middle mouse buttons**.
- **Reverse mouse scroll direction**.
- **Solid drags**: moves the whole window during a drag, not an outline.

The **Timing** frame has three fields:

- **Double-click**: the longest gap between the clicks, in milliseconds.
- **Double-click**: the furthest the pointer can move between the clicks, in
  pixels.
- **Drag threshold**: how far the pointer moves before a press becomes a
  drag, in pixels.

Click **Apply**, or press `Return` in the window, to use the fields. A field
that holds a negative number stops Apply.

Beside the fields is a test area with a dog in it. Double-click the dog to
make it yap, or drag it to carry it about. Use it to try the timing you
applied.

The **Pointer** frame sets the pointer's **Size**: 11, 14, 17, 20 or 23
pixels high. A pick takes effect at once.

### Fonts

The **Font** frame shows the system font. **Choose** opens a menu of the
installed bitmap fonts, by family, with the current face ticked. A pick
makes that face the system font. Configuring takes the bold, italic and
bold italic faces from the same family. Where the family has no italic, the
upright face stands in.

### Backdrop

The **Backdrop** frame has three rows of swatches:

- **Foreground**: the 16 desktop colours, for the pattern's ink.
- **Background**: the 16 desktop colours, for the pattern's paper.
- **Patterns**: the named hatches (stripes, diagonals, dots, grids and
  crosshatches, with their inverses), then the full run of Bayer patterns
  from empty to solid.

Click a swatch to pick it. A larger swatch shows the result. **Set
backdrop** fills the backdrop with it. See [Backdrop](../core/backdrop.md) for the
backdrop itself.

### Theming

The **Theme** frame picks a theme from `resources/themes/`. A theme brings
its own palette, window chrome, title bar height, font and backdrop, so a
pick also clears any palette, font or backdrop colour chosen before. If the
theme does not load, the field goes back to the theme still in force.

### Windowing

The **Windows** frame:

- **Snap to screen edges**: a dragged window snaps to the edges of the
  screen.
- **Snap to safe area**: a dragged window snaps to the edges of the safe
  area.

### Defaults

Click **Defaults** to put every setting back as it was at first start. A box
asks first. **Reset** deletes the choices file. It then applies the
defaults at once: the mouse settings, the pointer, the CRT effect,
fullscreen, the Default theme and the display mode. The zoom stays until
the next start.

## Internals

The task is a singleton `taskapp`. The root window is a `wuss_gridview_t`
of the sections. Each section window is made when its icon is clicked, and
its icons are NULL while it is closed.

One stack layout (`geom/stack.h`) holds every frame of every section. Each
section takes its own frames from it (`g_configuring_sections`) and solves
them alone. A change of desktop font solves them again
(`wuss_EVENT_RELAYOUT`), so the labels and fields resize.

The timing fields, the snapping options and Solid drags live in
`wuss_config_t`. `wuss_set_config` replaces the whole config, so each change
reads the config, changes its own fields and writes it back. The button
swap and reverse scroll are flags in `g_tasks`, which each frontend reads
as it translates raw input.

A font pick hands wuss four faces (regular, bold, italic and bold italic)
through `wuss_set_font_n`. Wuss borrows the faces and their names, so they
live in the task's file-scope state, not in a window's task block.
