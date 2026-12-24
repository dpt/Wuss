# [Wuss](https://github.com/dpt/Wuss) > tagging

Tagging shows a set of named tags, each with a use count, in the `wuss`
app. It shows them as a cloud or as a list. It is the test bed for the
tag cloud gadget.

The sources are:

- `apps/wuss/tasks/tagging/tagging.c`: the task, its menu and the name
  dialogue.
- `libraries/wuss/gadget/tagcloud.c`: the gadget, declared in
  `include/wuss/gadget/tagcloud.h`. It came from the tag cloud gadget in
  PrivateEye's AppEngine.

## Using it

![Tagging showing a cloud of tags](../images/tasks/tagging.png)

Run `wuss -t Tagging` (or pick Tagging from the Apps folder). The window
opens with 100 tags. Each tag has a random made-up name of one or two words
and a random count. The tags are not saved, so each start gives a new set.

The tag under the pointer is underlined. A SELECT or ADJUST click on a tag
highlights it, or removes its highlight. Highlighted tags are bold, in the
accent colour.

With scaling on, the count puts each tag in one of five bands, from faint to
full strength. Bitmap fonts cannot scale, so colour stands in for size.

### Menu

MENU over a tag makes it the current tag for the **Tag** row.

- **Display ⇒**:
  - **List** (`F2`) or **Cloud** (`F3`): columns as wide as the widest tag,
    or centred lines. Cloud is the default.
  - **Scaling off** (`F4`) or **Scaling on** (`F5`): shades the tags by
    count. On is the default.
  - **Sort by name** (`F6`) or **Sort by count** (`F7`): count sorts
    highest first. Name is the default.
  - **Selected first** (`Ctrl-F3`): puts the highlighted tags first.
- **Tag 'name' ⇒**: the tag under the pointer. The row is shaded when MENU
  was not over a tag.
  - **Rename...** (`Ctrl-R`): opens the name dialogue with the tag's name.
  - **Delete** (`Ctrl-K`): removes the tag.
- **New tag...** (`Ctrl-N`): opens the name dialogue to add a tag, with a
  count of 1.

The system's next-window key takes `F7` first, so the `F7` shortcut never
reaches Tagging. Use the menu to sort by count.

The name dialogue has **Cancel** and **Add** (or **Rename**). An empty name
does nothing. ADJUST on either button leaves the dialogue open. The task
holds up to 200 tags.

## Internals

The gadget owns no icons and draws the tags itself. The task passes it the
window's events. The gadget reflows the tags to the window's width when the
window opens or its layout changes.

The task keeps the tags and hands a copy to the gadget after each change.
The gadget reports a highlight change through a callback, so the task can
keep its own copy in step.

The name dialogue runs as a task of its own. The main task and the dialogue
task each free the shared block when the second of them quits.
