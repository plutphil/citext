# Font Rendering Test

A C++17 text editor and rendering benchmark with Linux/X11 and Windows backends. The Linux benchmark compares SDL, GLFW, and X11 window paths with FreeType, Cairo, pixel-font, and OpenGL text renderers.

## Source Layout

- `include/lazy_editor/`: public editor, input, and renderer API.
- `src/app/`: editor executable entry point.
- `src/runtime/`: input commands, editing, document tabs, explorer, settings, layout, and terminal screen state.
- `src/platform/x11/`: X11 windows, event loop, clipboard, cursors, dialogs, image presentation, and POSIX PTY transport.
- `src/platform/win32/`: matching Windows services and one-shot terminal commands.
- `src/renderer/`: document and panel drawing, syntax colors, font caches, and software/OpenGL rendering.
- `src/benchmark/`: standalone benchmark window and text backends; `benchmarks/` contains its entry point.

CMake discovers implementation files with module-scoped `GLOB_RECURSE CONFIGURE_DEPENDS`, selecting only the current platform directory. Adding or removing a source in these directories triggers reconfiguration on the next build. Platform and renderer object libraries are assembled into the `editor_runtime` static library; consumers continue linking that target.

X11/Win32 are system integrations, while software/OpenGL are rendering choices. Input handling calls native services for clipboard, cursor, dialogs, and terminal keys, and calls the renderer to rebuild font caches without making WGL/GLX calls itself. The internal `Editor` class still owns shared state and native handles; this is a source and service-boundary separation, not a fully platform-independent document-model library. Its internal header remains at `src/editor.h` for tests and implementation units.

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

Run the editor with `./build/citetext`. The benchmark executable is `./build/bench`.

The editor opens with a full-height file explorer beside the editor and a terminal below the editor column. Use `File > Open Folder...` to set the workspace root; the expandable explorer stays within that folder, and the workspace is remembered between launches. Drag either divider to resize its pane. Files open in editor tabs, which retain their buffer and cursor state while switching. On Linux, the terminal runs a persistent interactive Bash session in the workspace, loads the user's Bash configuration for completion and aliases, renders ANSI foreground colors, and supports basic full-screen TUIs with cursor addressing and alternate screens. Windows retains one-shot command execution.

In Settings, set `File dialog` to `Internal` to use the built-in file and folder picker. It offers Home, Documents, Desktop, Downloads, and recently selected locations. Use the arrow keys to select an entry, Enter to open it, Backspace to go up, or the mouse to browse. Directory scans and reading a file selected in this picker run in the background. The internal picker is also used on Linux when no native picker is available.

### Linux Terminal Compatibility

The status bar shows terminal columns and rows in character cells, using the same geometry sent to the PTY. The PTY has its size before Bash starts and follows pane and font resizing. Inline cursor-addressed redraws, alternate screens, delayed line wrapping, cursor/status queries, foreground/background theme queries, and UTF-8 screen symbols are supported. Terminal screen glyphs use the existing monospace font; glyphs absent from that font use a single-cell fallback. This is still a limited terminal emulator: complex emoji/combining-character shaping, wide-character layout, and complete SGR styling are not implemented.

Run `copilot` in the terminal to start Copilot CLI. CLI authentication is separate from the editor; use `/login` in Copilot if it requests sign-in. Startup rendering is covered by an optional graphical smoke capture, which does not submit a prompt or approve tool access:

```sh
CITETEXT_TERMINAL_SMOKE_COMMAND='timeout --kill-after=2s 8s copilot --disable-builtin-mcps --log-level none' \
  ./build/editor_ui_replay src/runtime/editor_input.cpp "$PWD/build/ui-replay-copilot"
```

Use an absolute output directory for UI replay because its Bash completion test changes the shell's working directory.