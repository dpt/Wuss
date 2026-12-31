# [Wuss](https://github.com/dpt/Wuss) > Menu standard

Every wuss app's window menu follows this arrangement, so the same thing sits
in the same place from one app to the next. It follows the RISC OS Style
Guide and PrivateEye's menus where they apply.

The icon bar menu is not covered here. `taskapp` builds it (Info, New or New...,
Hide, Quit). Help and Choices... will join it when wuss has help text and a
choices system.

Every menu opens on the press (`wuss_MOUSE_DOWN`), never on the release. This
covers a MENU press on a window or on an icon bar icon, and a press on a
pop-up arrow (`gright`, `grightc`) or on any other button that opens a menu.
The release that follows is eaten by the menu. `wuss_menu_open` also drops the
pressed look of the icon that opened it. A button that opens a dialogue box
(e.g. Painting's Edit buttons or a picker) also acts on the press.

Lay out a window menu in two steps. First build the logical layout from
the top-level entries below. Then reduce it to the physical layout the user
sees.

## Logical layout

A window menu has the app's name as its title. Its top-level entries come in
this order. Leave out any entry the app has nothing for.

1. **`File ⇒`** — document-wide operations: Info, Save, Print.
2. **`Edit ⇒`** — Undo, Redo, Cut, Copy, Paste, Delete, `Select all`,
   `Clear selection`, Find.
3. **`View ⇒`** — how the app shows the document, not what it holds: new view,
   view options, grids, scale and zoom, `Display ⇒` with its
   `Dithering ⇒` (`displaymenu_t`'s `display`).
4. **`<Object> ⇒`** — operations on one type of document object, named for
   that type: `Text` in a text editor. An app with several object types has
   one entry for each, such as `Text`, `Style` and `Page`, or `Selection`,
   `Shapes` and `Layer`. An app's own settings (`Model ⇒`, `Gravity`) and
   generators (`Randomise`, `Reset`) go under the object they act on.
5. **`Utils ⇒`** — all other operations.

An app can have a single object type (a ball game, say) whose entry holds
only a few rows. Then put those rows straight in the main menu, between
dividers, in place of the `<Object> ⇒` entry.

## Physical layout

Then reduce the logical layout:

- Replace a submenu of one or two rows with those rows. `File ⇒` holding
  only `Save ⇒` becomes `Save ⇒`. `Edit ⇒` holding only Undo and Redo becomes
  `Undo` and `Redo`.

Filing is the exception. Its rows are laid out as the RISC OS Filer's: Display,
Selection, Select all, Clear selection, Options and so on, with no dividers.

## Dividers

A divider marks a change in the kind of row, as in Ovation Pro. It is not
there to break up length.

- Rows put in the main menu by reduction, or a single object's rows, form a
  group. Divide each group from its neighbours, never inside it.
- Submenu rows (`Save ⇒`, `Edit ⇒`, `View ⇒`, `<Object> ⇒`) sit together
  with no dividers between them, even when reduction put them there.
- A single object's rows that are mostly submenus join the submenu rows
  with no divider. Dithering's `Palette ⇒`, `Method ⇒`, `Strength ⇒`,
  `Mask ⇒` and `Pause` follow `Save ⇒` and `Display ⇒` undivided.
- A menu of three rows or fewer has no dividers, except as below.
- In a submenu, divide commands from a list of choices (Ovation Pro's
  `Edit style, Remove` above its list of styles), however short the
  submenu.

For example, Sofa. Logically it has `File ⇒` (Save), `View ⇒` (Solid,
Move light, Colours) and one object, the simulation (Pause, Speed, Model, Auto-cycle,
Reversals, Easing, Randomise, Reset). `File ⇒` reduces to `Save ⇒`. `View ⇒`
has three rows, so it stays:

```
Sofa
  Save         ⇒ F3
  View         ⇒
  ----------------------
  Pause          Space
  Speed        ⇒ < >
  Model        ⇒
  Auto-cycle
  Reversals
  Easing       ⇒
  Randomise      ^R
  Reset          R
```

## Save

`Save ⇒` opens the `wuss_saveas` box as its submenu (bind the row with
`wuss_saveas_attach`). `F3` opens the same box on its own through
`wuss_saveas_open`. Every app with Save binds `F3`. The app has one Save As
box, shared by every task: never set a row's `window` to
`wuss_saveas_window` directly, or the box can show another task's file.

The row is `Save`, not `Save PNG`. Once an app can save in a second format,
`Save ⇒` becomes a submenu of formats. Each format opens its own save box.
`F3` then opens the box for the format used last. To start with, that is the
document's own format if it has one (Texturing's Graph), else PNG. Until then
`Save ⇒` goes straight to the PNG box.

## Labels

- Sentence case: `Select all`, `New game`, `Grid size`. Proper nouns keep
  their capitals.
- `...` only on a row that opens a dialogue box. A row with a submenu has no
  `...`.
- `Colours ⇒` for colour choices, including a lone background colour. There
  is no top-level `Background ⇒`.
- Running and stopping is one `Pause` row, ticked while paused. There is no
  `Animate`.
- Selection rows are `Select all` and `Clear selection`.

## Keys

The standard reserves these keys. Do not use them for anything else in a window,
apart from the exceptions below.

| Row             | Key     |
|-----------------|---------|
| Save ⇒          | `F3`    |
| Pause           | `Space` |
| Undo            | `F8`    |
| Redo            | `F9`    |
| Select all      | `^A`    |
| Clear selection | `^Z`    |
| Randomise       | `^R`    |
| Reset           | `R`     |
| New game        | `N`     |

These are the only exceptions. Do not add to them without a reason as good:

| App                   | Key            | Use there                                  |
|-----------------------|----------------|--------------------------------------------|
| Viewing               | `Space`        | Next image. Pause is `P`                   |
| Spectrum games        | `Space`        | The Spectrum's own key. Pause is `^P`      |
| Greebling, Texturing  | `Space`        | New seed                                   |
| Minesweeping          | `Space`        | Flag the cell                              |
| Sudoku                | `Space`, `R`   | Clear the cell, Restart                    |
| Painting              | `Space`-drag   | Pan                                        |
| Painting              | `R`, `N`       | Rectangle and Path tools                   |
| Filing                | `F3`, `^R`     | Small icons, Rename                        |
| Filing                | `F8`, `F9`     | Newer, Confirm deletes                     |
| Apps folder           | `F3`           | Small icons, as in Filing                  |
| Tagging               | `F3`, `^R`     | Cloud, Rename                              |

These apps have no row that needs the reserved key, or need the key for
something used much more often.

Use `WUSS_MENU_ITEM_SHORTCUT`, so that the menu shows the key against the row.
