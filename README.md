# Citext
is a vscode like text editor with terminal and file explorer. It focuses on fast startup and fast rendering. It features fast startup using X11 and software rendering, and high performance rendering using opengl. 


# Font Rendering Test

A C++17 text editor and rendering benchmark with Linux/X11 and Windows backends. The Linux benchmark compares SDL, GLFW, and X11 window paths with FreeType, Cairo, pixel-font, and OpenGL text renderers.

## Source Layout

- `include/lazy_editor/`: public editor, input, and renderer API.
- `app/`: editor executable entry point, `main.cpp`.
- `runtime/`: input commands, editing, document tabs, explorer, settings, layout, and terminal screen state.
- `platform/x11/`: X11 windows, event loop, clipboard, cursors, dialogs, image presentation, and POSIX PTY transport.
- `platform/win32/`: matching Windows services and one-shot terminal commands.
- `renderer/`: document and panel drawing, syntax colors, font caches, and software/OpenGL rendering.
- `benchmarks/`: standalone benchmark entry points, with window and text backends in `backends/`.

Implementation filenames describe their responsibility without an `editor_` prefix; platform directories distinguish otherwise matching filenames such as `input.cpp` and `window.cpp`. The obsolete `src/` layout and its unused monolithic input and renderer copies have been removed.

CMake discovers implementation files with module-scoped `GLOB_RECURSE CONFIGURE_DEPENDS`, selecting only the current platform directory. Adding or removing a source in these directories triggers reconfiguration on the next build. Platform and renderer object libraries are assembled into the `editor_runtime` static library; consumers continue linking that target.

X11/Win32 are system integrations, while software/OpenGL are rendering choices. Input handling calls native services for clipboard, cursor, dialogs, and terminal keys, and calls the renderer to rebuild font caches without making WGL/GLX calls itself. The internal `Editor` class still owns shared state and native handles; this is a source and service-boundary separation, not a fully platform-independent document-model library. Its internal header is `runtime/editor.h` for tests and implementation units.

## Dependency Graph

Solid arrows below mean CMake target dependencies; dashed arrows mean header dependencies. Platform and renderer objects are included in the runtime archive, not separate shared libraries. Only the host platform is selected. OpenGL dependencies are conditional on `EDITOR_ENABLE_OPENGL`; the Linux benchmark requires OpenGL independently.

```mermaid
flowchart TD
  app["citetext: app/main.cpp"] --> runtime["editor_runtime: runtime/"]
  tests["Input tests and UI replay: tests/"] --> runtime
  runtime --> renderer["editor_renderer: renderer/ (OBJECT)"]
  runtime --> platform["editor_platform: platform/x11/ OR platform/win32/ (OBJECT)"]
  runtime --> freetype["FreeType"]
  renderer --> freetype
  runtime --> native["X11 + Xext OR Win32 system libraries"]
  renderer --> rendernative["X11 + Xext on Linux"]
  platform --> native
  renderer --> gl["OpenGL (optional for editor)"]
  platform --> gl
  app -.-> api["include/lazy_editor/editor.h"]
  api -.-> renderapi["include/lazy_editor/renderer.h"]
  runtime -.-> internal["runtime/editor.h: shared Editor state"]
  renderer -.-> internal
  platform -.-> internal
  tests -.-> internal
  internal -.-> renderapi
  internal -.-> inputapi["include/lazy_editor/input.h"]
  internal -.-> platformapi["include/lazy_editor/platform.h"]
  platformapi -.-> inputapi
  bench["bench: benchmarks/ + benchmarks/backends/"] --> benchdeps["SDL2, GLFW3, FreeType, Cairo, X11, OpenGL"]
```

The graph shows build and include relationships, not a claim of runtime independence: runtime commands call renderer and native services, and renderer/platform implementations access the same internal `Editor` state. Benchmarks do not depend on the editor targets.

Generate a detailed graph of the actual configured CMake targets (including transitive system libraries) with:

```sh
cmake -S . -B build --graphviz=build/dependencies.dot
dot -Tsvg build/dependencies.dot -o build/dependencies.svg
```

The second command requires Graphviz. Use `-DEDITOR_ENABLE_OPENGL=OFF -DBUILD_BENCHMARKS=OFF` in a separate build directory to inspect a software-only configuration.

## Build Everything

On Debian or Ubuntu, install the native and MinGW build dependencies:

```sh
sudo apt-get update
sudo apt-get install -y build-essential cmake ninja-build pkg-config \
  libfreetype-dev libx11-dev libxext-dev libgl1-mesa-dev \
  libsdl2-dev libglfw3-dev libcairo2-dev curl ca-certificates xz-utils \
  gcc-mingw-w64-x86-64 g++-mingw-w64-x86-64 binutils-mingw-w64-x86-64
```

Run the shared build script from the repository root:

```sh
./scripts/build-all.sh
```

