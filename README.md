# Wuss

version 0.30.0

[![Build status](https://github.com/dpt/Wuss/actions/workflows/ci.yml/badge.svg)](https://github.com/dpt/Wuss/actions)

© David Thomas, 2020-2026

## Overview

Wuss is a minimal window manager written in portable C99. It handles window creation, z-ordering, mouse routing, dirty-region redraw and client-delegated content. On top of that core sit optional layers: window furniture, icons, menus, gadgets and shared components.

Wuss began as part of [DPTLib](https://github.com/dpt/DPTLib). It still uses DPTLib for bitmaps, fonts, geometry and the other basics. CMake fetches DPTLib automatically.

![The wuss app showing a dithered image in Painting, with the palette window open](docs/images/screenshot.png)

## Modules

- [`wuss/wuss.h`](https://github.com/dpt/Wuss/blob/main/include/wuss/wuss.h) — minimal window manager {[docs](https://github.com/dpt/Wuss/blob/main/docs/windowing/wuss.md)}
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

The interactive `wuss` app (`apps/wuss/`) hosts more than 40 tasks, including [Painting](https://github.com/dpt/Wuss/blob/main/docs/windowing/painting.md), Lettering, Effecting, Texturing, Filing and Jottings. [Try it in your browser](https://dpt.github.io/Wuss/). The keys are in [`wuss-keys.md`](https://github.com/dpt/Wuss/blob/main/docs/windowing/wuss-keys.md). More notes are in [`docs/windowing/`](https://github.com/dpt/Wuss/tree/main/docs/windowing).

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
