# CMakeLists.txt
#
# Wuss
#
# Copyright (c) David Thomas, 2020-2026
#
# vim: sw=4 ts=8 et

cmake_minimum_required(VERSION 3.23.2)

if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE "Release" CACHE STRING "Choose the type of build, options are: Debug Release RelWithDebInfo MinSizeRel." FORCE)
endif()

project(Wuss VERSION 0.32.0 DESCRIPTION "Minimal window manager" LANGUAGES C)

# version string for proginfo windows
add_compile_definitions("WUSS_VERSION=\"${PROJECT_VERSION}\"")

# The values set in the toolchain file aren't available until this point.
if(TARGET_RISCOS)
    riscos_set_flags()
endif()

# Release builds optimise for size: -O3 made the code 40% larger for no gain
# outside the pixel loops. DPTLib's framebuf code gets -O3 back below, after
# it is fetched. Not on RISC OS, where GCC's -Os crashes (see riscos.cmake).
# The option comes after CMAKE_C_FLAGS_RELEASE, so it beats its -O3. Clang's
# -Oz is a further 8% smaller than its -Os.
if(NOT TARGET_RISCOS)
    if(CMAKE_C_COMPILER_ID MATCHES "Clang" AND NOT MSVC)
        set(WUSS_SIZE_FLAG -Oz)
    else()
        set(WUSS_SIZE_FLAG -Os)
    endif()
    add_compile_options($<$<CONFIG:Release>:${WUSS_SIZE_FLAG}>)
endif()

find_program(CCACHE_FOUND ccache)
if(CCACHE_FOUND)
    set_property(GLOBAL PROPERTY RULE_LAUNCH_COMPILE ccache)
    set_property(GLOBAL PROPERTY RULE_LAUNCH_LINK ccache)
endif(CCACHE_FOUND)

# USE_ASAN, USE_COVERAGE and USE_FORTIFY are shared with DPTLib, which reads
# the same cache variables and propagates the flags to its dependants.
option(USE_ASAN "Build with AddressSanitizer and UndefinedBehaviorSanitizer" OFF)
option(WUSS_FURNITURE "Build the Wuss window-furniture subsystem" ON)
option(WUSS_ICONBAR "Build the Wuss RISC OS-style icon bar" ON)
option(WUSS_ICONS "Build the Wuss in-content icon subsystem" ON)
option(WUSS_MENUS "Build the Wuss pop-up menu helper (implies WUSS_ICONS)" ON)
option(WUSS_GADGETS "Build the Wuss compound in-window gadgets (implies WUSS_MENUS)" ON)
option(WUSS_COMPONENTS "Build the Wuss shared task components (implies WUSS_GADGETS)" ON)
option(BUILD_TESTS "Build test program" OFF)
option(BUILD_APPS "Build the Wuss interactive app" OFF)
option(WUSS_MACOS_BUNDLE "Build wuss as a self-contained macOS .app (assembled by cmake --install)" OFF)

# DPTLib
#
# For local work on both repos, configure with
# -DFETCHCONTENT_SOURCE_DIR_DPTLIB=../DPTLib

# The app's Task Manager reports allocation statistics
if(BUILD_APPS AND NOT USE_FORTIFY)
    set(DPTLIB_ALLOC_COUNT ON)
endif()

# The app's CRT option. No Vulkan: nothing here recreates the window, which
# Linux compositors need when a swapchain is reclaimed.
if(BUILD_APPS AND NOT TARGET_RISCOS)
    set(DPTLIB_CRT ON)
    set(DPTLIB_CRT_VULKAN OFF)
endif()

include(FetchContent)
FetchContent_Declare(dptlib
                     GIT_REPOSITORY https://github.com/dpt/DPTLib.git
                     GIT_TAG de9fa00c0c3dca5e6e44582f4ec14517e93baeab)
FetchContent_MakeAvailable(dptlib)

# The pixel loops (framebuf) keep -O3 for speed. Source options come after
# the directory's size option, so they win. The files excluded here load, save
# or set up rather than draw. DPTLib lists its sources relative to its own
# directory.
if(NOT TARGET_RISCOS)
    get_target_property(dptlib_srcs DPTLib SOURCES)
    list(FILTER dptlib_srcs INCLUDE REGEX "^libraries/framebuf/.*\\.c$")
    list(FILTER dptlib_srcs EXCLUDE REGEX "/bitmap/(anim|bitmap|compress|content-bounds|load|load-gif|load-jpeg|save|save-gif)\\.c$")
    list(FILTER dptlib_srcs EXCLUDE REGEX "/bmfont/(cache|enumerate|family)\\.c$")
    list(FILTER dptlib_srcs EXCLUDE REGEX "/(bordertiles|colour|kmeans|octree|palettes|quadtile)\\.c$|/pixelmap/build\\.c$")
    # relative paths would resolve against this directory, not DPTLib's
    list(TRANSFORM dptlib_srcs PREPEND "${dptlib_SOURCE_DIR}/")
    set_source_files_properties(${dptlib_srcs}
                                DIRECTORY ${dptlib_SOURCE_DIR}
                                PROPERTIES COMPILE_OPTIONS $<$<CONFIG:Release>:-O3>)
endif()

