# [Wuss](https://github.com/dpt/Wuss) > key reference

Survey of every key and mouse action that the `wuss` app (`apps/wuss`) and its libraries react to. It splits them into two kinds:

- **system** keys, which wuss or the launcher handles, whatever has the focus
- **application** keys, which one task handles when its window has the focus.

It ends with proposed standard keys (RISC OS style first, macOS where the guide is silent).

## How a key travels

1. The frontend (`frontend-sdl.c`, `frontend-riscos.c`) turns a key press into a Unicode code point or a `wuss_KEY_*` constant plus modifiers (Shift, Ctrl, Alt). On macOS the frontend folds Cmd into Ctrl, so "Ctrl" below means Cmd there.
2. `main.c` offers it to `tasks_system_key`, which handles the window and app chords, then checks for Ctrl-Shift-3.
3. `wuss_key` (`core/key.c`) offers it in order to:
   1. an active window drag (Escape cancels it)
   2. an open menu chain (Escape dismisses it)
   3. the caret's writable icon (editing keys)
   4. the focused window's task, as `wuss_EVENT_KEY`.
4. A task that does not want the key returns `result_WUSS_KEY_UNCLAIMED`. `main.c` then passes the key to `tasks_launcher_key`, which handles the zoom keys and tries the Wuss menu's shortcut labels.

A task's menu shortcuts only fire while one of its windows has the focus (`wuss_menu_dispatch_shortcut`). Labels match as follows:

- `^X` needs Ctrl.
- A bare label forbids Ctrl.
- Alt never matches.
- A `WUSS_MENU_SHIFT` prefix requires Shift. Without it, named keys (SPACE, DEL, INS, BKSP, TAB, RETURN, HOME, END, PGUP, PGDN, the arrows and F1..F12) forbid Shift.

## System keys

