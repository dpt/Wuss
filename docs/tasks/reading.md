# [Wuss](https://github.com/dpt/Wuss) > reading

Reading shows Markdown and plain text files in the `wuss` app. The text
wraps to the window's width, in a bitmap font that you choose.

The sources are:

- `apps/wuss/tasks/reading/reading.c`: the window, menu and file loading.
- `apps/wuss/tasks/common/mdfamily.c`: the font family and its faces.
- `apps/wuss/tasks/common/textstyle.c`: the Spacing dialogue and the
  Alignment and Colours submenus. Lettering uses them too.

DPTLib's `text/mdtext.h` lays out and draws the text.

## Using it

![Reading showing a Markdown file](../images/tasks/reading.png)

Drop a text file on the Reading icon, or double-click one in Filing, to
open it in a new window. Drop another file on the window to show that one
in its place.

A file whose name ends in `.md` is read as Markdown. Any other file is
plain text. Each Markdown style has its own face:

- Bold, italic and bold italic use the font's own faces.
- Headings of levels 1 to 3 use larger DPT-Digits faces, where these are
  taller than the font. Other headings use the font's Bold face.
- Code uses a monospaced RISC OS system face.

A style whose face is missing shows in a fixed tint. Lists, links and quotes
show as their source text.

Reading refuses a file that holds a NUL byte, as it is not text. It reports
"<file> is not a text file", or "Cannot read <file>" if the file does not
load. A file dropped on the icon that does not load opens no window.

Reading has one key, `R`, which is Reset on the menu. Click the window first, to
give it the input focus.

### Menu

- **Font ⇒**: the font families in `resources/bmfonts`, by family and then
  style. The shown family is ticked. Until you pick one, Reading uses the
  system font, and follows it when it changes.
- **Spacing ⇒**: a dialogue that sets the extra pixels after each letter (-2
  to 16) and each word (-2 to 32). Default puts both back to 0.
- **Alignment ⇒**: Left, Centre or Right, for each line. Left is the
  default.
- **Colours ⇒**: **Foreground** and **Background** open the shared colour
  menu. Background fills the whole window. It also offers None, which uses
  the standard window colour. Black on white is the default.
- **Reset**: puts the font, spacing, alignment and colours back as a new
  window has them.

## Internals

`mdtext` caches the layout. It lays the text out again only when the text,
a font, the spacing, the leading, the alignment or the width changes. So a redraw can
call `mdtext_layout` each time at little cost.

The document height is the sum of the line heights (`mdtext_height`), as a
line with a larger face is taller. Reading sets the height on an idle
event, not in a redraw, as `wuss_window_set_doc` invalidates the content.
The document is as wide as the screen allows, so the window can be widened
and the text reflows.

On RISC OS every leafname matches `.md`, so Reading reads every file there
as Markdown.