# The app and the tests load bitmap fonts from resources/bmfonts, which are
# DPTLib's: link them into this tree so -resources . and the emscripten
# preload both find them. ponytail: a symlink in the source tree; give wuss a
# second resource root if this ever bites (e.g. RISC OS packaging)
#
# The link is relative so it survives the tree being mounted at another path.
# COPY_ON_ERROR can't be used here: it would resolve the relative target
# against the working directory, so copy from the absolute path instead.
#
# Windows always copies: a relative link is created without error there but
# does not resolve, so the failed result never triggers the copy.
if(NOT EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/resources/bmfonts")
    set(bmfonts_link_result 1)
    if(NOT CMAKE_HOST_WIN32)
        file(RELATIVE_PATH bmfonts_target "${CMAKE_CURRENT_SOURCE_DIR}/resources"
             "${dptlib_SOURCE_DIR}/resources/bmfonts")
        file(CREATE_LINK "${bmfonts_target}"
             "${CMAKE_CURRENT_SOURCE_DIR}/resources/bmfonts"
             RESULT bmfonts_link_result SYMBOLIC)
    endif()
    if(NOT bmfonts_link_result STREQUAL "0")
        file(COPY "${dptlib_SOURCE_DIR}/resources/bmfonts/"
             DESTINATION "${CMAKE_CURRENT_SOURCE_DIR}/resources/bmfonts")
    endif()
endif()

add_library(WussLib)

set_target_properties(WussLib PROPERTIES
    VERSION 0.32.0
    DESCRIPTION "Wuss window manager library"
    C_STANDARD 99
    PREFIX ""  # remove 'lib' prefix
    ARCHIVE_OUTPUT_NAME_DEBUG WussLib-debug
    ARCHIVE_OUTPUT_NAME_RELEASE WussLib
    ARCHIVE_OUTPUT_NAME_RELWITHDEBINFO WussLib-relwithdebinfo
    ARCHIVE_OUTPUT_NAME_MINSIZEREL WussLib-minsizerel)

target_include_directories(WussLib PUBLIC include)

set(PUBLIC_HEADERS
    include/wuss/message.h
    include/wuss/task.h
    include/wuss/window.h
    include/wuss/wuss.h)

if(WUSS_FURNITURE)
    list(APPEND PUBLIC_HEADERS include/wuss/toolsprites.h)
endif()
if(WUSS_ICONBAR)
    list(APPEND PUBLIC_HEADERS include/wuss/iconbar.h)
endif()
if(WUSS_ICONS)
    list(APPEND PUBLIC_HEADERS include/wuss/icon.h)
    list(APPEND PUBLIC_HEADERS include/wuss/icon-spec.h)
endif()
if(WUSS_MENUS)
    list(APPEND PUBLIC_HEADERS include/wuss/menu.h)
    list(APPEND PUBLIC_HEADERS include/wuss/menu-desc.h)
endif()
if(WUSS_GADGETS OR WUSS_COMPONENTS)
    list(APPEND PUBLIC_HEADERS include/wuss/gadget/stringset.h)
    list(APPEND PUBLIC_HEADERS include/wuss/gadget/gridview.h)
    list(APPEND PUBLIC_HEADERS include/wuss/gadget/nodeview.h)
    list(APPEND PUBLIC_HEADERS include/wuss/gadget/rubberband.h)
    list(APPEND PUBLIC_HEADERS include/wuss/gadget/swatches.h)
    list(APPEND PUBLIC_HEADERS include/wuss/gadget/tagcloud.h)
    list(APPEND PUBLIC_HEADERS include/wuss/gadget/treeview.h)
endif()
if(WUSS_COMPONENTS)
    list(APPEND PUBLIC_HEADERS include/wuss/component/fontmenu.h)
    list(APPEND PUBLIC_HEADERS include/wuss/component/colourmenu.h)
    list(APPEND PUBLIC_HEADERS include/wuss/component/info.h)
    list(APPEND PUBLIC_HEADERS include/wuss/component/proginfo.h)
    list(APPEND PUBLIC_HEADERS include/wuss/component/dialogue.h)
    list(APPEND PUBLIC_HEADERS include/wuss/component/saveas.h)
    list(APPEND PUBLIC_HEADERS include/wuss/component/dcs.h)
    list(APPEND PUBLIC_HEADERS include/wuss/component/scaleview.h)
    list(APPEND PUBLIC_HEADERS include/wuss/component/error.h)
    list(APPEND PUBLIC_HEADERS include/wuss/component/colourpicker.h)
    list(APPEND PUBLIC_HEADERS include/wuss/component/colourramp.h)
    list(APPEND PUBLIC_HEADERS include/wuss/gadget/colourset.h)
endif()

# The public headers must be set as properties of the library, not as
# target_sources. The quoting is essential.
set_target_properties(WussLib PROPERTIES PUBLIC_HEADER "${PUBLIC_HEADERS}")

# Sources
#

set(WUSS_CORE_SOURCES
    libraries/wuss/core/autoscroll.c
    libraries/wuss/core/backdrop.c
    libraries/wuss/core/capture.c
    libraries/wuss/core/copy-text.c
    libraries/wuss/core/create.c
    libraries/wuss/core/clipboard.c
    libraries/wuss/core/destroy.c
    libraries/wuss/core/drag.c
    libraries/wuss/core/get-focus.c
    libraries/wuss/core/get-palette.c
    libraries/wuss/core/get-pointer.c
    libraries/wuss/core/get-pointer-shape.c
    libraries/wuss/core/get-resources.c
    libraries/wuss/core/get-screen-size.c
    libraries/wuss/core/hourglass.c
    libraries/wuss/core/idle.c
    libraries/wuss/core/impl.h
    libraries/wuss/core/oom.c
    libraries/wuss/core/pointer-bounds.c
    libraries/wuss/core/alloc.h
    libraries/wuss/core/dispatch.h
    libraries/wuss/core/geometry.h
    libraries/wuss/core/input.h
    libraries/wuss/core/invalidate.h
    libraries/wuss/core/layers.h
    libraries/wuss/core/palette.h
    libraries/wuss/core/types.h
    libraries/wuss/core/windows.h
    libraries/wuss/core/invalidate.c
    libraries/wuss/core/is-dragging.c
    libraries/wuss/core/key.c
    libraries/wuss/core/message.c
    libraries/wuss/core/double-click.c
    libraries/wuss/core/mouse-click.c
    libraries/wuss/core/mouse-move.c
    libraries/wuss/core/nearest-colour.c
    libraries/wuss/core/rebuild-palettecache.c
    libraries/wuss/core/redraw.c
    libraries/wuss/core/resize.c
    libraries/wuss/core/scroll.c
    libraries/wuss/core/scroll-step.c
    libraries/wuss/core/get-config.c
    libraries/wuss/core/drag-past-threshold.c
    libraries/wuss/core/set-backdrop.c
    libraries/wuss/core/set-colour-fill.c
    libraries/wuss/core/set-config.c
    libraries/wuss/core/set-focus.c
    libraries/wuss/core/set-font.c
    libraries/wuss/core/set-palette.c
    libraries/wuss/core/set-time.c
    libraries/wuss/core/relayout.c
    libraries/wuss/core/result-string.c
    libraries/wuss/core/zoombox.c
    libraries/wuss/font/font.h
    libraries/wuss/font/registry.c
    libraries/wuss/font/text.c
    libraries/wuss/core/task/create.c
    libraries/wuss/core/task/arrange.c
    libraries/wuss/core/task/close-windows.c
    libraries/wuss/core/task/destroy.c
    libraries/wuss/core/task/raise-children.c
    libraries/wuss/core/task/set-autoclose.c
    libraries/wuss/core/task/set-hidden.c
    libraries/wuss/core/task/set-parent.c
    libraries/wuss/core/task/deliver.c
    libraries/wuss/core/window/at.c
    libraries/wuss/core/window/attach.c
    libraries/wuss/core/window/create.c
    libraries/wuss/core/window/create-placed.c
    libraries/wuss/core/window/destroy.c
    libraries/wuss/core/window/get-content-bounds.c
    libraries/wuss/core/window/get-doc.c
    libraries/wuss/core/window/get-max-content.c
    libraries/wuss/core/window/get-scroll.c
    libraries/wuss/core/window/get-task.c
    libraries/wuss/core/window/get-title.c
    libraries/wuss/core/window/get-title-width.c
    libraries/wuss/core/window/get-visible-bounds.c
    libraries/wuss/core/window/invalidate.c
    libraries/wuss/core/window/move.c
    libraries/wuss/core/window/resize.c
    libraries/wuss/core/window/restack.c
    libraries/wuss/core/window/set-stack.c
    libraries/wuss/core/window/set-pointer.c
    libraries/wuss/core/window/set-text.c
    libraries/wuss/core/window/z-order.c
    libraries/wuss/core/window/set-background.c
    libraries/wuss/core/window/set-doc.c
    libraries/wuss/core/window/set-min-size.c
    libraries/wuss/core/window/set-overlay.c
    libraries/wuss/core/window/set-hidden.c
    libraries/wuss/core/window/set-scroll.c
    libraries/wuss/core/window/set-title.c
    libraries/wuss/core/window/toggle-size.c
    libraries/wuss/core/window/try-close.c)

set(WUSS_FURNITURE_SOURCES
    libraries/wuss/furniture/back-box.c
    libraries/wuss/furniture/click.c
    libraries/wuss/furniture/close-box.c
    libraries/wuss/furniture/content-box.c
    libraries/wuss/furniture/drag-resize.c
    libraries/wuss/furniture/draw.c
    libraries/wuss/furniture/elements.c
    libraries/wuss/furniture/hit-test.c
    libraries/wuss/furniture/press-drag.c
    libraries/wuss/furniture/press-icons.c
    libraries/wuss/furniture/press-scroll.c
    libraries/wuss/furniture/invalidate.c
    libraries/wuss/furniture/layout.c
    libraries/wuss/furniture/ops.c
    libraries/wuss/furniture/resize-box.c
    libraries/wuss/furniture/scroll-action.c
    libraries/wuss/furniture/scroll-box.c
    libraries/wuss/furniture/set-toolsprites.c
    libraries/wuss/furniture/titlebar-box.c
    libraries/wuss/furniture/toggle-action.c
    libraries/wuss/furniture/toggle-box.c
    libraries/wuss/furniture/toolsprites.c
    libraries/wuss/furniture.h)

set(WUSS_ICONBAR_SOURCES
    libraries/wuss/iconbar/create.c
    libraries/wuss/iconbar/destroy.c
    libraries/wuss/iconbar/draw.c
    libraries/wuss/iconbar/hit-test.c
    libraries/wuss/iconbar/menu-open.c
    libraries/wuss/iconbar/task-destroyed.c
    libraries/wuss/iconbar.h)

set(WUSS_ICON_SOURCES
    libraries/wuss/icon/create.c
    libraries/wuss/icon/create-array.c
    libraries/wuss/icon/destroy.c
    libraries/wuss/icon/draw.c
    libraries/wuss/icon/draw-menu-entry.c
    libraries/wuss/icon/impl.h
    libraries/wuss/icon/free.c
    libraries/wuss/icon/from-spec.c
    libraries/wuss/helpers/icon-spec.c
    libraries/wuss/icon/get-bbox.c
    libraries/wuss/icon/get-selected.c
    libraries/wuss/icon/get-text.c
    libraries/wuss/icon/get-type.c
    libraries/wuss/icon/get-value.c
    libraries/wuss/icon/click.c
    libraries/wuss/icon/hit-test.c
    libraries/wuss/icon/invalidate.c
    libraries/wuss/icon/plot.c
    libraries/wuss/icon/iconpool.c
    libraries/wuss/icon/screen-box.c
    libraries/wuss/icon/set-bbox.c
    libraries/wuss/icon/set-disabled.c
    libraries/wuss/icon/set-flag.c
    libraries/wuss/icon/set-hidden.c
    libraries/wuss/icon/set-hover.c
    libraries/wuss/icon/set-selected.c
    libraries/wuss/icon/set-text.c
    libraries/wuss/icon/set-value.c
    libraries/wuss/icon/slider-box.c
    libraries/wuss/icon/std-height.c
    libraries/wuss/icon/validation.c
    libraries/wuss/icon/writable.c
    libraries/wuss/icon.h)

set(WUSS_MENU_SOURCES
    libraries/wuss/menu/impl.h
    libraries/wuss/menu/menu.c
    libraries/wuss/menu/menu-handle.c
    libraries/wuss/menu/menu-session.c
    libraries/wuss/menu/menu-spawn.c
    libraries/wuss/menu/menu-tick.c
    libraries/wuss/menu/shortcut.c
    libraries/wuss/helpers/create-from-desc.c
    libraries/wuss/menu.h)

set(WUSS_GADGET_SOURCES
    libraries/wuss/gadget/stringset.c
    libraries/wuss/gadget/popup.c
    libraries/wuss/gadget/gridview.c
    libraries/wuss/gadget/nodeview.c
    libraries/wuss/gadget/rubberband.c
    libraries/wuss/gadget/swatches.c
    libraries/wuss/gadget/tagcloud.c
    libraries/wuss/gadget/treeview.c)

set(WUSS_COMPONENT_SOURCES
    libraries/wuss/component/fontmenu.c
    libraries/wuss/component/colourmenu.c
    libraries/wuss/component/info.c
    libraries/wuss/component/proginfo.c
    libraries/wuss/component/dialogue.c
    libraries/wuss/component/saveas.c
    libraries/wuss/component/dcs.c
    libraries/wuss/component/scaleview.c
    libraries/wuss/component/error.c
    libraries/wuss/component/colourpicker.c
    libraries/wuss/component/colourramp.c
    libraries/wuss/component.h
    libraries/wuss/gadget/colourset.c) # a gadget, but built on colourmenu

set(WUSS_SOURCES ${WUSS_CORE_SOURCES})
if(WUSS_FURNITURE)
    list(APPEND WUSS_SOURCES ${WUSS_FURNITURE_SOURCES})
endif()
if(WUSS_ICONBAR)
    list(APPEND WUSS_SOURCES ${WUSS_ICONBAR_SOURCES})
endif()
if(WUSS_COMPONENTS)
    set(WUSS_GADGETS ON) # the shared components build on the gadgets
endif()
if(WUSS_GADGETS)
    set(WUSS_MENUS ON) # the gadgets build on the menu helper
endif()
if(WUSS_MENUS)
    set(WUSS_ICONS ON) # the menu helper needs the icon subsystem
endif()
if(WUSS_ICONS)
    list(APPEND WUSS_SOURCES ${WUSS_ICON_SOURCES})
endif()
if(WUSS_MENUS)
    list(APPEND WUSS_SOURCES ${WUSS_MENU_SOURCES})
endif()
if(WUSS_GADGETS)
    list(APPEND WUSS_SOURCES ${WUSS_GADGET_SOURCES})
endif()
if(WUSS_COMPONENTS)
    list(APPEND WUSS_SOURCES ${WUSS_COMPONENT_SOURCES})
endif()

set(ALL_SOURCES
    ${PUBLIC_HEADERS}
    ${WUSS_SOURCES})

source_group(TREE "${CMAKE_CURRENT_SOURCE_DIR}" FILES ${ALL_SOURCES})

target_sources(WussLib PRIVATE ${ALL_SOURCES})

if(MSVC)
    target_compile_options(WussLib PRIVATE /W4)
    target_compile_definitions(WussLib PRIVATE _CRT_SECURE_NO_WARNINGS _CRT_NONSTDC_NO_WARNINGS)
else()
    target_compile_options(WussLib PRIVATE -Wall -Wextra -pedantic)
    target_compile_options(WussLib PRIVATE -ffunction-sections -fdata-sections)
endif()

if(CMAKE_BUILD_TYPE MATCHES Debug)
    target_compile_definitions(WussLib PRIVATE DPTLIB_DEBUG)
endif()

target_link_libraries(WussLib PUBLIC DPTLib)

if(WUSS_FURNITURE)
    target_compile_definitions(WussLib PUBLIC WUSS_FURNITURE)
endif()
if(WUSS_ICONBAR)
    target_compile_definitions(WussLib PUBLIC WUSS_ICONBAR)
endif()
if(WUSS_ICONS)
    target_compile_definitions(WussLib PUBLIC WUSS_ICONS)
endif()
if(WUSS_MENUS)
    target_compile_definitions(WussLib PUBLIC WUSS_MENUS)
endif()
if(WUSS_GADGETS)
    target_compile_definitions(WussLib PUBLIC WUSS_GADGETS)
endif()
if(WUSS_COMPONENTS)
    target_compile_definitions(WussLib PUBLIC WUSS_COMPONENTS)
endif()


# Self-test executable
#

if(BUILD_TESTS)
    set(TEST_SOURCES
        apps/test/main.c
        libraries/wuss/test/api-test.c
        libraries/wuss/test/flowing-sim-test.c
        libraries/wuss/test/gridview-bench-test.c
        libraries/wuss/test/hexing-doc-test.c
        libraries/wuss/test/painting-doc-test.c
        libraries/wuss/test/texturing-gen-test.c
        libraries/wuss/test/harness.c
        libraries/wuss/test/harness.h
        libraries/wuss/menu/test/menu-test.c
        libraries/wuss/menu/test/menu-desc-test.c
        libraries/wuss/icon/test/iconpool-test.c
        libraries/wuss/icon/test/icon-test.c
        libraries/wuss/icon/test/icon-draw-test.c
        libraries/wuss/icon/test/writable-test.c
        libraries/wuss/icon/test/slider-test.c
        libraries/wuss/icon/test/hover-test.c
        libraries/wuss/icon/test/click-test.c
        libraries/wuss/icon/test/set-text-test.c
        libraries/wuss/iconbar/test/iconbar-test.c
        libraries/wuss/gadget/test/gadget-test.c
        libraries/wuss/component/test/component-test.c
        libraries/wuss/component/test/dcs-test.c
        libraries/wuss/component/test/scaleview-test.c
        libraries/wuss/component/test/error-test.c
        libraries/wuss/component/test/info-test.c
        libraries/wuss/component/test/colourpicker-test.c
        libraries/wuss/component/test/colourramp-test.c
        libraries/wuss/core/test/pointer-test.c
        libraries/wuss/core/test/pointer-bounds-test.c
        libraries/wuss/core/test/hourglass-test.c
        libraries/wuss/core/test/message-test.c
        libraries/wuss/core/test/drag-test.c
        libraries/wuss/core/test/autoscroll-test.c
        libraries/wuss/core/test/task-test.c
        libraries/wuss/core/test/content-test.c
        libraries/wuss/core/test/stack-test.c
        libraries/wuss/core/test/lifecycle-test.c
        libraries/wuss/core/test/invalidate-test.c
        libraries/wuss/core/test/placement-test.c
        libraries/wuss/core/test/focus-test.c
        libraries/wuss/core/test/hidden-test.c
        libraries/wuss/core/test/move-test.c
        libraries/wuss/core/test/resize-test.c
        libraries/wuss/core/test/scroll-test.c
        libraries/wuss/core/test/toggle-test.c
        libraries/wuss/core/test/toolbar-test.c
        libraries/wuss/core/test/pane-test.c
        libraries/wuss/furniture/test/furniture-test.c
        libraries/wuss/furniture/test/toolsprites-test.c
        apps/wuss/tasks/flowing/flowing-sim.c
        apps/wuss/tasks/flowing/flowing-sim.h
        apps/wuss/tasks/hexing/hexing-doc.c
        apps/wuss/tasks/hexing/hexing-doc.h
        apps/wuss/tasks/lettering/lettering-face.c
        apps/wuss/tasks/lettering/lettering-face.h
        apps/wuss/tasks/lettering/lettering-face-test.c
        apps/wuss/tasks/painting/painting-doc.c
        apps/wuss/tasks/painting/painting-doc.h
        apps/wuss/tasks/texturing/texturing-expr.c
        apps/wuss/tasks/texturing/texturing-expr.h
        apps/wuss/tasks/texturing/texturing-file.c
        apps/wuss/tasks/texturing/texturing-file.h
        apps/wuss/tasks/texturing/texturing-gen.c
        apps/wuss/tasks/texturing/texturing-gen.h
        apps/wuss/tasks/common/effectstack-apply.c
        apps/wuss/tasks/filing/filing-test.c
        apps/wuss/choices-test.c
        apps/wuss/tasks/common/textstyle-test.c
        apps/wuss/tasks/framing/framing-arrange-test.c
        apps/wuss/tasks/framing/framing-frame.c
        apps/wuss/tasks/framing/framing-frame.h
        apps/wuss/tasks/framing/framing-frame-test.c
        apps/wuss/tasks/framing/framing-history.c
        apps/wuss/tasks/framing/framing-history.h
        apps/wuss/tasks/framing/framing-history-test.c
        apps/wuss/tasks/common/zxscreen.c
        apps/wuss/tasks/common/zxscreen.h
        libraries/wuss/test/wuss-test.c)

    # choices-test.c includes choices.c, to test its static parser
    if(WUSS_COMPONENTS)
        set_source_files_properties(apps/wuss/choices-test.c PROPERTIES
            COMPILE_DEFINITIONS WUSS_APP
            INCLUDE_DIRECTORIES "${CMAKE_CURRENT_SOURCE_DIR}/apps/wuss")

        # the shared text style menus, built as in the app, for their test
        list(APPEND TEST_SOURCES
            apps/wuss/tasks/common/confdlg.c
            apps/wuss/tasks/common/confdlg.h
            apps/wuss/tasks/common/textstyle.c
            apps/wuss/tasks/common/textstyle.h)
        set_source_files_properties(
            apps/wuss/tasks/common/confdlg.c
            apps/wuss/tasks/common/textstyle.c
            apps/wuss/tasks/common/textstyle-test.c
            PROPERTIES COMPILE_DEFINITIONS WUSS_APP)

        # Framing's Arrange dialogue, built as in the app, for its test
        list(APPEND TEST_SOURCES
            apps/wuss/tasks/framing/framing-arrange.c
            apps/wuss/tasks/framing/framing-arrange.h)
        set_source_files_properties(
            apps/wuss/tasks/framing/framing-arrange.c
            apps/wuss/tasks/framing/framing-arrange-test.c
            PROPERTIES COMPILE_DEFINITIONS WUSS_APP)
    endif()

    # the Filing task itself, built as in the app, for its own test
    if(WUSS_FURNITURE AND WUSS_ICONBAR AND WUSS_COMPONENTS)
        list(APPEND TEST_SOURCES
            apps/wuss/tasks/filing/filing.c
            apps/wuss/tasks/filing/filing.h)
        set_source_files_properties(
            apps/wuss/tasks/filing/filing.c
            apps/wuss/tasks/filing/filing-test.c
            PROPERTIES COMPILE_DEFINITIONS WUSS_APP)
    endif()

    source_group(TREE "${CMAKE_CURRENT_SOURCE_DIR}" FILES ${TEST_SOURCES})

    add_executable(WussTest ${TEST_SOURCES})

    set_target_properties(WussTest PROPERTIES
        XCODE_GENERATE_SCHEME ON
        XCODE_SCHEME_WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
        DESCRIPTION "Wuss test program"
        C_STANDARD 99
        OUTPUT_NAME_DEBUG WussTest-debug
        OUTPUT_NAME_RELEASE WussTest
        OUTPUT_NAME_RELWITHDEBINFO WussTest-relwithdebinfo
        OUTPUT_NAME_MINSIZEREL WussTest-minsizerel)

    target_link_libraries(WussTest WussLib)
endif()


# Standalone apps
#

if(BUILD_APPS)
    # The Wuss interactive app: main.c drives wuss, tasks.c wires the task
    # launcher and its menus; a per-platform backend (frontend-*.c) opens the
    # surface and reports input.
    # RISC OS uses native VDU/OS_Mouse calls; everything else uses SDL.
    if(NOT (WUSS_FURNITURE AND WUSS_COMPONENTS))
        message(FATAL_ERROR "BUILD_APPS requires WUSS_FURNITURE and WUSS_COMPONENTS")
    endif()

    set(WUSS_APP_SOURCES
        apps/wuss/tasks/appsfiler/appsfiler.c
        apps/wuss/tasks/appsfiler/appsfiler.h
        apps/wuss/choices.c
        apps/wuss/choices.h
        apps/wuss/main.c
        apps/wuss/options.c
        apps/wuss/options.h
        apps/wuss/pointer.c
        apps/wuss/pointer.h
        apps/wuss/script.c
        apps/wuss/script.h
        apps/wuss/theme.c
        apps/wuss/theme.h
        apps/wuss/tasks/taskmanager/taskmanager.c
        apps/wuss/tasks/taskmanager/taskmanager.h
        apps/wuss/tasks/apps.h
        apps/wuss/tasks/tasks.c
        apps/wuss/tasks/ball/ball.c
        apps/wuss/tasks/chasehq/chasehq.c
        apps/wuss/tasks/greatescape/greatescape.c
        apps/wuss/tasks/chars/chars.c
        apps/wuss/tasks/checker/checker.c
        apps/wuss/tasks/clock/clock.c
        apps/wuss/tasks/configuring/configuring.c
        apps/wuss/tasks/curving/curving.c
        apps/wuss/tasks/dithering/dithering.c
        apps/wuss/tasks/display/display.c
        apps/wuss/tasks/doughnut/doughnut.c
        apps/wuss/tasks/duckling/duckling.c
        apps/wuss/tasks/effecting/effecting.c
        apps/wuss/tasks/filing/filing.c
        apps/wuss/tasks/common/fireball.c
        apps/wuss/tasks/gradient/gradient.c
        apps/wuss/tasks/greebling/greebling.c
        apps/wuss/tasks/icons/icons.c
        apps/wuss/tasks/viewing/viewing.c
        apps/wuss/tasks/keys/keys.c
        apps/wuss/tasks/lettering/lettering-new.c
        apps/wuss/tasks/lettering/lettering-new.h
        apps/wuss/tasks/lettering/lettering-transform.c
        apps/wuss/tasks/lettering/lettering-transform.h
        apps/wuss/tasks/lettering/lettering-face.c
        apps/wuss/tasks/lettering/lettering-face.h
        apps/wuss/tasks/lettering/lettering.c
        apps/wuss/tasks/lettering/lettering.h
        apps/wuss/tasks/oscillating/oscillating.c
        apps/wuss/tasks/minesweeping/minesweeping.c
        apps/wuss/tasks/painting/painting-doc.c
        apps/wuss/tasks/painting/painting-doc.h
        apps/wuss/tasks/painting/painting-new.c
        apps/wuss/tasks/painting/painting-new.h
        apps/wuss/tasks/fern/fern.c
        apps/wuss/tasks/painting/painting.c
        apps/wuss/tasks/painting/painting.h
        apps/wuss/tasks/painting/painting-bars.c
        apps/wuss/tasks/painting/painting-bars.h
        apps/wuss/tasks/painting/painting-tools.c
        apps/wuss/tasks/painting/painting-tools.h
        apps/wuss/tasks/palette/palette.c
        apps/wuss/tasks/fireworks/fireworks.c
        apps/wuss/tasks/flowing/flowing.c
        apps/wuss/tasks/flowing/flowing-sim.c
        apps/wuss/tasks/flowing/flowing-sim.h
        apps/wuss/tasks/pinboard/pinboard.c
        apps/wuss/tasks/framing/framing-arrange.c
        apps/wuss/tasks/framing/framing-arrange.h
        apps/wuss/tasks/framing/framing-frame.c
        apps/wuss/tasks/framing/framing-frame.h
        apps/wuss/tasks/framing/framing-history.c
        apps/wuss/tasks/framing/framing-history.h
        apps/wuss/tasks/extracting/extracting.c
        apps/wuss/tasks/framing/framing.c
        apps/wuss/tasks/hexing/hexing.c
        apps/wuss/tasks/bordering/bordering.c
        apps/wuss/tasks/hexing/hexing-doc.c
        apps/wuss/tasks/hexing/hexing-doc.h
        apps/wuss/tasks/jottings/jottings.c
        apps/wuss/tasks/pooling/pooling.c
        apps/wuss/tasks/shortcuts/shortcuts.c
        apps/wuss/tasks/compositing/compositing.c
        apps/wuss/tasks/saturn/saturn.c
        apps/wuss/tasks/common/snapshot.c
        apps/wuss/tasks/sofa/sofa.c
        apps/wuss/tasks/sudoku/sudoku.c
        apps/wuss/tasks/orbing/orbing.c
        apps/wuss/tasks/reading/reading.c
        apps/wuss/tasks/resizing/resizing.c
        apps/wuss/tasks/sparking/sparking.c
        apps/wuss/tasks/synthesising/synthesising.c
        apps/wuss/tasks/tagging/tagging.c
        apps/wuss/tasks/texturing/texturing.c
        apps/wuss/tasks/texturing/texturing-expr.c
        apps/wuss/tasks/texturing/texturing-expr.h
        apps/wuss/tasks/texturing/texturing-file.c
        apps/wuss/tasks/texturing/texturing-file.h
        apps/wuss/tasks/texturing/texturing-gen.c
        apps/wuss/tasks/texturing/texturing-gen.h
        apps/wuss/tasks/common/confdlg.c
        apps/wuss/tasks/common/confdlg.h
        apps/wuss/tasks/common/effectstack.c
        apps/wuss/tasks/common/effectstack-apply.c
        apps/wuss/tasks/common/effectstack.h
        apps/wuss/tasks/common/effectstack-edit.c
        apps/wuss/tasks/common/effectstack-edit.h
        apps/wuss/tasks/common/histview.c
        apps/wuss/tasks/common/histview.h
        apps/wuss/tasks/common/maskedit.c
        apps/wuss/tasks/common/maskedit.h
        apps/wuss/tasks/common/mdfamily.c
        apps/wuss/tasks/common/mdfamily.h
        apps/wuss/tasks/common/promptbox.c
        apps/wuss/tasks/common/promptbox.h
        apps/wuss/tasks/common/taskapp.c
        apps/wuss/tasks/common/taskapp.h
        apps/wuss/tasks/common/textstyle.c
        apps/wuss/tasks/common/textstyle.h
        apps/wuss/tasks/common/toneedit.c
        apps/wuss/tasks/common/toneedit.h
        apps/wuss/tasks/common/zxscreen.c
        apps/wuss/tasks/common/zxscreen.h
        apps/wuss/tasks/common/zxtask.c)

    if(TARGET_RISCOS)
        list(APPEND WUSS_APP_SOURCES apps/wuss/frontend-riscos.c)
    else()
        list(APPEND WUSS_APP_SOURCES
            apps/wuss/frontend-sdl.c)
    endif()

    source_group(TREE "${CMAKE_CURRENT_SOURCE_DIR}" FILES ${WUSS_APP_SOURCES})

    add_executable(wuss ${WUSS_APP_SOURCES})

    set_target_properties(wuss PROPERTIES
        XCODE_GENERATE_SCHEME ON
        XCODE_SCHEME_WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
        DESCRIPTION "Wuss interactive app"
        C_STANDARD 99
        OUTPUT_NAME_DEBUG wuss-debug
        OUTPUT_NAME_RELEASE wuss
        OUTPUT_NAME_RELWITHDEBINFO wuss-relwithdebinfo
        OUTPUT_NAME_MINSIZEREL wuss-minsizerel)

    target_include_directories(wuss PRIVATE apps/wuss libraries/wuss)
    target_compile_definitions(wuss PRIVATE WUSS_APP)
    # OS window title, naming the build type (e.g. "Wuss (Debug)")
    target_compile_definitions(wuss PRIVATE
        "WUSS_WINDOW_TITLE=\"$<IF:$<BOOL:$<CONFIG>>,Wuss ($<CONFIG>),Wuss>\"")
    target_link_libraries(wuss WussLib)

    # The Particles task uses the Explosion engine. For local work on both
    # repos, configure with -DFETCHCONTENT_SOURCE_DIR_EXPLOSION=../Explosion
    FetchContent_Declare(explosion
                         GIT_REPOSITORY https://github.com/dpt/Explosion.git
                         GIT_TAG 1.0.0)
    FetchContent_MakeAvailable(explosion)
    target_link_libraries(wuss explosion)

    if(NOT MSVC)
        target_compile_options(wuss PRIVATE -ffunction-sections -fdata-sections)
        if(APPLE)
            # nothing looks up the app's symbols, so omit the export table
            target_link_options(wuss PRIVATE
                -Wl,-dead_strip -Wl,-no_exported_symbols)
        elseif(NOT EMSCRIPTEN AND NOT TARGET_RISCOS)
            # Not on RISC OS: it strips startup code the SCL stubs need,
            # giving "Branch through zero" before main
            target_link_options(wuss PRIVATE -Wl,--gc-sections)
        endif()
    endif()

    if(NOT TARGET_RISCOS)
        target_link_libraries(wuss DPTLibCRT)
    endif()

    if(TARGET_RISCOS)
        # native VDU/OS_Mouse frontend, no SDL
    elseif(EMSCRIPTEN)
        # Emscripten ships its own SDL3 port; the browser owns the main loop
        # (see emscripten_set_main_loop_arg in apps/wuss/main.c). resources/ is
        # baked into wuss.data, minus resources/test (the unit-test fixtures) and
        # resources/sources (editable artwork sources), and
        # mounted at MEMFS /resources so the runtime file loads and the
        # font picker's opendir() resolve.
        target_compile_definitions(wuss PRIVATE USE_SDL)
        target_compile_options(wuss PRIVATE "-sUSE_SDL=3")
        target_link_options(wuss PRIVATE
            "-sUSE_SDL=3"
            "-sALLOW_MEMORY_GROWTH=1"
            "-sEXIT_RUNTIME=0"
            "--preload-file"
            "${CMAKE_CURRENT_SOURCE_DIR}/resources@/resources"
            # The packager skips the bmfonts symlink, so take DPTLib's
            # directly. SHELL: stops CMake de-duplicating --preload-file.
            "SHELL:--preload-file ${dptlib_SOURCE_DIR}/resources/bmfonts@/resources/bmfonts"
            "SHELL:--exclude-file */resources/test"
            "SHELL:--exclude-file */resources/sources"
            "--shell-file"
            "${CMAKE_CURRENT_SOURCE_DIR}/apps/wuss/shell.html")
        set_target_properties(wuss PROPERTIES
            SUFFIX ".html"
            LINK_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/apps/wuss/shell.html")
    else()
        find_package(SDL3 REQUIRED)
        # SDL_MALLOC would expand to __attribute__((malloc)), which
        # DPTLIB_ALLOC_COUNT's malloc macro turns into an unknown attribute
        target_compile_definitions(wuss PRIVATE USE_SDL SDL_MALLOC=)
        target_link_libraries(wuss SDL3::SDL3)

        if(APPLE)
            # "Open root" in the application menu SDL makes
            enable_language(OBJC)
            target_sources(wuss PRIVATE
                apps/wuss/macos/macmenu.h
                apps/wuss/macos/macmenu.m)
            set_source_files_properties(apps/wuss/macos/macmenu.m
                PROPERTIES COMPILE_OPTIONS -fobjc-arc)
            target_compile_definitions(wuss PRIVATE WUSS_MACMENU)
            target_link_libraries(wuss "-framework Cocoa")
        endif()

        if(APPLE AND WUSS_MACOS_BUNDLE)
            # Wuss.app: resources/ and the Homebrew dylibs go inside the
            # bundle at install time, so the app runs from any directory
            # on a Mac without Homebrew. main.c finds resources/ through
            # SDL_GetBasePath (Contents/Resources). Build without USE_ASAN,
            # else fixup_bundle pulls in the ASan runtime too.
            set(WUSS_ICNS "${CMAKE_CURRENT_SOURCE_DIR}/apps/wuss/macos/wuss.icns")
            target_sources(wuss PRIVATE "${WUSS_ICNS}")
            set_source_files_properties("${WUSS_ICNS}" PROPERTIES
                MACOSX_PACKAGE_LOCATION Resources)
            set_target_properties(wuss PROPERTIES
                MACOSX_BUNDLE ON
                OUTPUT_NAME Wuss
                OUTPUT_NAME_DEBUG Wuss
                OUTPUT_NAME_RELEASE Wuss
                OUTPUT_NAME_RELWITHDEBINFO Wuss
                OUTPUT_NAME_MINSIZEREL Wuss
                MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/apps/wuss/macos/Info.plist.in"
                MACOSX_BUNDLE_BUNDLE_NAME Wuss
                MACOSX_BUNDLE_GUI_IDENTIFIER org.dpt.wuss
                MACOSX_BUNDLE_ICON_FILE wuss.icns
                MACOSX_BUNDLE_SHORT_VERSION_STRING ${PROJECT_VERSION}
                MACOSX_BUNDLE_BUNDLE_VERSION ${PROJECT_VERSION})
            target_compile_definitions(wuss PRIVATE WUSS_MACOS_BUNDLE)
        endif()
    endif()

    # The Chase H.Q. and Great Escape tasks run ZX Spectrum game ports on a
    # pthread, so desktop only. Both ports share ZXGame's virtual Spectrum
    # (its front-ends are not wanted). Chase H.Q. is only fetched (no
    # CMakeLists.txt in SOURCE_SUBDIR) and built here; The Great Escape's
    # library is added directly. For local work on the ports, configure with
    # e.g. -DFETCHCONTENT_SOURCE_DIR_CHASEHQ=../ChaseHQ
    if(NOT TARGET_RISCOS AND NOT EMSCRIPTEN AND NOT MSVC)
        set(ZXGAME_SDL3 OFF)
        FetchContent_Declare(zxgame
                             GIT_REPOSITORY https://github.com/dpt/ZXGame.git
                             GIT_TAG 0.1.3)
        FetchContent_Declare(chasehq
                             GIT_REPOSITORY https://github.com/dpt/ChaseHQ.git
                             GIT_TAG develop
                             SOURCE_SUBDIR none)
        FetchContent_Declare(greatescape
                             GIT_REPOSITORY https://github.com/dpt/The-Great-Escape-in-C.git
                             GIT_TAG 0.97.0
                             SOURCE_SUBDIR none)
        FetchContent_MakeAvailable(zxgame chasehq greatescape)
        find_package(Threads REQUIRED)
        # third-party code: its warnings are policed by its own build
        target_compile_options(ZXSpectrum PRIVATE -w)

        # Painting and Viewing load Spectrum screenshots through ZXGame. The
        # test program builds Painting's document too, so give it the loader
        # to test. The app gets ZXSpectrum through the ports below.
        target_compile_definitions(wuss PRIVATE WUSS_ZXGAME)
        if(TARGET WussTest)
            target_link_libraries(WussTest ZXSpectrum Threads::Threads)
            target_compile_definitions(WussTest PRIVATE WUSS_ZXGAME)
        endif()

        # https://github.com/dpt/ChaseHQ
        set(CHQ_DIR "${chasehq_SOURCE_DIR}/C")
        set(CHQ "${CHQ_DIR}/libraries")
        add_library(chasehq STATIC
            ${CHQ}/ChaseHQ/Data/CommonData.c
            ${CHQ}/ChaseHQ/Data/LoadingScreen.c
            ${CHQ}/ChaseHQ/Data/SoundSamples.c
            ${CHQ}/ChaseHQ/Data/Stage1Data.c
            ${CHQ}/ChaseHQ/Data/Stage2Data.c
            ${CHQ}/ChaseHQ/Data/Stage3Data.c
            ${CHQ}/ChaseHQ/Data/Stage4Data.c
            ${CHQ}/ChaseHQ/Data/Stage5Data.c
            ${CHQ}/ChaseHQ/Data/Stages.c
            ${CHQ}/ChaseHQ/Engine/Bank3.c
            ${CHQ}/ChaseHQ/Engine/Bank7.c
            ${CHQ}/ChaseHQ/Engine/Create.c
            ${CHQ}/ChaseHQ/Engine/Main.c)
        target_include_directories(chasehq
            PUBLIC "${CHQ_DIR}/include"
            PRIVATE "${CHQ}")
        target_compile_options(chasehq PRIVATE -w)
        target_link_libraries(chasehq PUBLIC ZXSpectrum Threads::Threads)
        target_link_libraries(wuss chasehq)
        target_compile_definitions(wuss PRIVATE WUSS_CHASEHQ)

        # https://github.com/dpt/The-Great-Escape-in-C
        add_subdirectory("${greatescape_SOURCE_DIR}/libraries/TheGreatEscape"
                         greatescape)
        target_compile_options(TheGreatEscape PRIVATE -w)
        target_link_libraries(TheGreatEscape PUBLIC Threads::Threads)
        target_link_libraries(wuss TheGreatEscape)
        target_compile_definitions(wuss PRIVATE WUSS_GREATESCAPE)

        # Count the ports' blocks too. Safe: each port frees only the blocks
        # it allocates. INTERFACE DPTLib puts DPTLib, which holds the counting
        # allocator, after the port on the link line.
        if(DPTLIB_ALLOC_COUNT)
            foreach(port ZXSpectrum chasehq TheGreatEscape)
                target_compile_options(${port} PRIVATE
                    "SHELL:-include ${dptlib_SOURCE_DIR}/include/utils/alloc-redirect.h")
                target_link_libraries(${port} INTERFACE DPTLib)
            endforeach()
        endif()
    endif()

    install(TARGETS wuss
        RUNTIME DESTINATION ${CMAKE_INSTALL_PREFIX}
        BUNDLE DESTINATION .)

    # These run after the bundle itself is installed, in declaration order
    if(APPLE AND WUSS_MACOS_BUNDLE AND NOT EMSCRIPTEN)
        set(WUSS_APP_RES Wuss.app/Contents/Resources/resources)
        # bmfonts is a symlink in the repo: take DPTLib's copy directly
        install(DIRECTORY resources/ DESTINATION ${WUSS_APP_RES}
                PATTERN test EXCLUDE
                PATTERN sources EXCLUDE
                PATTERN bmfonts EXCLUDE)
        install(DIRECTORY ${dptlib_SOURCE_DIR}/resources/bmfonts/
                DESTINATION ${WUSS_APP_RES}/bmfonts)
        # fixup_bundle copies the dylibs into Contents/Frameworks and
        # rewrites install names, which breaks the linker's ad-hoc
        # signature, so sign again: arm64 will not run unsigned code. Strip
        # first, as cmake --install --strip skips bundles. The build
        # directory's copy keeps its symbols.
        install(CODE "
            execute_process(COMMAND strip
                            \"\${CMAKE_INSTALL_PREFIX}/Wuss.app/Contents/MacOS/Wuss\"
                            COMMAND_ERROR_IS_FATAL ANY)
            include(BundleUtilities)
            set(BU_CHMOD_BUNDLE_ITEMS ON)
            fixup_bundle(\"\${CMAKE_INSTALL_PREFIX}/Wuss.app\" \"\" \"\")
            execute_process(COMMAND codesign --force --deep --sign -
                            \"\${CMAKE_INSTALL_PREFIX}/Wuss.app\"
                            COMMAND_ERROR_IS_FATAL ANY)
        ")
    endif()
endif()
