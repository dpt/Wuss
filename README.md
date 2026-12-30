# Wuss

version 0.32.0

[![Build status](https://github.com/dpt/Wuss/actions/workflows/ci.yml/badge.svg)](https://github.com/dpt/Wuss/actions)

© David Thomas, 2020-2026

## Overview

At its core Wuss is a window manager library, written in portable C99. It handles window creation, z-ordering, mouse routing and dirty-region redraw, and it hands the drawing of window contents to its clients, which it calls tasks. On top of that core sit optional layers: window furniture, icons, a RISC OS-style icon bar, pop-up menus, gadgets and shared dialogues such as Save As and the colour picker.

On top of the library we have built the interactive `wuss` app (`apps/wuss/`): a small desktop that hosts more than 40 tasks. Image tasks include [Painting](https://github.com/dpt/Wuss/blob/main/docs/tasks/painting.md), [Effecting](https://github.com/dpt/Wuss/blob/main/docs/tasks/effecting.md), [Dithering](https://github.com/dpt/Wuss/blob/main/docs/tasks/dithering.md), [Texturing](https://github.com/dpt/Wuss/blob/main/docs/tasks/texturing.md) and [Viewing](https://github.com/dpt/Wuss/blob/main/docs/tasks/viewing.md). Text tasks include [Lettering](https://github.com/dpt/Wuss/blob/main/docs/tasks/lettering.md) (a bitmap font editor), [Jottings](https://github.com/dpt/Wuss/blob/main/docs/tasks/jottings.md) (Markdown notes), [Reading](https://github.com/dpt/Wuss/blob/main/docs/tasks/reading.md) and [Tagging](https://github.com/dpt/Wuss/blob/main/docs/tasks/tagging.md). [Filing](https://github.com/dpt/Wuss/blob/main/docs/tasks/filing.md), the [Pinboard](https://github.com/dpt/Wuss/blob/main/docs/tasks/pinboard.md), [Configuring](https://github.com/dpt/Wuss/blob/main/docs/tasks/configuring.md), [Hexing](https://github.com/dpt/Wuss/blob/main/docs/tasks/hexing.md) and the [Task Manager](https://github.com/dpt/Wuss/blob/main/docs/tasks/taskmanager.md) make up the system and utilities, and there are games and toys besides.

The app runs on macOS, Linux and Windows through SDL3, natively on RISC OS and in a web browser through WebAssembly. [Try it in your browser](https://dpt.github.io/Wuss/). Themes change its look, and an optional CRT effect gives it the feel of an old monitor. The keys are in [`wuss-keys.md`](https://github.com/dpt/Wuss/blob/main/docs/core/wuss-keys.md). More notes are in [`docs/core/`](https://github.com/dpt/Wuss/tree/main/docs/core) and [`docs/tasks/`](https://github.com/dpt/Wuss/tree/main/docs/tasks).

Wuss began as part of [DPTLib](https://github.com/dpt/DPTLib). It still uses DPTLib for bitmaps, fonts, geometry and the other basics. CMake fetches DPTLib automatically.

![The wuss app showing a dithered image in Painting, with the palette window open](docs/images/screenshot.png)

## Modules

- [`wuss/wuss.h`](https://github.com/dpt/Wuss/blob/main/include/wuss/wuss.h) — minimal window manager {[docs](https://github.com/dpt/Wuss/blob/main/docs/core/wuss.md)}
  - [`wuss/window.h`](https://github.com/dpt/Wuss/blob/main/include/wuss/window.h) — window creation, positioning, sizing and client delegation
  - [`wuss/task.h`](https://github.com/dpt/Wuss/blob/main/include/wuss/task.h) — tasks: the clients of windows
  - [`wuss/message.h`](https://github.com/dpt/Wuss/blob/main/include/wuss/message.h) — inter-task messaging
  - [`wuss/toolsprites.h`](https://github.com/dpt/Wuss/blob/main/include/wuss/toolsprites.h) — window furniture sprites cut from a sheet
  - [`wuss/icon.h`](https://github.com/dpt/Wuss/blob/main/include/wuss/icon.h) — work-area icons
  - [`wuss/icon-spec.h`](https://github.com/dpt/Wuss/blob/main/include/wuss/icon-spec.h) — fill helpers for common icon shapes
  - [`wuss/iconbar.h`](https://github.com/dpt/Wuss/blob/main/include/wuss/iconbar.h) — RISC OS-style icon bar
  - [`wuss/menu.h`](https://github.com/dpt/Wuss/blob/main/include/wuss/menu.h) — pop-up menus
  - [`wuss/menu-desc.h`](https://github.com/dpt/Wuss/blob/main/include/wuss/menu-desc.h) — build a menu tree from a descriptor string
  - [`wuss/gadget/colourset.h`](https://github.com/dpt/Wuss/blob/main/include/wuss/gadget/colourset.h) — titled colour well with a colour menu
  - [`wuss/gadget/gridview.h`](https://github.com/dpt/Wuss/blob/main/include/wuss/gadget/gridview.h) — glyph and label grid
  - [`wuss/gadget/nodeview.h`](https://github.com/dpt/Wuss/blob/main/include/wuss/gadget/nodeview.h) — node graph editor
  - [`wuss/gadget/rubberband.h`](https://github.com/dpt/Wuss/blob/main/include/wuss/gadget/rubberband.h) — drag-out selection box
  - [`wuss/gadget/stringset.h`](https://github.com/dpt/Wuss/blob/main/include/wuss/gadget/stringset.h) — field with a pop-up menu of fixed strings
  - [`wuss/gadget/swatches.h`](https://github.com/dpt/Wuss/blob/main/include/wuss/gadget/swatches.h) — grid of colour swatches
  - [`wuss/gadget/tagcloud.h`](https://github.com/dpt/Wuss/blob/main/include/wuss/gadget/tagcloud.h) — cloud or list of tags
  - [`wuss/gadget/treeview.h`](https://github.com/dpt/Wuss/blob/main/include/wuss/gadget/treeview.h) — collapsible tree of text
  - [`wuss/component/dialogue.h`](https://github.com/dpt/Wuss/blob/main/include/wuss/component/dialogue.h) — interactive dialogue base class
  - [`wuss/component/saveas.h`](https://github.com/dpt/Wuss/blob/main/include/wuss/component/saveas.h) — RISC OS-style drag-and-drop Save As dialogue
  - [`wuss/component/dcs.h`](https://github.com/dpt/Wuss/blob/main/include/wuss/component/dcs.h) — Discard/Cancel/Save dialogue
  - [`wuss/component/error.h`](https://github.com/dpt/Wuss/blob/main/include/wuss/component/error.h) — error report window
  - [`wuss/component/info.h`](https://github.com/dpt/Wuss/blob/main/include/wuss/component/info.h) — label and value grid dialogue
  - [`wuss/component/proginfo.h`](https://github.com/dpt/Wuss/blob/main/include/wuss/component/proginfo.h) — shared program information dialogue
  - [`wuss/component/scaleview.h`](https://github.com/dpt/Wuss/blob/main/include/wuss/component/scaleview.h) — Scale view dialogue
  - [`wuss/component/colourmenu.h`](https://github.com/dpt/Wuss/blob/main/include/wuss/component/colourmenu.h) — menu of the system palette colours
  - [`wuss/component/colourpicker.h`](https://github.com/dpt/Wuss/blob/main/include/wuss/component/colourpicker.h) — true-colour colour picker dialogue
  - [`wuss/component/colourramp.h`](https://github.com/dpt/Wuss/blob/main/include/wuss/component/colourramp.h) — colour ramp editor dialogue
  - [`wuss/component/fontmenu.h`](https://github.com/dpt/Wuss/blob/main/include/wuss/component/fontmenu.h) — menu of the available bitmap fonts

## Tasks

The `wuss` app groups its tasks as the Apps menu does. The sources are in [`apps/wuss/tasks/`](https://github.com/dpt/Wuss/tree/main/apps/wuss/tasks).

- **Games**
  - Ball — bouncing ball
  - Chase H.Q. — the [ZX Spectrum game port](https://github.com/dpt/ChaseHQ) (desktop only)
  - The Great Escape — the [ZX Spectrum game port](https://github.com/dpt/The-Great-Escape-in-C) (desktop only)
  - [Minesweeping](https://github.com/dpt/Wuss/blob/main/docs/tasks/minesweeping.md) — minesweeper
  - Sudoku — sudoku
- **Image**
  - [Dithering](https://github.com/dpt/Wuss/blob/main/docs/tasks/dithering.md) — error-diffusion dithering
  - [Effecting](https://github.com/dpt/Wuss/blob/main/docs/tasks/effecting.md) — bitmap effects
  - [Framing](https://github.com/dpt/Wuss/blob/main/docs/tasks/framing.md) — arrange images on a page
  - Gradient — gradient fills
  - [Orbing](https://github.com/dpt/Wuss/blob/main/docs/tasks/orbing.md) — lit sphere designer
  - [Painting](https://github.com/dpt/Wuss/blob/main/docs/tasks/painting.md) — bitmap painting
  - [Resizing](https://github.com/dpt/Wuss/blob/main/docs/tasks/resizing.md) — image resizing
  - [Viewing](https://github.com/dpt/Wuss/blob/main/docs/tasks/viewing.md) — bitmap viewer
- **Textures**
  - [Bordering](https://github.com/dpt/Wuss/blob/main/docs/tasks/bordering.md) — tiles for the border between two textures
  - [Extracting](https://github.com/dpt/Wuss/blob/main/docs/tasks/extracting.md) — a tile cut from a photograph
  - [Synthesising](https://github.com/dpt/Wuss/blob/main/docs/tasks/synthesising.md) — textures grown from a sample image
  - [Texturing](https://github.com/dpt/Wuss/blob/main/docs/tasks/texturing.md) — tileable procedural textures
- **Tests**
  - Icons — work-area icons
  - Keys — key input
  - Compositing — Porter-Duff compositing
- **Text**
  - [Chars](https://github.com/dpt/Wuss/blob/main/docs/tasks/chars.md) — bitmap font glyph grid with a font picker
  - [Jottings](https://github.com/dpt/Wuss/blob/main/docs/tasks/jottings.md) — sticky notes in Markdown
  - [Lettering](https://github.com/dpt/Wuss/blob/main/docs/tasks/lettering.md) — bitmap font editor
  - [Reading](https://github.com/dpt/Wuss/blob/main/docs/tasks/reading.md) — Markdown and text file reader
  - [Tagging](https://github.com/dpt/Wuss/blob/main/docs/tasks/tagging.md) — tag cloud
- **Utilities**
  - Clock — analogue clock
  - [Configuring](https://github.com/dpt/Wuss/blob/main/docs/tasks/configuring.md) — startup settings
  - [Hexing](https://github.com/dpt/Wuss/blob/main/docs/tasks/hexing.md) — hex editor
  - Pooling — system sprite pool viewer
  - Shortcuts — keyboard and mouse shortcut list
- **Toys**
  - Checker — checkerboard
  - Curving — draggable Bézier curve
  - Doughnut — spinning doughnut torus
  - Duckling — desk pet duck that roams the backdrop
  - Fern — parameterised Barnsley fern
  - Fireworks — particle explosions
  - Flowing — fluid simulation drawn in characters or pixels
  - Greebling — random-scatter greebling pattern
  - Oscillating — Lissajous figures
  - Saturn — the Elite loading-screen planet
  - Sofa — rotating wireframe sofa and spaceship
  - [Sparking](https://github.com/dpt/Wuss/blob/main/docs/tasks/sparking.md) — looping particle animations
- **System**
  - Display — display mode picker
  - Palette — desktop palette swatch grid
  - [Pinboard](https://github.com/dpt/Wuss/blob/main/docs/tasks/pinboard.md) — backdrop window of pinned files
  - [Filing](https://github.com/dpt/Wuss/blob/main/docs/tasks/filing.md) — directory display and drag-save target
- **Icon bar**
  - Apps — folder that lists the launchable tasks
  - [Task Manager](https://github.com/dpt/Wuss/blob/main/docs/tasks/taskmanager.md) — "Tasks" icon that owns the Wuss menu

## Building

Use CMake with Ninja or Make. Give each configuration its own build directory, e.g.:

```
cmake -B build-asan -G Ninja -DCMAKE_BUILD_TYPE=Debug -DBUILD_TESTS=YES -DUSE_ASAN=YES
cmake --build build-asan --target WussTest

cmake -B build-sdl -G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_APPS=ON
cmake --build build-sdl --target wuss
```

Requires libpng and libjpeg. The app also needs SDL3. Useful options:

- `BUILD_TESTS` — the test binary
- `BUILD_APPS` — the interactive `wuss` app
- `USE_ASAN` — AddressSanitizer and UBSan
- `WUSS_FURNITURE`, `WUSS_ICONBAR`, `WUSS_ICONS`, `WUSS_MENUS`, `WUSS_GADGETS`, `WUSS_COMPONENTS` — subsystems (all default ON)
- `WUSS_MACOS_BUNDLE` — build a self-contained `Wuss.app` (assemble it with `cmake --install`)

To build against a local DPTLib checkout instead of the pinned release, add `-DFETCHCONTENT_SOURCE_DIR_DPTLIB=../DPTLib`.

The bitmap fonts come from DPTLib: configuring links `resources/bmfonts` to DPTLib's copy.

Build the WebAssembly app with `emcmake` and serve the build directory. Build for RISC OS with a GCCSDK toolchain file. [AGENTS.md](AGENTS.md) gives the steps for each.

## Testing

Run from the repository root:

```
./build-asan/WussTest-debug -resources .
```

(Release builds name the binary `WussTest`.) Name tests to run a subset, e.g. `wuss wuss-menu`. When all tests pass, the binary prints:

```
++ Tests completed in 0.9909s: N of N tests passed.
```