This builds the Linux editor and benchmark, runs the CTest suite, builds FreeType for Windows, and cross-compiles the Windows editor. Outputs go under the ignored `build-all/` directory. Set `BUILD_WINDOWS=0` to build and test Linux only, or set `BUILD_ROOT` to choose another output directory.

The cross-build fetches the pinned FreeType 2.12.1 source release. Its optional BZip2, PNG, HarfBuzz, and Brotli integrations are disabled for the Windows dependency build.

## Cross-Platform Regression Workflow

On a desktop session with X11, Wine, and ImageMagick installed, run:

```sh
./scripts/test-platforms.sh
```

This builds both platforms, runs the Linux input tests and simulated Win32 message tests under Wine, then replays typing, pane toggles and resizing, tab switching, explorer scrolling, terminal input, line-number toggling, vertical scroll down/up, caret blinking after scrolling, and horizontal scrolling in both software renderers. It saves a screenshot after each action and fails if any corresponding frame has different dimensions or pixels. PPM captures, optional PNG previews, and logs are written to the ignored `screenshots/platform-test/` directory. Pass a different source file as the first argument to use it for the replay.

## Docker

Build the toolchain image and run it with the repository mounted so build outputs remain on the host:

```sh
docker build -t font-rendering-builder .
docker run --rm -v "$PWD:/workspace" font-rendering-builder
```

Docker writes its build outputs to the ignored `build-docker/` directory so its CMake caches do not conflict with host builds.

## GitLab CI

The `.gitlab-ci.yml` pipeline installs the same toolchain dependencies and runs `scripts/build-all.sh`. On success, it retains the Linux editor, Linux benchmark, and Windows executable as downloadable artifacts.

## Manual Linux Build

To configure the native targets without the cross-build script:

```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

Run the editor with `./build/citetext`, or start a full-window interactive terminal with `./build/citetext --terminal`. The benchmark executable is `./build/bench`.

Use `./build/citetext --x11-only --debug-redraw [file]` to flash each updated region pink for 40 ms before presenting its contents. Software caret blinks update only the caret rectangle, including with wrapped text and docked panes; same-row software caret movement updates only the old/new caret rectangles. Arrow movement and editor scrolling repaint only the caret or editor viewport as appropriate. Explorer and terminal scrolling, explorer folder expansion, and terminal content updates redraw only the affected panel when no other region is dirty. Safe single-line edits redraw only that line in both software and X11 OpenGL modes; other text edits repaint the editor viewport without repainting docked panes or tabs. OpenGL debug mode flashes the updated line for safe edits and the editor viewport for other editor changes.

The editor opens with a full-height file explorer beside the editor and a terminal below the editor column. Use `File > Open Folder...` to set the workspace root; the expandable explorer stays within that folder, and the workspace is remembered between launches. Drag either divider to resize its pane. Files open in editor tabs, which retain their buffer and cursor state while switching. On Linux, the terminal runs a persistent interactive Bash session in the workspace, loads the user's Bash configuration for completion and aliases, renders ANSI foreground colors, and supports basic full-screen TUIs with cursor addressing and alternate screens. Windows retains one-shot command execution.

Press **F3** or **Ctrl+Shift+P** to open the command list, including while a terminal has focus. Type to filter, use Up/Down to select, and press Enter or click a command to run it; Escape closes the list. **Restart** relaunches the program with its original arguments and saved settings after confirmation. Save your work first: unsaved edits are discarded and terminal sessions close.

In Settings, set `File dialog` to `Internal` to use the built-in file and folder picker. It offers Home, Documents, Desktop, Downloads, and recently selected locations. Use the arrow keys to select an entry, Enter to open it, Backspace to go up, or the mouse to browse. Directory scans and reading a file selected in this picker run in the background. The internal picker is also used on Linux when no native picker is available.

### Linux Terminal Compatibility

The status bar shows terminal columns and rows in character cells, using the same geometry sent to the PTY. The PTY has its size before Bash starts and follows pane and font resizing. Inline cursor-addressed redraws, alternate screens, delayed line wrapping, cursor/status queries, foreground/background theme queries, and UTF-8 screen symbols are supported. Terminal screen glyphs use the existing monospace font; glyphs absent from that font use a single-cell fallback. This is still a limited terminal emulator: complex emoji/combining-character shaping, wide-character layout, and complete SGR styling are not implemented.

Run `copilot` in the terminal to start Copilot CLI. CLI authentication is separate from the editor; use `/login` in Copilot if it requests sign-in. Startup rendering is covered by an optional graphical smoke capture, which does not submit a prompt or approve tool access:

```sh
CITETEXT_TERMINAL_SMOKE_COMMAND='timeout --kill-after=2s 8s copilot --disable-builtin-mcps --log-level none' \
  ./build/editor_ui_replay runtime/input.cpp "$PWD/build/ui-replay-copilot"
```

Use an absolute output directory for UI replay because its Bash completion test changes the shell's working directory.