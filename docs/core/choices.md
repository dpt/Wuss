# Choices

The `wuss` app keeps the user's settings in one flat text file, the choices
file. A setting changed in Configuring, Display or Palette is written to it at
once. There is no Save button.

## Where the file is

| Platform    | Path                                            |
|-------------|-------------------------------------------------|
| macOS       | `~/Library/Application Support/Wuss/Choices`    |
| Linux       | `$XDG_CONFIG_HOME/wuss/Choices` (default `~/.config/wuss/Choices`) |
| Windows     | `%APPDATA%\Wuss\Choices`                        |
| RISC OS     | `<Choices$Write>.Wuss.Choices`                  |
| WebAssembly | MEMFS only: the choices last for the page       |

DPTLib's `path_user_config` gives the directory. `io/keyval.h` reads and
writes the file.

## Format

One `key = value` pair to a line. A line that starts with `#` is a comment.
The file holds only the settings that differ from the defaults. Each pair has
a comment above it that names its default.

```
# Wuss choices: only changed settings are listed
# default: no
mouse.swap_buttons = yes
# default: yes
windows.solid_drags = no
```

| Key                         | Values                               | Default |
|-----------------------------|--------------------------------------|---------|
| `display.width`             | 128–8192, the windowed width         | 640     |
| `display.height`            | 128–8192, the windowed height        | 480     |
| `display.depth`             | 1, 2, 4, 8, 15, 16, 32 or `grey`     | 4       |
| `display.scale`             | 0–16, window zoom; 0 lets the frontend pick | 0 |
| `display.fullscreen`        | `yes` or `no`                        | no      |
| `display.crt`               | `yes` or `no`                        | no      |
| `display.software_pointer`  | `yes` or `no`                        | no      |
| `mouse.swap_buttons`        | `yes` or `no`                        | no      |
| `mouse.reverse_scroll`      | `yes` or `no`                        | no      |
| `mouse.double_click_ms`     | 0–65535; 0 is wuss's default         | 0       |
| `mouse.double_click_px`     | 0–65535; 0 is wuss's default         | 0       |
| `mouse.drag_threshold_px`   | 0–65535; 0 is wuss's default         | 0       |
| `mouse.pointer_size`        | 0–4, an index into 11, 14, 17, 20, 23 | 1      |
| `windows.solid_drags`       | `yes` or `no`                        | yes     |
| `windows.snap_edges`        | `yes` or `no`                        | yes     |
| `windows.snap_safe_area`    | `yes` or `no`                        | yes     |
| `desktop.theme`             | a theme name                         | Default |
| `desktop.palette`           | a `*.hex` leafname, no extension     | the theme's |
| `desktop.font`              | a system font label, "Family Style"  | the theme's |
| `desktop.backdrop_fg`       | -1–15, a system palette index; -1 is the theme's backdrop | -1 |
| `desktop.backdrop_bg`       | 0–15, a system palette index         | 0       |
| `desktop.backdrop_pattern`  | a `screen_pattern_t` value           | 0       |
| `jottings.welcomed`         | `yes` once the welcome note is closed | no     |

The backdrop colours are system palette indices, not RGB. An index does not
depend on the screen depth, and it follows a palette change.

A theme pick clears `desktop.palette`, `desktop.font` and the backdrop, because
the theme brings its own. A palette, font or theme that is no longer present
falls back to the default.

## Errors

Wuss never refuses to start because of the file. A missing file is no error. A
line that is not a pair, an unknown key or a bad value is skipped with a
logged warning, and the default stays. Unknown keys are dropped on the next
write.

If a write fails, the first failure in a session shows an error report. Later
ones are only logged.

## Precedence

The defaults come first, then the choices file, then the command line. A
command-line option changes only the live setting. It is never written back.

A run with `--script` ignores the choices file and never writes it, so a
headless run does not depend on the user's settings.

When several copies of Wuss run, the last to write wins.

## Reset

The **Defaults** item in the Configuring window asks for confirmation. OK
deletes the choices file and puts every setting back to its default at once,
including the screen mode, theme and full screen. The zoom stays until the
next start, when the frontend picks its own.

## Not kept

Start-up tasks and window positions are not choices. Pinned icons are not
choices either: the [Pinboard](../tasks/pinboard.md) saves them in its own file, `Pins`,
in the same directory. **Defaults** leaves that file alone.