| Key                     | Action                              | Where                  |
| ----------------------- | ----------------------------------- | ---------------------- |
| F7 / Ctrl-\`            | Next window of the app              | `tasks_system_key`     |
| Shift-F7 / Ctrl-Shift-\` | Previous window of the app         | `tasks_system_key`     |
| Ctrl-Shift-F            | Toggle window size                  | `tasks_system_key`     |
| Ctrl-F2                 | Close window                        | `tasks_system_key`     |
| F10 / Ctrl-Tab          | Next app                            | `tasks_system_key`     |
| Shift-F10 / Ctrl-Shift-Tab | Previous app                     | `tasks_system_key`     |
| Ctrl-F10                | App to front                        | `tasks_system_key`     |
| F11 / Ctrl-H            | Hide app                            | `tasks_system_key`     |
| Shift-F11 / Ctrl-Shift-H | Hide other apps                    | `tasks_system_key`     |
| Ctrl-F11                | Show all apps                       | `tasks_system_key`     |
| Ctrl-F9 / Ctrl-Q        | Quit app, with unsaved-data prompts | `tasks_system_key`     |
| Ctrl-Shift-Esc          | Kill app, with no prompts           | `tasks_system_key`     |
| Ctrl-Shift-Q            | Quit Wuss (not on Emscripten)       | `tasks_system_key`     |
| Alt-Return              | Toggle full screen (SDL only)       | `frontend-sdl.c`       |
| Ctrl-Shift-3            | Save screenshot (not on Emscripten) | `apps/wuss/main.c`     |
| Alt-MENU-drag           | Pan a scrolling window              | `core/mouse-click.c`   |
| Escape                  | Cancel a window drag or resize      | `core/key.c`           |
| Escape                  | Dismiss the open menu chain         | `menu/menu.c`          |
| Return                  | Press the dialogue's default button | `component/dialogue.c` |
| Escape                  | Press the dialogue's Cancel button  | `component/dialogue.c` |
| Ctrl-= / Ctrl-Plus      | Zoom in                             | `tasks_launcher_key`   |
| Ctrl--                  | Zoom out                            | `tasks_launcher_key`   |
| Ctrl-0                  | Actual size                         | `tasks_launcher_key`   |
| Shift-F1                | Debug > Redraw                      | `tasks_launcher_key`   |
| Ctrl-Shift-F1           | Debug > Garbage                     | `tasks_launcher_key`   |
| Shift-F3                | Debug > Pixel Stress                | `tasks_launcher_key`   |

Notes:

- A task cannot claim the `tasks_system_key` chords: they run ahead of `wuss_key`, so they also work while a menu is open or a writable holds the caret.
- The `tasks_launcher_key` keys are only reached when the focused task leaves the key unclaimed.
- The frontend's window-close request (SDL quit) also quits Wuss.

### Text editing (writable icons)

Active whenever a writable icon holds the caret. The icon ignores Alt-anything.

| Key                      | Action                                 |
| ------------------------ | -------------------------------------- |
| Left / Right             | Move one character                     |
| Shift-Left / Shift-Right | Move one word                          |
| Home / End               | Start / end of text                    |
| Ctrl-Left / Ctrl-Right   | Start / end of text                    |
| Tab / Shift-Tab          | Next / previous writable in the window |
| Backspace                | Delete before caret                    |
| Delete                   | Delete after caret                     |
| Ctrl-U                   | Clear the field                        |
| Ctrl-A                   | Select all                             |
| Ctrl-Z                   | Clear selection                        |
| Ctrl-C / Ctrl-X          | Copy / cut selection                   |
| Ctrl-V / Insert          | Paste at caret                         |
| Any printable            | Insert at caret                        |

### Text editing (Jottings)

Active while the user edits a note. A note is not a writable icon: `jotting_key` handles these itself. On macOS, Cmd acts as Ctrl. Line movement uses the wrapped lines. Line clearing uses the source's lines.

| Key                                  | Action                     |
| ------------------------------------ | -------------------------- |
| Left / Right                         | Move one character         |
| Up / Down                            | Move one line              |
| Page Up / Page Down                  | Move one window of lines   |
| Shift or Alt with Left / Right       | Move one word              |
| Home / End                           | Start / end of line        |
| Ctrl-Left / Ctrl-Right               | Start / end of line        |
| Ctrl-Home / Ctrl-End                 | Start / end of note        |
| Ctrl-Up / Ctrl-Down                  | Start / end of note        |
| Backspace / Delete                   | Delete one character       |
| Shift or Alt with Backspace / Delete | Delete one word            |
| Ctrl-Backspace                       | Clear to start of line     |
| Ctrl-Delete / Ctrl-K                 | Clear to end of line       |
| Ctrl-U                               | Delete the line            |
| Escape                               | Stop editing               |
| Any printable                        | Insert at caret            |

## Application keys

Menu shortcuts (fire when the task has the focus):

| Key           | Action          | Tasks                                                                                                                                                                            |
| ------------- | --------------- | -------------------------------------------------------------------------------------------------------------------------------------------------------------------------------- |
| F3            | Save / Save as  | ball bordering chars checker clock compositing curving dithering doughnut effecting extracting fern fireworks flowing framing gradient greebling hexing lettering orbing oscillating painting resizing saturn sofa sparking synthesising texturing |
| Ctrl-R        | Randomise       | bordering checker curving doughnut effecting fern flowing gradient greebling orbing oscillating saturn sofa sparking synthesising texturing                                      |
| R             | Reset           | bordering checker curving doughnut effecting extracting fern flowing gradient orbing oscillating saturn sofa sparking synthesising                                               |
| Space         | Pause           | ball dithering doughnut fern fireworks flowing oscillating saturn sofa sparking                                                                                                  |
| A C G D       | Add ball, Clear, Gravity, Damping | ball                                                                                                                                                           |
| D S H         | Digital, Seconds, 12-hour | clock                                                                                                                                                                  |
| H             | Hull            | curving                                                                                                                                                                          |
| C W M         | Clear, Walls, Markers | fireworks                                                                                                                                                                  |
| P             | Pixels          | flowing                                                                                                                                                                          |
| R             | Random palettes | greebling                                                                                                                                                                        |
| N             | New game        | minesweeping sudoku                                                                                                                                                              |
| 1-4           | Choose light    | orbing                                                                                                                                                                           |
| C             | Light colour    | orbing                                                                                                                                                                           |
| M             | Mutate          | effecting orbing sparking texturing                                                                                                                                              |
| F8            | Undo            | effecting framing hexing lettering painting                                                                                                                                      |
| F9            | Redo            | framing hexing lettering painting                                                                                                                                                |
| Ctrl-C V      | Copy, Paste (glyph) | lettering                                                                                                                                                                    |
| Delete        | Clear (glyph)   | lettering                                                                                                                                                                        |
| F4            | Find (character) | lettering                                                                                                                                                                       |
| F5            | Goto offset     | hexing                                                                                                                                                                           |
| Ctrl-X C V    | Cut, Copy, Paste (pixels) | painting                                                                                                                                                               |
| Ctrl-A Z I    | Select all, Clear selection, Invert | lettering painting                                                                                                                                           |
| F Delete      | Fill, Clear selection (foreground, background) | painting                                                                                                                                          |
| Shift-H V     | Flip horizontally, vertically | lettering painting                                                                                                                                                 |
| Shift-R L     | Rotate right, left | painting                                                                                                                                                                      |
| R             | Restart         | sudoku                                                                                                                                                                           |
| F2 F3         | List, Cloud     | tagging                                                                                                                                                                          |
| F4 F5         | Scaling off, on | tagging                                                                                                                                                                          |
| F6            | Sort by name    | tagging                                                                                                                                                                          |
| Ctrl-F3       | Selected first  | tagging                                                                                                                                                                          |
| Ctrl-R K N    | Rename, Delete, New tag | tagging                                                                                                                                                                  |
| Ctrl-A Z      | Select all, Clear selection | filing framing                                                                                                                                                       |
| Insert / Ctrl-D | New directory | filing                                                                                                                                                                           |
| Ctrl-B        | Open parent     | appsfiler filing                                                                                                                                                                 |
| Ctrl-C R N I F T S | Copy, Rename, Count, Info, Find, Set type, Stamp | filing                                                                                                                              |
| Delete / Ctrl-X | Delete        | filing                                                                                                                                                                           |
| Delete        | Delete          | framing                                                                                                                                                                          |
| Ctrl-F B      | Bring to front, Send to back | framing                                                                                                                                                             |
| Ctrl-D        | Duplicate       | framing texturing                                                                                                                                                                |
| G L S         | Show grid, Lock to grid, Snap to grid | framing                                                                                                                                                    |
| F1 / Backspace | Help           | filing                                                                                                                                                                           |
| F2 F3 F4      | Large icons, Small icons, Full info | appsfiler filing                                                                                                                                             |
| Shift-F1..F4  | Sort by name, type, size, date | filing                                                                                                                                                            |
| F5 F6 F8 F9   | Confirm all, Verbose, Newer, Confirm deletes | filing                                                                                                                                              |
| Ctrl-P        | Pause           | zxtask                                                                                                                                                                           |
| Ctrl-] Ctrl-[ | Faster, Slower  | zxtask                                                                                                                                                                           |
| Ctrl-M        | Monochromatic   | zxtask                                                                                                                                                                           |

One label never fires. System F7 (next window) runs ahead of Tagging's F7 (Sort by count). Painting's F fills the selection while there is one. With nothing selected, the menu shades the row and F picks the Fill tool.

Direct keys:

| Task                                | Key                 | Action                                                  |
| ----------------------------------- | ------------------- | ------------------------------------------------------- |
| appsfiler filing                    | Arrows              | Move cursor                                             |
| appsfiler filing                    | Return              | Open item                                               |
| appsfiler filing framing            | Home / End          | Scroll to top / bottom                                  |
| appsfiler filing framing            | Page Up / Page Down | Scroll a page                                           |
| appsfiler filing framing            | Ctrl-Up / Ctrl-Down | Scroll to top / bottom                                  |
| appsfiler filing framing            | Ctrl-Page Up / Ctrl-Page Down | Scroll to top / bottom                        |
| ball chars clock                    | menu shortcuts only | as above                                                |
| checker                             | Left / Right        | Previous / next pattern                                 |
| checker                             | Up / Down           | Wider / narrower bands                                  |
| compositing                         | Left / Right        | Previous / next operator                                |
| configuring                         | Return              | Apply the Timing settings (Mousing window)              |
| curving                             | Left / Right        | Previous / next curve kind                              |
| curving                             | Up / Down           | More / fewer segments, as the wheel                     |
| dithering                           | T                   | Edit mask (toggles the mask toolbars)                   |
| dithering                           | `+` `=` / `-`       | Zoom in / out                                           |
| dithering                           | `1`-`9`             | Zoom 100% to 900%                                       |
| doughnut                            | Arrows              | Rotate (a / b)                                          |
| doughnut                            | `[` `]`             | Major density down / up                                 |
| doughnut                            | `,` `.`             | Minor density down / up                                 |
| doughnut                            | `-` `=` `+`         | Tube density down / up                                  |
| doughnut                            | `<` `>`             | Rotation speed down / up                                |
| effecting                           | Delete              | Delete effect (list window)                             |
| effecting                           | Return              | Apply the effects (stack window)                        |
| effecting                           | Escape              | Reset the effects (stack window)                        |
| effecting                           | T                   | Edit mask (toggles the mask toolbars)                   |
| effecting                           | `+` `=` / `-`       | Zoom in / out                                           |
| effecting                           | `1`-`9`             | Zoom 100% to 900%                                       |
| extracting                          | `+` `=` / `-`       | Zoom in / out                                           |
| extracting                          | `1`-`9`             | Zoom 100% to 900%                                       |
| fern                                | Left / Right        | Previous / next seed                                    |
| fireworks                           | `<` `>`             | Simulation speed down / up                              |
| flowing                             | `<` `>`             | Simulation speed down / up                              |
| framing                             | Arrows              | Nudge selection (Shift = 8 pixels)                      |
| framing                             | Tab / Shift-Tab     | Select the next / previous image and scroll to it       |
| framing                             | Escape              | Cancel a drag, putting the images back                  |
| greebling                           | Left / Right        | Previous / next palette (Right = ADJUST)                |
| greebling                           | Space               | Reseed (SELECT)                                         |
| gradient                            | S                   | Next shape                                              |
| gradient                            | D                   | Next dither matrix                                      |
| hexing                              | Arrows              | Move cursor                                             |
| hexing                              | Page Up / Page Down | Move cursor a page                                      |
| hexing                              | Home / End          | Start / end of row                                      |
| hexing                              | Ctrl-Home / Ctrl-End | Start / end of file                                    |
| hexing                              | Tab                 | Switch between hex and characters                       |
| hexing                              | 0-9 A-F             | Type a nibble, high first (hex)                         |
| hexing                              | Printable           | Type a byte (characters)                                |
| lettering                           | Arrows              | Nudge glyph (editor), move cursor (grid)                |
| lettering                           | `+` `=` / `-`       | Zoom in / out (editor), scale up / down (grid)          |
| lettering                           | `1`-`9`             | Zoom 1x to 9x (editor)                                  |
| lettering                           | `1`-`4`             | Scale 1x to 4x (grid)                                   |
| lettering                           | F3                  | Save the preview as a PNG (preview)                     |
| minesweeping                        | Arrows              | Move cursor                                             |
| minesweeping                        | Return              | Uncover (SELECT)                                        |
| minesweeping                        | Space               | Flag (ADJUST)                                           |
| oscillating                         | Left / Right        | Previous / next frequency pair                          |
| oscillating                         | `<` `>`             | Drift speed down / up                                   |
| orbing                              | Arrows              | Nudge light (Shift = bigger step)                       |
| orbing                              | O                   | Toggle the current light                                |
| painting                            | B H K E             | Pencil, Paintbrush, Wobbly brush, Eraser                |
| painting                            | L R X               | Line, Rectangle, Filled rectangle                       |
| painting                            | C D N M             | Ellipse, Filled ellipse, Path, Filled path              |
| painting                            | F G P               | Fill, Gradient, Spray                                   |
| painting                            | S Q O W             | Select, Ellipse select, Lasso, Magic wand               |
| painting                            | I V                 | Pick colour, Move                                       |
| painting                            | T                   | Start or end a mask edit                                |
| painting                            | `[` `]`             | Size down / up                                          |
| painting                            | `+` `=` / `-`       | Zoom in / out                                           |
| painting                            | `1`-`9`             | Zoom 100% to 900%                                       |
| painting                            | Return              | Commit moved pixels where they lie                      |
| painting                            | Escape              | End mask edit, else undo move, else drop selection     |
| painting                            | Arrows              | Nudge selection (Shift = 8 pixels)                      |
| painting                            | Tab                 | Hide all toolbars, or restore those it last hid         |
| resizing                            | `+` `=` / `-`       | Zoom in / out                                           |
| resizing                            | `1`-`9`             | Zoom 100% to 900%                                       |
| saturn                              | Left / Right        | Previous / next seed                                    |
| sofa                                | Left / Right        | Step model or light rotation (paused only)              |
| sofa                                | L                   | Move light on / off (solid only)                        |
| sofa                                | S                   | Solid on / off                                          |
| sofa                                | Up / Down           | Previous / next model                                   |
| sofa                                | `<` `>`             | Rotation speed down / up                                |
| sudoku                              | Arrows              | Move cursor                                             |
| sudoku                              | 1-9                 | Enter digit                                             |
| sudoku                              | 0 Space Backspace Delete | Clear cell                                         |
| texturing                           | Left / Right        | Previous / next colours (Right = ADJUST)                |
| texturing                           | Space               | Reseed                                                  |
| texturing                           | K                   | Next kind                                               |
| texturing                           | G                   | Next grain                                              |
| texturing                           | Ctrl-D              | Duplicate node (graph window)                           |
| texturing                           | Delete              | Delete node (graph window)                              |
| texturing                           | Ctrl-Delete         | Delete disconnected nodes (graph window)                |
| texturing                           | M S T               | Mute node, Snap to grid, Tidy (graph window)            |
| texturing                           | Delete              | Delete effect (list window)                             |
| texturing                           | Escape              | Reset the effects (stack window)                        |
| viewing                             | Space / Shift-Space | Next / previous image                                   |
| viewing                             | P                   | Pause (an animation or a flashing screenshot)           |
| viewing                             | `+` `=` / `-`       | Zoom in / out (not while tiled)                         |
| viewing                             | `1`-`9`             | Zoom 100% to 900% (not while tiled)                     |
| viewing                             | Arrows              | Scroll                                                  |
| viewing                             | Page Up / Page Down | Scroll by page                                          |
| viewing                             | Home / End          | Top left / bottom                                       |
| zxtask                              | Arrows              | Kempston joystick                                       |
| zxtask                              | `.`                 | Kempston fire                                           |
| zxtask                              | Other ASCII         | Spectrum keyboard (Shift = Caps Shift)                  |
| dialogues                           | Return / Escape     | default action (e.g. Rename) / Cancel                   |

`zxtask` is the Spectrum games, Chase H.Q. and The Great Escape.

Tasks with no key handling (all keys unclaimed): palette icons display reading pinboard pooling shortcuts taskmanager. `keys` is the key-test task and records everything but the function keys.

## Mouse actions

The Shortcuts app lists these with the keys, in a tree with a branch for each group, under System or Apps. It draws both in keycaps, with the same symbols and abbreviations as menu shortcut labels. SELECT, MENU and ADJUST are the left, middle and right buttons.

### System mouse actions

| Where                | Action                    | Does                                                       |
| -------------------- | ------------------------- | ---------------------------------------------------------- |
| Window content       | MENU                      | Open the task's menu                                       |
| Window content       | Alt-MENU-drag             | Pan a window that scrolls                                  |
| Window content       | Wheel                     | Scroll up or down                                          |
| Window content       | Shift-Wheel               | Scroll sideways                                            |
| Window content       | Ctrl-Wheel                | Left to the task: zoom, where it has a zoom                |
| Titlebar             | SELECT-drag / ADJUST-drag | Move, raising the window / keeping its depth               |
| Close icon           | SELECT                    | Close the window                                           |
| Close icon           | ADJUST / Shift-ADJUST     | Close and open the parent directory / open the parent only |
| Back icon            | SELECT / ADJUST           | Send to back / bring to front                              |
| Toggle size icon     | SELECT or ADJUST          | Toggle full size (Shift = keep clear of the icon bar)      |
| Resize icon          | SELECT-drag / ADJUST-drag | Resize, raising the window / keeping its depth             |
| Scroll arrow or well | SELECT / ADJUST           | Step or page / the opposite way                            |
| Scroll sausage       | SELECT-drag / ADJUST-drag | Scroll one axis / both axes                                |
| Icon bar             | SELECT / MENU             | Open the app or its window / its menu                      |
| Menu row             | SELECT / ADJUST           | Choose and close / choose and keep the menu open           |
| Dialogue button      | SELECT / ADJUST           | Act and close / act and keep the dialogue open             |
| Save dialogue        | SELECT-drag / ADJUST-drag | Save to a window / and keep the dialogue open              |
| List item            | SELECT / ADJUST           | Select only this / toggle this                             |
| List background      | SELECT-drag / ADJUST-drag | Select in a box / add a box to the selection               |
| Tree branch          | SELECT / Shift-SELECT     | Expand or collapse it / it and everything under it         |
| Tree branch          | ADJUST / Shift-ADJUST     | Same, collapsing its siblings / every branch at its level  |
| Colour ramp          | SELECT / SELECT-drag      | Add or pick a stop / move a stop                           |
| Colour ramp          | Double SELECT / ADJUST    | Edit a stop's colour / delete a stop                       |
| Mask editing         | SELECT-drag / ADJUST-drag | Paint / erase the mask                                     |

Notes:

- `wuss_scroll` does the plain and Shift-Wheel scrolling. It leaves Ctrl-Wheel to the task and passes the modifiers in `wuss_EVENT_SCROLL`.
- A Ctrl-Wheel zoom keeps the point under the pointer in place. A key or menu zoom does so too while the pointer is over the view, and otherwise keeps the centre in place.
- On macOS Cmd-Wheel also works, which helps when the system's own Ctrl-scroll zoom is on.
- The RISC OS frontend has no wheel input.

### Application mouse actions

| Task                                 | Action                        | Does                                                              |
| ------------------------------------ | ----------------------------- | ----------------------------------------------------------------- |
| appsfiler filing                     | Double SELECT / Double ADJUST | Open item / and close this viewer                                 |
| appsfiler filing                     | Shift-double-click            | Close the item's viewer if it is open                             |
| filing                               | SELECT-drag / ADJUST-drag     | Copy to a viewer or load into an app / and close this viewer      |
| filing                               | Shift-drag                    | Move to a viewer                                                  |
| ball                                 | SELECT-drag / ADJUST          | Throw a ball / remove a ball                                      |
| chars                                | SELECT on a glyph             | Zoom the glyph                                                    |
| chars                                | SELECT / ADJUST elsewhere     | Next / previous page                                              |
| checker                              | SELECT / ADJUST               | Next / previous pattern                                           |
| checker                              | Wheel                         | Band width                                                        |
| clock                                | SELECT / ADJUST               | Seconds / digital                                                 |
| compositing                          | SELECT / ADJUST               | Next / previous operator                                          |
| configuring                          | SELECT                        | Open a section                                                    |
| configuring                          | Double SELECT / SELECT-drag   | Test the double-click / drag settings on the dog (Mousing window) |
| curving                              | SELECT-drag / ADJUST          | Move a point / next curve kind                                    |
| curving                              | Wheel                         | Number of segments                                                |
| dithering effecting                  | SELECT                        | Show or hide the original                                         |
| dithering effecting extracting painting resizing viewing | Ctrl-Wheel                    | Zoom at the pointer (viewing: not while tiled)                    |
| dithering                            | Pointer move                  | Move the split (Compare)                                          |
| dithering palette                    | Double SELECT                 | Edit a palette colour                                             |
| doughnut                             | SELECT / ADJUST-drag          | Pause / rotate                                                    |
| doughnut fern saturn sofa            | Wheel                         | Zoom                                                              |
| duckling                             | SELECT / SELECT-drag          | Poke / move a duckling                                            |
| effecting texturing                  | SELECT-drag                   | Reorder the effects (list window)                                 |
| extracting                           | SELECT-drag / ADJUST-drag     | Move the patch, or a corner or edge of it / pan the image         |
| fern saturn                          | SELECT / ADJUST               | Next / previous seed                                              |
| fireworks                            | SELECT / ADJUST               | Explosion / fleck explosion                                       |
| framing                              | SELECT / ADJUST               | Select / toggle an image                                          |
| framing                              | SELECT-drag                   | Move the selected images                                          |
| framing                              | SELECT-drag / ADJUST-drag     | On the background: select in a box / add a box to the selection   |
| gradient                             | SELECT / ADJUST               | Next / previous dither matrix                                     |
| gradient                             | ADJUST-drag                   | Saturation (across), brightness (up and down)                     |
| greebling                            | SELECT / ADJUST               | Reseed / next palette                                             |
| hexing                               | SELECT                        | Place the cursor                                                  |
| jottings                             | Double SELECT / SELECT        | Start editing / place the caret                                   |
| lettering                            | Ctrl-Wheel                    | Zoom (editor), scale (grid, preview)                              |
| lettering                            | Double SELECT                 | Edit the glyph (grid)                                             |
| lettering                            | Shift-SELECT                  | Select a range (grid)                                             |
| lettering                            | SELECT-drag / ADJUST-drag     | Move / copy a glyph (grid)                                        |
| lettering                            | SELECT-drag / ADJUST-drag     | Toggle / clear ink (editor)                                       |
| lettering                            | Drag in the strip             | Set the advance width (editor)                                    |
| lettering                            | SELECT                        | Edit the glyph under the pointer (preview)                        |
| minesweeping                         | SELECT / ADJUST               | Uncover, or clear round a number / flag                           |
| orbing                               | SELECT / SELECT-drag          | Choose or aim a light / move it                                   |
| oscillating                          | SELECT / ADJUST               | Next frequency pair / reverse the drift                           |
| painting                             | SELECT / ADJUST               | Use the foreground / background colour                            |
| painting                             | Space-drag                    | Pan the view                                                      |
| painting                             | Shift-drag / Ctrl-drag        | Keep square or to 22.5 degree steps / draw from the centre        |
| painting                             | Shift-drag / Alt-drag         | Add to / take from the selection (selection tools)                |
| painting                             | SELECT-drag / ADJUST-drag     | Move / copy the selection (Move tool)                             |
| painting                             | SELECT / ADJUST               | Set the foreground / background (swatches, Pick colour)           |
| painting                             | ADJUST                        | Edit the colour (foreground and background chips)                 |
| palette                              | SELECT                        | Choose a colour                                                   |
| pinboard                             | SELECT / ADJUST               | Select / toggle a pin                                             |
| pinboard                             | Double SELECT / SELECT-drag   | Open / move a pin                                                 |
| pinboard                             | Shift and drop                | Set the image as the backdrop                                     |
| bordering resizing viewing           | SELECT-drag                   | Pan the image (viewing tiled: move the tiles)                     |
| sofa                                 | SELECT / ADJUST               | Pause / next model                                                |
| sparking                             | SELECT-drag / ADJUST-drag     | Move the emitter / attractor                                      |
| sudoku                               | SELECT / ADJUST               | Move the cursor, then next / previous digit                       |
| synthesising                         | SELECT-drag                   | Move the tile's origin                                            |
| texturing                            | SELECT-drag / ADJUST          | Move the tile's origin / next colours                             |
| texturing                            | SELECT-drag / Double SELECT   | Move a node or link / edit a node (graph window)                  |
| zxtask                               | Ctrl-Wheel                    | Double size (up), single size (down)                              |

`MENU` opens the task's menu, so the table leaves it out.

## Collisions to avoid

Rules for the proposals below:

1. The RISC OS 3 Style Guide (pp. 68 to 73) wins wherever it defines a key.
2. macOS chords fill the gaps where the guide is silent. Ctrl means Cmd on macOS.
3. Never use Alt in a shortcut. The guide reserves it for international characters. Use Ctrl-Shift instead.
4. Never use F12, Shift-F12, Ctrl-F12 or Ctrl-Shift-F12. RISC OS owns them.
5. Shift modifies a function key into a related action. Ctrl gives an unrelated one.

Taken today by existing tasks: F3 (Save), F8 (painting Undo), F9 (painting Redo), Ctrl-R, Ctrl-P, Ctrl-M, Ctrl-U, Escape and Return. Ctrl-P and Ctrl-M (zxtask) are safe: the guide uses the Print key and does not define Ctrl-P or Ctrl-M.

## Standard keys: RISC OS style

Adopt all of these as defined by the guide. Keys marked "new" have no code today.

### Function keys

| Key        | Action                                   |
| ---------- | ---------------------------------------- |
| F1         | Help                                     |
| F2         | Load named document                      |
| Shift-F2   | Insert named document                    |
| Ctrl-F2    | Close window (`wuss_window_try_close`)   |
| F3         | Save document                            |
| F4         | Find / search and replace                |
| F5         | Go to                                    |
| F6         | Sort                                     |
| F8         | Undo                                     |
| F9         | Redo                                     |
| F7 F10 F11 | Free for apps and the system (see below) |

Done: F3 is the Save shortcut on every task with a Save row (Ctrl-S is gone), painting Undo is F8, painting Redo is F9, lettering Find is F4 and hexing Go to is F5. The other keys need a function no task has yet: Help (F1), Load (F2), Insert (Shift-F2) and Sort (F6). Wire each when a task gains the function: give its menu row the shortcut label and the shortcut dispatcher does the rest.

### Ctrl keys

Ctrl-D, Ctrl-T, Ctrl-B and Ctrl-I are text-editor keys. The guide applies them only to applications that offer those functions. Other tasks may reuse them (see Duplicate and Get info below).

| Key    | Action                          |
| ------ | ------------------------------- |
| Ctrl-C | Copy selection to the clipboard |
| Ctrl-X | Cut selection to the clipboard  |
| Ctrl-V | Paste at the caret              |
| Ctrl-A | Select all                      |
| Ctrl-Z | Clear selection                 |
| Ctrl-U | Delete line                     |
| Ctrl-K | Delete (for example a file)     |
| Ctrl-D | Insert date                     |
| Ctrl-T | Insert time                     |
| Ctrl-B | Bold                            |
| Ctrl-I | Italic                          |

### Named keys

| Key             | Action                                                       |
| --------------- | ------------------------------------------------------------ |
| Escape          | Cancel operation                                             |
| Return          | New line in an editor. Default action in a dialogue          |
| Print           | Print document                                               |
| Tab / Shift-Tab | Tab stop in an editor. Next / previous field in a dialogue   |
| Insert          | Paste at the caret                                           |
| Backspace       | Delete left of the caret. With no caret, cut the selection   |
| Delete          | As Backspace                                                 |
| Copy            | Delete right of the caret. With no caret, copy the selection |
| Home            | Start of document                                            |
| Page Up / Down  | Scroll a page                                                |
| Left / Right    | Move one character                                           |
| Up / Down       | Move one line. In a dialogue, previous / next field          |

The guide also requires keys for word, page, line and document movement, but the arrow glyphs are lost in the PDF text. Wuss already uses Shift-Left / Right for a word and Ctrl-Left / Right for the ends of text. Check the printed guide before relying on the rest. On a PC keyboard the Copy key becomes End and Backspace / Delete never cut.

## Standard keys: macOS fill-ins

Used only where the guide is silent.

| Key             | Action                 | Notes                                                                                                     |
| --------------- | ---------------------- | --------------------------------------------------------------------------------------------------------- |
| Ctrl-N          | New window             | Task decides what "new" means (document or view).                                                         |
| Ctrl-G          | Find next              | Repeats the F4 find.                                                                                      |
| Ctrl-Shift-G    | Find previous          |                                                                                                           |
| Ctrl-E          | Use selection for find |                                                                                                           |
| Ctrl-=          | Increase size          | Zoom in, larger text or brush. Ctrl-Plus also works. Unclaimed, it zooms the whole desktop (replaces F2). |
| Ctrl--          | Decrease size          | As above (replaces Shift-F2).                                                                             |
| Ctrl-0          | Actual size            | Done.                                                                                                     |
| Ctrl-,          | Choices                |                                                                                                           |
| Ctrl-[ / Ctrl-] | Back / forward         |                                                                                                           |
| Ctrl-Shift-Up   | Parent directory       | Filer only. Done, as the Open parent row.                                                                 |
| Ctrl-Shift-N    | New directory          | Filer only.                                                                                               |
| Ctrl-D          | Duplicate              | Text editors use Ctrl-D for Insert date instead. Done in framing texturing.                               |
| Ctrl-I          | Get info               | Text editors use Ctrl-I for Italic instead.                                                               |
| Ctrl-Shift-F    | Toggle maximise        | Done.                                                                                                     |
| Ctrl-Shift-3    | Save framebuffer PNG   | Done: writes wuss-N.png to the current directory. Not on Emscripten.                                      |
| Ctrl-Shift-Esc  | Kill the focused task  | No unsaved-data prompt. On Save As or a prompt box, which apps share, it only closes the dialogue. Done.  |

Deferred, because no task has a function for them yet:

- Ctrl-N, Ctrl-G, Ctrl-Shift-G, Ctrl-E
- Ctrl-, (opening Configuring only installs its icon)
- Ctrl-[ and Ctrl-]
- Ctrl-Shift-N (the filer has no make directory)
- Ctrl-I (the filer has Info only on the icon bar menu).

Dropped, because the guide already covers them:

- Ctrl-O (F2), Ctrl-F (F4), Ctrl-L (F5)
- Ctrl-Shift-S (F3 opens the save dialogue)
- Ctrl-Shift-Z and Ctrl-Y (F9)
- Ctrl-W (Ctrl-F2), Ctrl-/ (F1)
- Ctrl-Backspace for trash (Ctrl-K).

## System shortcuts: window and task management

The guide is silent on these, so macOS chords lead. Each has a function-key fallback for Emscripten, where browsers reserve Ctrl-Q and Ctrl-Tab. The fallbacks use only F7, F10 and F11 plus their Shift and Ctrl forms, which the guide leaves free.

| Action                                           | Primary        | Fallback  | Notes                                                                                   |
| ------------------------------------------------ | -------------- | --------- | --------------------------------------------------------------------------------------- |
| Close window                                     | Ctrl-F2        | none      | RISC OS standard. Same path as the close icon (`wuss_window_try_close`).                |
| Quit app (close all windows of the focused task) | Ctrl-Q         | Ctrl-F9   | An icon bar app with unsaved documents asks with a Quit? dialogue first. Other tasks close each window through `wuss_window_try_close`, so their own prompts still run. |
| Quit Wuss                                        | Ctrl-Shift-Q   | none      | Replaces F4. Not on Emscripten. Broadcasts PreQuit, so an app with unsaved documents can object. |
| Hide app (all its windows)                       | Ctrl-H         | F11       | Uses the hidden state (see below).                                                      |
| Hide others                                      | Ctrl-Shift-H   | Shift-F11 | Hides every task but the focused one.                                                   |
| Show all / restore                               | none           | Ctrl-F11  | Restores every hidden task. Focus returns to the last one hidden.                       |
| Next window in app                               | Ctrl-\`        | F7        | Cycles the focused task's windows back to front.                                        |
| Previous window in app                           | Ctrl-Shift-\`  | Shift-F7  |                                                                                         |
| Next app                                         | Ctrl-Tab       | F10       | Raises the front window of the next task in recency order.                              |
| Previous app                                     | Ctrl-Shift-Tab | Shift-F10 |                                                                                         |
| Bring app to front                               | none           | Ctrl-F10  | Same effect as `wuss_task_raise_children`. No free macOS chord.                         |

## Changes to existing keys

- Debug and desktop keys moved off the RISC OS standard function keys:

  | Action               | Old      | New           |
  | -------------------- | -------- | ------------- |
  | Debug > Redraw       | F1       | Shift-F1      |
  | Debug > Garbage      | Shift-F1 | Ctrl-Shift-F1 |
  | Debug > Pixel Stress | F3       | Shift-F3      |
  | Zoom in              | F2       | Ctrl-=        |
  | Zoom out             | Shift-F2 | Ctrl--        |
  | Quit Wuss            | F4       | Ctrl-Shift-Q  |

- painting: Undo moved from Ctrl-Z to F8. Ctrl-Z is now Clear selection. Escape also drops the selection. Redo is on F9.
- Wuss menu shortcut labels use the guide's symbols: `^` for Ctrl and `WUSS_MENU_SHIFT` for Shift. Function key labels show plain, such as `F8`.

## Dispatch changes

- Done: `tasks_system_key` is a system layer in `main.c` ahead of `wuss_key`, matching only the window and task chords above plus Ctrl-F2, Ctrl-Shift-F and Ctrl-Shift-Q. An app cannot swallow them. The zoom and debug keys stay in `tasks_launcher_key`, so a task may claim them first.
- Standard editing and file keys (F1 to F9, Ctrl-C and friends) go to the focused task first. If it returns `result_WUSS_KEY_UNCLAIMED`, the launcher may handle them (Ctrl-= and Ctrl-- zoom the desktop).
- Done: writable icons handle Ctrl-A, Ctrl-C, Ctrl-X, Ctrl-V, Ctrl-Z and Insert, and Backspace and Delete remove the selection. The Copy key (End on RISC OS) is not wired, and Shift-arrows still move by word, so a selection comes only from Ctrl-A.
- **Caret owns Ctrl-D, Ctrl-I, Ctrl-K, Ctrl-T and Ctrl-B.** A writable can hold the caret, for example during an inline rename in the filer. It then swallows these item-level keys and the task never sees them. So Ctrl-D or Ctrl-I cannot trigger Duplicate or Get info mid-rename. Other Ctrl-letter keys such as Ctrl-R still reach the task, so a seed field does not block them. System-layer chords (Ctrl-F2, Ctrl-Q and so on) run before the caret and still work. Done in `icon/writable.c`.
- Do not route the system layer through menu shortcut labels. They need a focused window.
- The RISC OS frontend must pass F12 and its Shift and Ctrl forms to the OS untouched.

## Missing library support

- **Clipboard**: done. `wuss_clipboard_set`, `wuss_clipboard_get` and `wuss_clipboard_generation` hold the text, and the SDL frontend syncs it with the host clipboard around each key press. The RISC OS frontend has no host bridge.
- **Selection**: done for writables, as an anchor beside the caret index. There is no mouse drag, double-click or Shift-arrow selection yet.
- **Hide and restore**: done. `wuss_task_set_hidden` hides an app's windows (never the back stack, which holds the icon bar). `wuss_task_hide_app`, `wuss_task_hide_others` and `wuss_task_show_all` sit behind Ctrl-H, Ctrl-Shift-H and Ctrl-F11, and the F11 forms. Show all focuses the frontmost window rather than the last one hidden.
- **Cycle and raise**: done as `wuss_task_front`, `wuss_task_cycle_windows` and `wuss_task_cycle_apps`, with no recency list. Next app raises the rearmost other app and previous app sends the front app behind the rest, so repeated presses walk the whole z-order. Only visible focusable regular windows take part, and an app is a task together with its child tasks.
- **Quit app**: done as `taskapp_quit`. An icon bar app counts its modified documents and asks with a Quit? dialogue. Any other task falls back to `wuss_task_close_windows`.
- **Quit Wuss**: done as `tasks_shutdown`, after the RISC OS desktop shutdown protocol. The launcher broadcasts a recorded `wuss_MESSAGE_PRE_QUIT`. An app with unsaved documents acknowledges it, which stops the shutdown, and asks with a Quit? dialogue. Discard sends `wuss_MESSAGE_SHUTDOWN`, which starts the shutdown again. If nobody objects, the message bounces and Wuss quits.

Build order: every step is complete except the deferred macOS fill-ins and the remaining function keys.
