# AGENTS.md

This file gives guidance to coding agents (Claude Code, Codex, etc.) that work with code in this repository.

## Overview

Wuss is a minimal window manager in C99. It handles window creation, z-ordering, mouse routing, dirty-region redraw and client-delegated content. Its layers are core, furniture, icons, menus, gadgets and components, under `libraries/wuss/`. The interactive `wuss` app and its tasks live under `apps/wuss/`. Wuss targets desktop (Linux/macOS/Windows), WebAssembly and RISC OS (through GCCSDK).

Wuss began as part of [DPTLib](https://github.com/dpt/DPTLib). It uses DPTLib for everything below the window manager (bitmaps, bmfont, geometry, regions, streams, `result_t`, debug macros).

- CMake fetches DPTLib with `FetchContent`. `GIT_TAG` in `CMakeLists.txt` sets the pin. Read that line for the current form (tag, commit hash or branch). Do not assume it.
- To work on both repos at once, configure with `-DFETCHCONTENT_SOURCE_DIR_DPTLIB=../DPTLib`. CMake then uses the local checkout.
- A change that needs a new DPTLib feature lands in DPTLib first. Bump the pin to the new DPTLib commit or tag as part of the same work, and say so. The local-checkout override hides a stale pin. Fetched builds stay broken until the pin moves. If the pin changes form, correct the first bullet in the same change.

The bitmap fonts in `resources/bmfonts` come from DPTLib. Configuring creates a symlink to the fetched DPTLib's `resources/bmfonts`. Where links fail, it makes a copy. Git ignores the result.

## Build

Each config has its own build directory. There is **no** plain `build/`. Never run `./build/WussTest` or `cmake --build build`.

- `build-asan/` — **default**. Debug, tests (`BUILD_TESTS=YES`), ASan + UBSan on (`USE_ASAN=YES`). Use this directory unless told otherwise.
- `build-sdl/` — Release, ASan on, tests and apps on (`BUILD_APPS=ON`). Use it for the interactive `wuss` app (target `wuss`) and for anything under `apps/wuss/tasks/`.
- `build-wuss-min/` — Release, tests with `WUSS_FURNITURE=OFF`. It checks that the subsystem options still build when trimmed. If it is missing, configure with `cmake -B build-wuss-min -G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTS=YES -DWUSS_FURNITURE=OFF -DFETCHCONTENT_SOURCE_DIR_DPTLIB=../DPTLib`.
- RISC OS: GCCSDK cross build through `cmake/riscos.cmake`. No build directory exists for it. Leave it alone unless you work on RISC OS.
- `build-macos/` — Release, no ASan, `WUSS_MACOS_BUNDLE=ON`. It makes a self-contained `Wuss.app`. If it is missing, follow these steps:
  1. Configure with `cmake -B build-macos -G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_APPS=ON -DWUSS_MACOS_BUNDLE=ON -DFETCHCONTENT_SOURCE_DIR_DPTLIB=../DPTLib`.
  2. Build with `cmake --build build-macos --target wuss`.
  3. Assemble with `cmake --install build-macos --prefix "$PWD/build-macos/dist"`. This step copies `resources/` (without `test` and `sources`) and DPTLib's bmfonts into the bundle. `strip` removes the executable's symbols. The copy in the build directory keeps them. `fixup_bundle` copies the Homebrew dylibs into `Contents/Frameworks`. Then `codesign` signs the bundle ad hoc.
  4. Run `open build-macos/dist/Wuss.app`. The app finds its resources in `Contents/Resources` through `SDL_GetBasePath`. `--resources` still overrides that.

  Do not turn on `USE_ASAN` here, or `fixup_bundle` also copies the ASan runtime. The bundle is for one architecture and has no Developer ID signature or notarisation. The icon is `apps/wuss/macos/wuss.icns`, made from `resources/wuss-large.png` with `sips` and `iconutil`.
- `build-emscripten/` — WebAssembly build of the `wuss` app. If it is missing, follow these steps:
  1. Configure with `emcmake cmake -B build-emscripten -G Ninja -DBUILD_APPS=ON -DBUILD_TESTS=OFF`.
  2. Build with `cmake --build build-emscripten --target wuss`.
  3. Serve the directory (e.g. `python3 -m http.server -d build-emscripten`) and open `wuss.html`.

  This build uses Emscripten's bundled SDL3, libpng and libjpeg ports (`-sUSE_SDL=3`, `-sUSE_LIBPNG=1`, `-sUSE_LIBJPEG=1`). The browser owns the main loop through `emscripten_set_main_loop_arg`. The build packs `resources/` into `wuss.data` and mounts it at MEMFS `/resources`. `.github/workflows/pages.yml` publishes this build.

CMake options:

- `BUILD_APPS`: the `wuss` app. It needs `WUSS_FURNITURE` and `WUSS_COMPONENTS`, and SDL3 off RISC OS.
- DPTLib's own options (`USE_FORTIFY`, `DPTLIB_IMAGES_READ_ONLY`) pass through.

`BUILD_APPS` turns on DPTLib's `DPTLIB_CRT` off RISC OS, with `DPTLIB_CRT_VULKAN` off. Wuss cannot recreate its window to reclaim a swapchain on Linux.

`BUILD_APPS` also turns on `DPTLIB_ALLOC_COUNT`, unless `USE_FORTIFY` is set. In all code that links DPTLib, `malloc`, `calloc`, `realloc`, `free` and `strdup` then become macros for the counting allocator. Such blocks must not cross to or from uninstrumented code (libc, SDL, the fetched game libraries).

This project never builds DPTLib's tests. `PROJECT_IS_TOP_LEVEL` guards DPTLib's test block.

Configure a directory again only if its `CMakeCache.txt` is missing or you change options:
```
cmake -B build-asan -G Ninja -DCMAKE_BUILD_TYPE=Debug -DBUILD_TESTS=YES -DUSE_ASAN=YES -DFETCHCONTENT_SOURCE_DIR_DPTLIB=../DPTLib
```

Build:
```
cmake --build build-asan --target WussTest
cmake --build build-sdl --target wuss    # interactive app
```

The library target is `WussLib`, so that its name does not clash (case-insensitively) with the `wuss` executable. It requires libpng and libjpeg through DPTLib.

## Testing

Run from the **repo root**, so that `-resources .` resolves the fixture files:
```
./build-asan/WussTest-debug -resources .
```

To run a subset, name the tests. The names come from the `tests[]` table in `apps/test/main.c` (e.g. `wuss`, `wuss-menu`, `wuss-pointer`):
```
./build-asan/WussTest-debug -resources . wuss wuss-menu
```

The binary name has a per-config suffix. Debug directories (`build-asan/`) make `WussTest-debug`. Release directories (`build-sdl/`, `build-wuss-min/`) make plain `WussTest`. The CMake target is `WussTest` in both cases.

On success the binary prints `++ Tests completed in Ns: N of N tests passed.`

To drive the real `wuss` app headless:

1. Write a script. The commands are `move`, `click`, `wheel`, `key`, `wait N`, `dump`, `png FILE` and `quit`. See `apps/wuss/script.h`.
2. From the repo root, run `SDL_VIDEODRIVER=dummy build-sdl/wuss --script FILE`.

To check that every task still starts, build `build-sdl/wuss` and run `tools/smoke.sh` (about 30 s). It drives each task headless and fails on a crash, a hang, a sanitiser error or a missing window. Name tasks to run only those.

`png` dumps the framebuffer, not the desktop. For the Painting task, see `apps/wuss/AGENTS.md`.

### Adding a new test

1. Write `libraries/wuss/<area>/test/<module>-test.c` (or put it beside a task under `apps/wuss/tasks/`). It exposes a `result_t <module>_test(const char *resources)`.
2. Declare it as `extern testfn_t <module>_test;` in `include/wuss/test/all-tests.h`.
3. Add `{ "<module>", <module>_test }` to the `tests[]` table in `apps/test/main.c`.
4. Add the new `.c`/`.h` files to `TEST_SOURCES` in `CMakeLists.txt`.

## Architecture

**Layout.** Public headers are in `include/wuss/`, with Doxygen comments. The implementation is in `libraries/wuss/<layer>/`, often one function per file. Each layer can have a private `impl.h` for opaque structs and internal-only declarations. Add each new source or header file by hand to the matching `set(WUSS_..._SOURCES ...)` list in `CMakeLists.txt`. CMake does not glob.

**Internal naming.**

- A function declared in a private `impl.h`, and not in the public header, uses a double-underscore prefix, e.g. `wuss__titlebar_height_for`.
- Internal-only enum constants use the module's normal single-underscore style, as public enums do (e.g. `wuss_WINDOW_STATE_TOGGLED`).
- Some per-instance internal state is not part of the public appearance API (e.g. the toggled and maximised state of `struct wuss_window`). Keep that state in a bitflags enum with `wuss__window_*` accessor helpers. Do not use loose `int` or `bool` fields. The enum leaves room for new flags without a bigger struct.

**Error handling.** Functions return DPTLib's `result_t`. Wuss codes are `result_WUSS_*` in `include/wuss/wuss.h`. They start at `result_BASE_WUSS`, which DPTLib's `base/result.h` reserves. Use `wuss_result_string(rc)`, not `result_string(rc)`, so that Wuss codes get readable text. For all other codes it falls back to DPTLib's text.

**Debug and logging.** DPTLib's `base/debug.h` supplies `logf_info/warning/error/fatal/abort`. It also supplies `check(err)` (log, then `goto failure`) and `sentinel` (unreachable-code marker). When `NDEBUG` is set, the compiler removes `check` and `sentinel` entirely. Do not rely on their side effects in release builds.

**Docs.** `docs/core/` for the window manager and app-wide standards (start at `wuss.md`), `docs/tasks/` for one doc per task (after a visible change to a task, run `tools/screenshots.sh NAME` to remake its screenshot), `docs/adr/` for decisions, `CONTEXT.md` for the domain glossary.

**RISC OS.** The toolchain file sets `TARGET_RISCOS`. That makes DPTLib fetch and build zlib, libpng and libjpeg-turbo from source. It also links OSLib from `$GCCSDK_INSTALL_ENV` and applies `riscos_set_flags()`. The `wuss` app uses `apps/wuss/frontend-riscos.c` instead of SDL.

## Code style

- C99, `-Wall -Wextra -pedantic`. Allman brace style, 2-space indentation, tabs converted to spaces. See `.astylerc` and `.editorconfig`. astyle is the formatter of record, but the user runs it. Never run astyle yourself. Format edits by hand.
- Declare variables at the top of each scope, in order of first use. The code follows pre-C99 style throughout, although the standard is C99. Exception: always declare a `result_t` status local (`rc`, `err`, `crc`, ...) first in its block, before the use-ordered locals.
- File header comment format: `/* filename.c -- one-line description */`.
- Section breaks within files use `/* ----- ... ----- */` rule comments.
- Public API docs use Doxygen (`\file`, `\param`, `\return`).
- Edit `.c`/`.h` files with the Edit tool. Never rewrite them with a script: no `sed -i`, no `perl -pi`, no `python3`/`awk` heredoc that replaces strings. This rule applies in this repo and in DPTLib. Such splices corrupt the Allman/2-space layout. You cannot check them without reading the file again. To inspect exact bytes or indentation, Read the file. Do not use `cat -A` or `cat -v`.
- After you edit any `.c`/`.h` function prototype or definition, run `python3 tools/fmt/wrap_protos.py <file>`.
- After you edit a header's Doxygen, run `python3 tools/fmt/wrap_doxygen.py <file>`. Skip vendored headers.
- Before you commit any `.c`/`.h` changes, run these tools on the same files, together with `wrap_protos.py` and `wrap_doxygen.py`:
  - `python3 tools/fmt/realign_decls.py <file>` (aligns declaration blocks).
  - `python3 tools/fmt/balance_braces.py <file>` (if one branch of an `if`/`else` chain has braces, it braces all branches).
- Each `tools/fmt` script takes several paths as separate arguments: `python3 tools/fmt/realign_decls.py a.c b.h`. Check that each one exits 0. A traceback means the formatting did not run.

## Reuse DPTLib

Before you write your own code, grep DPTLib's `include/` (the fetched copy, or `../DPTLib/include`) for an existing helper. Do not write new versions of these:

- Growable arrays: `array_grow` / `array_shrink` / `array_delete_element(s)` (`utils/array.h`). Never write a bare `realloc` doubling block. Also check `datastruct/vector.h`, `list.h`, `hash.h` and `bitvec.h` before you write a new container.
- `MIN` / `MAX` / `CLAMP` / `SWAP` / `NELEMS` / `NOT_USED` / `DIVIDE_ROUNDING_UP` (`base/utils.h`). These are macros that evaluate their arguments more than once. Never pass an argument with a side effect, such as an `rng_range` call or `i++`. Put the value in a local first.
- Sorted lookup: `utils/bsearch.h`. Maths and fixed point: `utils/maths.h`, `utils/fxp.h`.
- Rectangles: `box_t` helpers in `geom/box.h` (`box_intersection`, `box_is_empty`, `box_list_add`, `BOX_INIT`...). Line clipping: `geom/line.h`.
- Pixel sets and polygons: `geom/region.h`. It stores sparse per-row runs and does box fill, even-odd polygon fill, contains and outline. Do not use dense per-pixel masks. Do not write scanline fills.
- Bitmap compression: `bitmap_compress` / `bitmap_decompress` (`framebuf/bitmap.h`). Drawing primitives: `framebuf/screen.h`.
- Painting marks (strokes, brushes, spray, shapes, paths, flood fill) on any screen, y8 included: `framebuf/paint.h`. Blends and effects, including `effects_blend_mask`: `framebuf/effects.h`. A mask is a `pixelfmt_y8` bitmap (`docs/adr/0004-masks-are-y8-bitmaps.md`). Do not write per-pixel blend loops.
- File paths:
  - Build paths with `pathf` (`io/path.h`) from `/`-separated pieces. Never use a raw `snprintf("%s/%s")`. RISC OS needs `.` separators and no extension.
  - `pathf` returns one shared static buffer. Copy the result before the next call.
  - Use `path_leaf`, `path_leaf_valid`, `path_leaf_strip_ext` and `path_is_full`, not `strrchr(path, '/')`.
  - A leaf can contain `.` (for example, an entry in a directory listing). `pathf` damages such a leaf. To join a directory and such a leaf, use `path_join`.
- Errors: `result_t` codes and `check` / `sentinel` (`base/result.h`, `base/debug.h`).

A new helper that does not depend on wuss belongs in DPTLib. Put it in the matching library area, with a test. Do not put it in Wuss, the `wuss` app or a task.

## Keyboard shortcuts

A change can add, remove, rebind or rename a key or a mouse action. The key can be a system chord, a writable field key, a task's menu shortcut or a direct key. In the same change, update these two places, so that the Shortcuts app stays accurate:

- the `shortcuts[]` table in `apps/wuss/tasks/shortcuts/shortcuts.c`
- `docs/core/wuss-keys.md`.

A new task with keys gets its own group in the table. Leave out a task's key when a system chord shadows it. That key never reaches the task.

## Menus

Before you build or change any task menu, read `apps/wuss/AGENTS.md` and `docs/core/menu-standard.md`.

## Partial updates

When you add a feature that changes what a window shows, always consider partial updates, and implement them. Redraw only what changed:

- Pass the changed box to `wuss_window_invalidate`. For something that moves or changes size, cover its old box and its new box.
- Use `wuss_window_invalidate_visible` only when all the content can change (e.g. a new image, scale or palette).
- Limit the work behind the redraw to the same box where you can (e.g. a cached bitmap or tint).
- In a scaled view, convert the box with `screen_scale_to_dst` (`framebuf/screen.h`), so that rounding leaves no stale pixels.
- Check the result against a full redraw: take a `png` of each in the headless app and compare them.

If a partial update is not practical, say why when you report the work.

## Input focus

A transient dialogue that takes the input focus borrows it with `wuss__window_borrow_focus` (`libraries/wuss/core/windows.h`). This records the old focus owner as the dialogue's focus lender. Hiding the dialogue gives the focus back. Do not save and restore the focus yourself. Do not add a closing hook to clear a saved pointer: `wuss_window_destroy` already forgets a lender that closes.

A window that a menu shows (an item's `window` field, or `wuss_menu_open_window`) already borrows the focus if it has a writable. Do not borrow again in its task. See "Input focus" in `docs/core/wuss.md`.

## Commit messages

Use [Conventional Commits](https://www.conventionalcommits.org/): `<type>[optional scope]: <description>`, e.g. `fix(menu): keep ticks live`. Common types: `feat`, `fix`, `docs`, `refactor`, `test`, `chore`, `ci`, `build`. For breaking changes, add a `!` before the colon (or a `BREAKING CHANGE:` footer).

When the user says "commit": stage the relevant files and run `git commit`. Pass the message
with repeated `-m` flags (subject, then body). Do **not** write a
`COMMIT_MSG` / `COMMIT_MSG_TMP` file. Never `git push` unless the user asks for it.
A push prompts for an SSH key passphrase and hangs.

Commits are SSH-signed. Run `git commit … </dev/null` with a 30 s timeout. If it
times out, the agent does not have the key. Ask the user to `ssh-add`. Do not try again.

## Releases

For a release, use the `release` skill (`.claude/skills/release/SKILL.md`).
