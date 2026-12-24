# CONTEXT.md

Domain glossary for Wuss. Use these terms in code, docs and design discussion.

## wuss

**Drag look**: what a core drag shows under the pointer. The default is a marching-ants box (`wuss_drag_start`). A solid drag shows a bitmap (`wuss_drag_start_bitmap`, like RISC OS DragASprite) or an image painted by a client callback (`wuss_drag_start_object`, like DragAnObject). Every look shares one drag session and ends in the same `wuss_EVENT_DRAG_END`. `wuss_config_t::mouse.outline_drags` turns solid drags back into ants of the same size.

**Grab**: a core drag (`wuss_drag_start_grab`) that shows nothing and scrolls the window instead, so the document follows the pointer. A task starts one when the user presses on its content.

**Menu session**: the state and behaviour of one open menu interaction in wuss. It holds:

- the chain of open menus and submenus
- the owning task
- the bottom gap
- the `eat_up` flag, which swallows the tail of the press that opened the menu
- dismissal on an outside click
- key handling while the menu is open
- abandonment when a window closes or the owning task is destroyed.

The menu layer (`libraries/wuss/menu/`) owns the menu session. Core reaches it only through a few entry points: press, key, window-closed, task-destroyed. Core cannot see its state.

**Focus lender**: the window that held the input focus before a transient dialogue borrowed it, with `wuss__window_borrow_focus`. When the dialogue hides while it still holds the focus, the lender gets the focus back. Each hide clears the lender. A lender that closes first is forgotten. Menu levels that show a window with a writable, and the colour picker, borrow the focus this way. See `docs/windowing/wuss.md`, "Input focus".

**Pane**: a toolbar attached inside its parent window, along one edge of the parent's content area, with `wuss_window_attach_pane`. The parent's footprint stays the same. The parent's content area shrinks by the pane's thickness plus a divider. Wuss sets the pane's length to match the content along that edge. The pane keeps its own thickness. Otherwise the pane follows its parent as a toolbar does. Tasks use panes for internal toolbars. Distinct from a **toolbar**, which sits outside the parent's edge.

**Backdrop**: the paint wuss draws wherever no window covers the screen: a `wuss_backdrop_t` fill and optional centred image, set with `wuss_config_t::backdrop` or `wuss_set_backdrop`. The backdrop is paint only. It receives no input. Distinct from the **backdrop window**. See `docs/windowing/backdrop.md`.

**Backdrop window**: the one full-screen window, created with `wuss_WINDOW_BACKDROP`, at the bottom of the back stack. The user cannot raise, move or close it. It receives clicks, menus and drops for the desktop. Owned by the **Pinboard**.

**Pinboard**: the task that owns the backdrop window. It gives the desktop a menu, changes the backdrop and pins files dropped on it. A pinned file is a reference to a path, never a copy.

**Jotting**: a note window owned by the Jottings task, showing Markdown text. A jotting is an ordinary middle-stack window. "Pin to backdrop" saves the note to a file in the user's permanent notes directory. It then pins that file with `wuss_MESSAGE_PINBOARD_PIN`. Otherwise a jotting has no tie to the Pinboard.

**Lettering**: the task that edits bitmap fonts. Its document is one **face**. It can open an existing face or make a new, blank one. A face is open only once: opening it again shows the open copy. Distinct from **Chars**, which only views fonts.

**Face**: one style of a bitmap font family, for example "GrongyUI Bold". A face is the unit that Lettering opens, edits and saves. A **family** is a set of faces that share a name. A family is only where faces live.

**Glyph**: the picture of one character in a face, drawn in a fixed-size **cell**. Every cell is a glyph, even when it is blank. Glyphs are numbered in reading order.

**Ink**: the pixels of a glyph that draw. The user paints ink.

**Advance width**: how far the pen moves after a glyph, in pixels. Each glyph has its own advance width. The user sets it with a marker, not by painting.

**Baseline**: the line that glyphs sit on. It is one setting for the whole face. Moving it does not move ink.

**Edit**: one undoable change to a face. A stroke from press to release is one edit. So is a drag of the advance width, a whole-glyph operation, a move of the baseline or an added row. A run of nudges to one glyph is one edit. It ends when the user does anything else. The preview of a face refreshes when each edit ends, not during it.

**cmap**: the mapping from Unicode codepoints to glyphs. Many codepoints can share one glyph. A glyph that no codepoint reaches is never drawn. Lettering shows the cmap but does not change it.

**Mask**: an 8bpp (`pixelfmt_y8`) bitmap of an image's size that says how much of a change reaches each pixel: 255 all of it, 0 none, levels between a blend. A mask is for one image. See `docs/adr/0004-masks-are-y8-bitmaps.md`.

**Soft selection**: Painting's selection with a mask. Drawing blends through the mask. The selection's region, which the ants show and moves use, is the mask's pixels at 128 and over. Distinct from a **hard selection**, which is a region only. Selection > Hard and Soft pick the mode; Feather blurs the edge and makes the selection soft.

**Mask edit**: a mode in which the pointer paints the mask instead of the image, shown as a red tint where the mask is below 255. In Painting (`T`) the canvas tools paint the mask in grey. In Effecting (Mask > Edit mask) the mask toolbars' tools paint it. Escape ends a mask edit in Painting.
