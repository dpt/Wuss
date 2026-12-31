# [Wuss](https://github.com/dpt/Wuss) > jottings

Jottings puts sticky notes on the desktop of the `wuss` app. A note is
Markdown. It shows rendered until you edit it, then it shows its source.
Pin a note to the backdrop to keep it in your Notes directory.

The source is `apps/wuss/tasks/jottings/jottings.c`. DPTLib's `text/mdtext`
renders the Markdown, as it does for Reading. `apps/wuss/tasks/common/mdfamily.c`
supplies the shared font menu.

For how notes meet the Pinboard, see "Jottings notes" in
[Backdrop](../core/backdrop.md).

## Using it

![A Jottings note with its menu open](../images/tasks/jottings.png)

Click the Jottings icon to make a blank note. A new note takes keys at
once. A note's window has a close box, a back box and a resize box. Its
title is the note's first line, without any leading `#`.

On first start, Jottings opens a welcome note. Once you close or delete
it, it does not open again.

### Menu

- **New note**: makes a blank note.
- **Colours ⇒**: the note's paper colour. The note keeps the colour as RGB,
  so it stays the same after a change of palette.
- **Font ⇒**: the font family for this note. Until you pick one, the note
  follows the system font.
- **Edit**: switches between the rendered note and its source. The row is
  ticked while you edit.
- **Pin to backdrop**: saves the note in the Notes directory and pins it.
  The note window stays open. "No pinboard is running" means the pin
  bounced. The file stays.
- **Delete**: closes the note. If the note has a file, a box asks first,
  then deletes the file. A pin of it stays on the backdrop.

### Editing

Double-click a rendered note to edit it. The caret goes near the point you
clicked. It is near, not exact, because the source also shows the Markdown
marks. Click to move the caret. `Escape` stops editing.

The caret is red while the note has the input focus and grey when it does
not. The editing keys are in "Text editing (Jottings)" in
[wuss-keys](../core/wuss-keys.md). There is no selection and no clipboard.

### Files

A pinned note's file is named from its title: letters, digits and `-`, with
`_` for spaces. A note never overwrites a file it did not write. It adds
`-2`, `-3` and so on until the name is free. The file keeps its name after
the title changes.

A note with a file saves to it when editing stops and when the note
closes. A note without a file is lost when it closes.

Jottings opens Markdown files from the Notes directory only. Other Markdown
files go to Reading. Filing's **Open with** also offers Jottings for text
files.

ADJUST on the close box opens the directory that holds the note's file. For
a note with no file, it opens the Notes directory.

## Internals

Each note is a task of its own, made with `wuss_task_create` and set to
close when its window closes. The note block holds the source, the caret,
the paper colour and its `jotting_FLAG_*` flags: editing, dirty and welcome.

The `claims` hook in `taskapp_desc_t` takes only paths in the Notes
directory. Jottings starts before Reading, so it sees each DataOpen first.

The Font row borrows the shared font menu. Another task can rebuild that
menu at a new address, so the note fetches it again before each open.

On RISC OS, `path_user_data` makes `Wuss/Notes` one leaf, as `/` is the
extension separator there. Note files have no `.md` extension.
