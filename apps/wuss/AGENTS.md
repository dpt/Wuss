# AGENTS.md — apps/wuss

Guidance for work on the `wuss` app and its tasks. The root `AGENTS.md` still applies.

## Painting task

Run `SDL_VIDEODRIVER=dummy build-sdl/wuss --tasks Painting --script FILE`. To open a canvas, use `click select 447 450`, `wait 5`, `click select 550 419`, `wait 10`. The canvas window's content is 122,128–522,428. The size bar pane is 122,97–522,127. Coordinates move when the layout changes: take a `dump` to check them. Slider end caps ignore clicks, so click inside the trough. Crop and zoom screenshots with `sips` (no PIL).

## Shared task helpers

Before you write layout or window code in a task, read `apps/wuss/tasks/common/common.h`. It has helpers for window creation and fit, placement, document titles, ADJUST close, button and field widths, slider rows, pop-up arrows (`task_arrow_width`, `task_arrow_box`, `task_arrow_spec`), image loading and checkerboards. Use them, and move a helper that two tasks need into `common.h`.

For a task that edits a mask over its image, reuse the mask editor toolbars in `apps/wuss/tasks/common/maskedit.c` (see `docs/windowing/maskedit.md`), as Effecting does.

## Menus

Agents get menus wrong in the same ways again and again. Before you build or change any task menu, read `docs/windowing/menu-standard.md` and check each point below.

Structure:

- Build the logical layout (`File`, `Edit`, `View`, `<Object>`, `Utils`) first. Then reduce it to the physical layout. Do not invent a new order or new top-level entries.
- `wuss_MENU_ITEM_DASHED` (and a leading `|` in a descriptor) draws the divider **above** its row. To split A | B, flag B, the first row of the new group. Never flag A.
- Put dividers only where the kind of row changes. Never put one between submenu rows, and never inside a group.
- Use the standard labels and keys (`Save ⇒` with `F3`, `Pause` with `Space`, `Select all`, `Clear selection`). Put `...` only on a row that opens a dialogue box.

Live state (ticks, shading and labels):

- Pass `&handle` to `wuss_menu_open*` and keep it. Set it to NULL on `wuss_EVENT_MENU_CLOSED` (`taskapp` does this for `menu_handle`). A NULL `handle` in a `_live` call is safe: it updates only the item data.
- Write one `<task>_menu_update()` that sets **every** tick and shade with the `_live` setters (`wuss_menu_tick_item_live`, `wuss_menu_tick_exclusive_live`, `wuss_menu_disable_item_live`). See `pinboard_menu_update` in `apps/wuss/tasks/pinboard/pinboard.c`.
- Call it before each open **and** after each state change, from every route: menu pick, key, click, drag, load or timer. An ADJUST pick leaves the menu open, so a state change that skips the update leaves the menu stale on screen.
- Do not edit `flags` by hand, and do not use the data-only setters (`wuss_menu_tick_item`, `wuss_menu_tick_set` and others) for a menu that can be open. They do not redraw the open rows.
- `wuss_menu_set_item_text_live` and `wuss_menu_set_title_live` change only the open row or title. Set the item's `text` or the menu's `title` too, for the next open.
- A row that depends on a selection or on content (Select all, Clear selection, Edit 'name') must shade when it does not apply. Update it when the selection changes, not only when the menu opens.

Check: in the headless app, open the menu, pick a row with ADJUST, then take a `png` of the open menu. Make sure the divider positions, ticks and shading are correct before you report the work as done.
