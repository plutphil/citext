#include "editor.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <cstdlib>
#include <chrono>
#include <iostream>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

static void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

static void capture(Editor& editor, const std::filesystem::path& outputDirectory, const char* name);

struct EditorTestAccess {
    static void verifyPartialRedraw(const char* inputPath) {
        Editor editor(inputPath, true, false);
        require(editor.initializeWindow(), "partial redraw test window should initialize");
        const bool originalWrap = editor.lineWrap;
        const bool originalNumbers = editor.lineNumbers;
        const bool originalHighlight = editor.highlightLine;
        const bool originalExplorerRight = editor.explorerOnRight;
        editor.lines = {std::string(200, 'W'), "second line"};
        editor.cursorLine = editor.cursorColumn = editor.scroll = 0;
        editor.horizontalScroll = 0;
        editor.horizontalExtentDirty = true;
        for (bool wrapped : {false, true}) {
            editor.lineWrap = wrapped;
            editor.lineNumbers = wrapped;
            editor.highlightLine = !wrapped;
            editor.explorerOnRight = wrapped;
            editor.cursorColumn = wrapped ? editor.wrappedSegmentEnd(0, 0) + 2 : 2;
            editor.selectionAnchorLine = 0;
            editor.selectionAnchorColumn = 0;
            editor.selectionActive = true;
            editor.caretVisible = true;
            editor.lastFrameMs = 0;
            editor.dirty = true;
            require(editor.renderIfDirty(), "initial caret frame should render");
            require(!editor.caretBackground.pixels.empty(), "visible caret should cache its background");
            const auto priorStatusFrame = std::vector<unsigned int>(editor.softwarePixels,
                editor.softwarePixels + size_t(editor.width) * editor.height);
            editor.lastFrameMs = 12.5;
            editor.redrawSoftwareStatusBar();
            const int statusTop = editor.height - editor.statusBarHeight();
            const auto statusUpdatedFrame = std::vector<unsigned int>(editor.softwarePixels,
                editor.softwarePixels + size_t(editor.width) * editor.height);
            require(std::equal(priorStatusFrame.begin(), priorStatusFrame.begin() + size_t(statusTop) * editor.width,
                               statusUpdatedFrame.begin()), "status refresh should leave the rest of the frame untouched");
            require(!std::equal(priorStatusFrame.begin() + size_t(statusTop) * editor.width,
                                priorStatusFrame.end(), statusUpdatedFrame.begin() + size_t(statusTop) * editor.width),
                    "status refresh should update the status pixels");
            editor.lastFrameMs = 0;
            editor.redrawSoftwareStatusBar();
            const auto visible = std::vector<unsigned int>(editor.softwarePixels,
                editor.softwarePixels + size_t(editor.width) * editor.height);
            editor.caretVisible = false;
            editor.drawCaretLine();
            require(!editor.dirty && editor.lastFrameMs == 0, "blinking should not render a full frame");
            const auto hidden = std::vector<unsigned int>(editor.softwarePixels,
                editor.softwarePixels + size_t(editor.width) * editor.height);
            require(hidden != visible, "hiding the caret should update its pixels");
            editor.draw();
            require(std::equal(hidden.begin(), hidden.begin() + size_t(statusTop) * editor.width, editor.softwarePixels),
                "cached caret background should match a full redraw over selected text");
            editor.caretVisible = true;
            editor.setDebugRedraw(wrapped);
            editor.drawCaretLine();
            editor.setDebugRedraw(false);
            require(std::equal(visible.begin(), visible.begin() + size_t(statusTop) * editor.width, editor.softwarePixels),
                "showing the caret should restore the frame without leaving debug pink pixels");

            editor.clearSelection();
            editor.draw();
            editor.dirty = false;
            require(editor.handleKey({EditorKey::Right, false, false, false, ""}), "caret movement should be handled");
            require(editor.partialRedrawCaret, "same-row movement should request caret-only redraw");
            require(editor.partialRedrawEditor, "same-row movement should have a viewport fallback");
            editor.lastFrameMs = 0;
            require(editor.renderIfDirty(), "caret-only movement should render");
            const auto moved = std::vector<unsigned int>(editor.softwarePixels,
                editor.softwarePixels + size_t(editor.width) * editor.height);
            editor.lastFrameMs = 0;
            editor.draw();
            require(std::equal(moved.begin(), moved.begin() + size_t(statusTop) * editor.width, editor.softwarePixels),
                "caret-only movement should match a full redraw at the old and new positions");
            editor.dirty = true;
            editor.handleKey({EditorKey::Right, false, false, false, ""});
            require(!editor.partialRedrawCaret, "pending damage must not be replaced by caret-only redraw");
        }
        editor.lineWrap = false;
        editor.cursorColumn = 0;
        editor.cursorLine = 1;
        editor.scroll = 0;
        editor.horizontalScroll = 0;
        editor.lastFrameMs = 0;
        editor.dirty = true;
        require(editor.renderIfDirty(), "line edit test frame should render");
        editor.handleKey({EditorKey::Unknown, false, false, false, "x"});
        require(editor.partialRedrawLine == 1, "safe single-line edits should request line-only redraw");
        editor.lastFrameMs = 0;
        require(editor.renderIfDirty(), "partial line should render");
        const auto edited = std::vector<unsigned int>(editor.softwarePixels,
            editor.softwarePixels + size_t(editor.width) * editor.height);
        editor.lastFrameMs = 0;
        editor.draw();
        const size_t contentPixels = size_t(editor.height - editor.statusBarHeight()) * editor.width;
        require(std::equal(edited.begin(), edited.begin() + contentPixels, editor.softwarePixels),
            "partial line edits should preserve right-side pane pixels and match a full redraw");

        editor.lineWrap = true;
        editor.cursorLine = 0;
        editor.cursorColumn = 2;
        editor.scroll = 0;
        editor.horizontalScroll = 0;
        editor.dirty = true;
        require(editor.renderIfDirty(), "wrapped editor baseline should render");
        const auto wrappedBefore = std::vector<unsigned int>(editor.softwarePixels,
            editor.softwarePixels + size_t(editor.width) * editor.height);
        editor.handleKey({EditorKey::Unknown, false, false, false, "x"});
        require(editor.partialRedrawEditor && editor.partialRedrawLine < 0,
            "wrapped edits should request an editor-viewport redraw");
        require(editor.renderIfDirty(), "wrapped editor viewport should render");
        const int editorLeft = editor.editorContentLeft();
        const int editorTop = editor.editorContentTop();
        const int editorRight = editor.editorContentRight();
        const int editorBottom = editor.editorContentBottom();
        const int horizontalTop = editor.horizontalScrollbarTop();
        const int horizontalBottom = horizontalTop + editor.horizontalScrollbarHeight();
        const int wrappedStatusTop = editor.height - editor.statusBarHeight();
        bool viewportPixelsChanged = false;
        bool outsideViewportUnchanged = true;
        for (int y = 0; y < wrappedStatusTop; ++y) {
            for (int x = 0; x < editor.width; ++x) {
                const size_t index = size_t(y) * editor.width + size_t(x);
                const bool inViewport = x >= editorLeft && x < editorRight &&
                    ((y >= editorTop && y < editorBottom) || (y >= horizontalTop && y < horizontalBottom));
                if (inViewport) viewportPixelsChanged |= wrappedBefore[index] != editor.softwarePixels[index];
                else outsideViewportUnchanged &= wrappedBefore[index] == editor.softwarePixels[index];
            }
        }
        require(viewportPixelsChanged, "wrapped edit should update editor viewport pixels");
        require(outsideViewportUnchanged, "wrapped edit should preserve pixels outside the editor viewport");

        editor.lineWrap = false;
        editor.lines.assign(100, "navigation line");
        editor.cursorLine = editor.cursorColumn = editor.scroll = 0;
        editor.horizontalScroll = 0;
        editor.dirty = true;
        require(editor.renderIfDirty(), "navigation baseline should render");
        require(editor.handleKey({EditorKey::Down, false, false, false, ""}),
            "down arrow should move the caret");
        require(editor.partialRedrawEditor && !editor.partialRedrawCaret,
            "moving between document rows should request an editor-viewport redraw");
        require(editor.renderIfDirty(), "row-changing arrow movement should redraw the editor viewport");

        editor.cursorLine = editor.cursorColumn = 0;
        editor.scroll = 0;
        editor.dirty = true;
        require(editor.renderIfDirty(), "scroll baseline should render");
        editor.handleButtonPress({editor.editorContentLeft() + 20, editor.editorContentTop() + 20, 5});
        require(editor.scroll == 3 && editor.partialRedrawEditor,
            "mouse-wheel scrolling should request an editor-viewport redraw");
        require(editor.renderIfDirty(), "mouse-wheel scrolling should redraw only the editor viewport");

        const auto savedTerminalOutput = editor.terminalOutput;
        const auto savedTerminalColors = editor.terminalOutputColors;
        const size_t savedTerminalScroll = editor.terminalScroll;
        const bool savedTerminalVisible = editor.terminalVisible;
        editor.terminalVisible = true;
        editor.terminalScroll = 0;
        editor.terminalOutput.assign(24, "panel content before partial redraw");
        editor.terminalOutputColors.clear();
        editor.dirty = true;
        require(editor.renderIfDirty(), "terminal panel baseline should render");
        const auto terminalBefore = std::vector<unsigned int>(editor.softwarePixels,
            editor.softwarePixels + size_t(editor.width) * editor.height);
        editor.terminalOutput.assign(24, "panel content after partial redraw");
        editor.partialRedrawPanel = Editor::PanelRedraw::Terminal;
        editor.dirty = true;
        require(editor.renderIfDirty(), "terminal panel should render independently");
        const int terminalLeft = editor.editorContentLeft();
        const int terminalTop = editor.editorContentBottom();
        const int terminalRight = editor.editorContentRight();
        const int terminalBottom = editor.explorerContentBottom();
        const int statusTop = editor.height - editor.statusBarHeight();
        bool terminalPixelsChanged = false;
        bool outsideTerminalUnchanged = true;
        for (int y = 0; y < statusTop; ++y) {
            for (int x = 0; x < editor.width; ++x) {
                const size_t index = size_t(y) * editor.width + size_t(x);
                const bool inTerminal = x >= terminalLeft && x < terminalRight &&
                                        y >= terminalTop && y < terminalBottom;
                if (inTerminal) terminalPixelsChanged |= terminalBefore[index] != editor.softwarePixels[index];
                else outsideTerminalUnchanged &= terminalBefore[index] == editor.softwarePixels[index];
            }
        }
        require(terminalPixelsChanged, "terminal content change should update panel pixels");
        require(outsideTerminalUnchanged, "terminal redraw should not update pixels outside its panel");
        editor.terminalOutput = savedTerminalOutput;
        editor.terminalOutputColors = savedTerminalColors;
        editor.terminalScroll = savedTerminalScroll;
        editor.terminalVisible = savedTerminalVisible;
        editor.dirty = true;
        require(editor.renderIfDirty(), "restored terminal panel should render");
        editor.lineWrap = originalWrap;
        editor.lineNumbers = originalNumbers;
        editor.highlightLine = originalHighlight;
        editor.explorerOnRight = originalExplorerRight;
    }

    static void sendText(Editor& editor, const std::string& text) {
        for (unsigned char character : text) {
#ifdef _WIN32
            MSG message{};
        message.message = character == '\n' ? WM_KEYDOWN : WM_CHAR;
        message.wParam = character == '\n' ? VK_RETURN : character;
            bool open = true;
            require(editor.dispatchWin32InputMessage(message, false, false, false, open) && open,
            "injected keyboard message should be handled");
#else
            EditorKeyEvent event{};
        if (character == '\n') event.key = EditorKey::Enter;
        else event.text.push_back(char(character));
            require(editor.handleKey(event), "injected character event should be handled");
#endif
        }
    }

    static void movePointer(Editor& editor, int x, int y) {
#ifdef _WIN32
        MSG message{};
        message.message = WM_MOUSEMOVE;
        message.lParam = MAKELPARAM(x, y);
        bool open = true;
        require(editor.dispatchWin32InputMessage(message, false, false, false, open),
                "injected pointer motion should be handled");
#else
        editor.handlePointerMove(x, y);
#endif
    }

    static void click(Editor& editor, int x, int y) {
#ifdef _WIN32
        MSG message{};
    message.message = WM_MOUSEMOVE;
    message.lParam = MAKELPARAM(x, y);
    bool open = true;
    require(editor.dispatchWin32InputMessage(message, false, false, false, open),
        "injected pointer motion before click should be handled");
        message.message = WM_LBUTTONDOWN;
        require(editor.dispatchWin32InputMessage(message, false, false, false, open),
                "injected mouse-down message should be handled");
        message.message = WM_LBUTTONUP;
        require(editor.dispatchWin32InputMessage(message, false, false, false, open),
                "injected mouse-up message should be handled");
#else
        editor.handlePointerMove(x, y);
        editor.handleButtonPress({x, y, 1, false, false});
        editor.cancelPointerDrag();
#endif
    }

    static void wheel(Editor& editor, int button, bool shift) {
#ifdef _WIN32
        POINT point{editor.width / 2, editor.height / 2};
        require(ClientToScreen(editor.window, &point) != 0, "client point should convert to screen coordinates");
        MSG message{};
        message.message = WM_MOUSEWHEEL;
        message.wParam = MAKEWPARAM(shift ? MK_SHIFT : 0, button == 4 ? WHEEL_DELTA : -WHEEL_DELTA);
        message.lParam = MAKELPARAM(point.x, point.y);
        bool open = true;
        require(editor.dispatchWin32InputMessage(message, false, shift, false, open),
                "injected mouse-wheel message should be handled");
#else
        editor.handleButtonPress({editor.width / 2, editor.height / 2, button, false, shift});
#endif
    }

    static bool blinkKeepsCurrentScroll(Editor& editor) {
        int currentScroll = verticalScroll(editor);
        editor.lastFrameMs = 9876.0;
        editor.caretVisible = !editor.caretVisible;
        editor.drawCaretLine();
        return verticalScroll(editor) == currentScroll && !editor.dirty && editor.lastFrameMs == 9876.0;
    }

    static int verticalScroll(const Editor& editor) { return int(editor.scroll); }
    static int horizontalScroll(const Editor& editor) { return editor.horizontalScroll; }
    static bool lineNumbersEnabled(const Editor& editor) { return editor.lineNumbers; }
    static bool menuClosed(const Editor& editor) { return editor.menuOpen == -1; }
    static int menuBarHeight(const Editor& editor) { return editor.menuBarHeight(); }
    static int menuItemHeight(const Editor& editor) { return editor.menuItemHeightPx(); }
    static int width(const Editor& editor) { return editor.width; }
    static int height(const Editor& editor) { return editor.height; }
    static void stopCaretBlink(Editor& editor) { editor.blinkEnabled = false; }
    static void useCurrentLayout(Editor& editor) { editor.threeColumnLayout = false; }
    static void verifyFallbackPixels(Editor& editor) {
        const Glyph& fallback = editor.uiGlyphs[127];
        require(fallback.width > 0 && fallback.height > 0, "fallback should have a visible bitmap");
        editor.drawText(std::string("\x80\xff", 2), 20.f, 40.f, 1.f, 0.f, 0.f);
        editor.drawText(std::string("\x7f", 1), float(20 + 2 * fallback.advance), 40.f, 0.f, 1.f, 0.f);
        for (int glyphY = 0; glyphY < fallback.height; ++glyphY) {
            for (int glyphX = 0; glyphX < 3 * fallback.advance; ++glyphX) {
                unsigned int expected = glyphX < 2 * fallback.advance ? 0xff0000u : 0x00ff00u;
                require(editor.softwarePixels[size_t(40 - fallback.top + glyphY) * editor.width + 20 + glyphX] == expected,
                    "unknown glyphs should be solid blocks in the requested foreground color with cell spacing");
            }
        }
        const auto savedLines = editor.lines;
        editor.lines = {std::string("// \x80", 4)};
        bool blockComment = false;
        editor.drawLine(0, blockComment);
        int blockX = editor.textContentLeft();
        for (unsigned char character : std::string("// ")) blockX += editor.glyphs[character].advance;
        const Glyph& documentFallback = editor.glyphs[127];
        require(editor.softwarePixels[size_t(editor.editorContentTop() + editor.textPaddingPx() + editor.ascent -
            documentFallback.top) * editor.width + blockX] == 0x7a8ca0u,
            "unknown document glyph should retain its syntax foreground color");
        editor.lines = savedLines;
    }
#ifndef _WIN32
    static bool waitForTerminalText(Editor& editor, const std::string& expected) {
        auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
        while (std::chrono::steady_clock::now() < deadline) {
            editor.pollTerminalOutput();
            for (const std::string& line : editor.terminalOutput)
                if (line.find(expected) != std::string::npos) return true;
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
        return false;
    }

    static bool waitForExtraTerminalText(Editor& editor, const std::string& expected) {
        auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
        while (std::chrono::steady_clock::now() < deadline) {
            editor.pollExtraTerminalOutput();
            for (const std::string& line : editor.extraTerminalSession.output)
                if (line.find(expected) != std::string::npos) return true;
            if (editor.extraTerminalSession.currentLine.find(expected) != std::string::npos) return true;
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
        return false;
    }

    static bool waitForExtraTerminalScreenMode(Editor& editor, bool enabled) {
        auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
        while (std::chrono::steady_clock::now() < deadline) {
            editor.pollExtraTerminalOutput();
            if (editor.extraTerminalSession.screenMode == enabled) return true;
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
        return false;
    }

    static bool waitForTerminalLine(Editor& editor, const std::string& expected) {
        auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
        while (std::chrono::steady_clock::now() < deadline) {
            editor.pollTerminalOutput();
            for (const std::string& line : editor.terminalOutput)
                if (line == expected) return true;
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
        return false;
    }

    static bool waitForTerminalCurrentText(Editor& editor, const std::string& expected) {
        auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
        while (std::chrono::steady_clock::now() < deadline) {
            editor.pollTerminalOutput();
            if (editor.terminalCurrentLine.find(expected) != std::string::npos) return true;
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
        return false;
    }

    static bool waitForTerminalScreenMode(Editor& editor, bool enabled) {
        auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
        while (std::chrono::steady_clock::now() < deadline) {
            editor.pollTerminalOutput();
            if (editor.terminalScreenMode == enabled) return true;
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
        return false;
    }

    static void terminalShortcut(Editor& editor, char key) {
        EditorKeyEvent event{};
        event.key = static_cast<EditorKey>(key);
        event.control = true;
        event.shift = true;
        require(editor.handleKey(event), "terminal clipboard shortcut should be handled");
    }

    static void sendTerminalTab(Editor& editor) {
        EditorKeyEvent event{};
        event.key = EditorKey::Tab;
        require(editor.handleKey(event), "terminal Tab key should reach Bash");
    }

    static bool pumpClipboard(Editor& editor) {
        auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
        while (std::chrono::steady_clock::now() < deadline) {
            bool received = false;
            while (XPending(editor.display)) {
                XEvent event{};
                XNextEvent(editor.display, &event);
                if (event.type == SelectionRequest || event.type == SelectionNotify) {
                    editor.handleSelectionEvent(event);
                    if (event.type == SelectionNotify) received = true;
                }
            }
            editor.pollTerminalOutput();
            if (received && !editor.awaitingClipboard) return true;
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
        return false;
    }
#endif

#ifndef _WIN32
    static void smokeTerminal(const char* inputPath, const std::filesystem::path& outputDirectory, const char* command) {
        const std::string testConfig = (outputDirectory / "preferences").string();
        setenv("XDG_CONFIG_HOME", testConfig.c_str(), 1);
        Editor editor(inputPath, true, false);
        require(editor.initializeWindow(), "terminal smoke window should initialize");
        render(editor);
        editor.terminalHeight = 500;
        editor.resizeTerminal();
        editor.terminalFocused = true;
        editor.writeTerminalInput(std::string(command) + "\n");
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
        while (std::chrono::steady_clock::now() < deadline) {
            editor.pollTerminalOutput();
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
        require(editor.terminalScreenMode, "interactive CLI should use cursor-addressed output");
        capture(editor, outputDirectory, "terminal-smoke");
        editor.writeTerminalInput("\003\003");
    }
#endif

    static int replay(const char* inputPath, const std::filesystem::path& outputDirectory) {
        const char* previousConfig = std::getenv(
    #ifdef _WIN32
            "APPDATA"
    #else
            "XDG_CONFIG_HOME"
    #endif
        );
        bool hadConfig = previousConfig != nullptr;
        std::string savedConfig = hadConfig ? previousConfig : "";
        std::string testConfig = (outputDirectory / "preferences").string();
    #ifdef _WIN32
        _putenv_s("APPDATA", testConfig.c_str());
    #else
        setenv("XDG_CONFIG_HOME", testConfig.c_str(), 1);
    #endif
        verifyPartialRedraw(inputPath);
        Editor editor(inputPath, true, false);
        EditorTestAccess::useCurrentLayout(editor);
        require(editor.initializeWindow(), "test editor window should initialize");
    #ifndef _WIN32
        require(editor.terminalMasterFd >= 0, "visible terminal should start Bash without keyboard input");
        auto startupDeadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
        while (editor.terminalCurrentLine.empty() && editor.terminalOutput.empty() &&
               std::chrono::steady_clock::now() < startupDeadline) {
            editor.pollTerminalOutput();
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
        require(!editor.terminalCurrentLine.empty() || !editor.terminalOutput.empty(),
            "Bash should produce startup output before any keyboard input");
    #endif
        stopCaretBlink(editor);
        editor.lineNumbers = false;
        editor.lines.emplace_back(240, 'W');
        require(editor.explorerVisible && editor.terminalVisible, "explorer and terminal should be visible initially");
        require(horizontalScroll(editor) == 0, "horizontal scroll should start at zero");
        capture(editor, outputDirectory, "00-initial");
        verifyFallbackPixels(editor);

        sendText(editor, "UI replay\n");
        require(editor.lines[0].rfind("UI replay", 0) == 0, "simulated typing should edit the document");
        capture(editor, outputDirectory, "01-typed");

        movePointer(editor, 100, 14);
        click(editor, 100, 14);
        require(editor.menuOpen == 1, "clicking View should open its menu");
        capture(editor, outputDirectory, "02-view-menu");

        click(editor, 82, menuBarHeight(editor) + 6 * menuItemHeight(editor) + 8);
        require(lineNumbersEnabled(editor), "clicking Line numbers should enable them");
        require(menuClosed(editor), "selecting a menu item should close the menu");
        capture(editor, outputDirectory, "03-line-numbers");

        click(editor, 82, 14);
        click(editor, 82, menuBarHeight(editor) + 7 * menuItemHeight(editor) + 8);
        require(editor.lineWrap, "clicking Line wrap should enable wrapping");
        size_t longLine = editor.lines.size() - 1;
        require(editor.visualRowCount(longLine) > 1, "long source lines should occupy multiple wrapped rows");
        require(editor.maxHorizontalScroll() == 0, "wrapped lines should not use horizontal scrolling");
        editor.cursorLine = longLine;
        editor.cursorColumn = editor.lines[longLine].size();
        size_t lastWrappedRow = editor.visualRowForPosition(editor.cursorLine, editor.cursorColumn);
        EditorKeyEvent up{};
        up.key = EditorKey::Up;
        require(editor.handleKey(up), "Up should move the editor caret");
        require(editor.visualRowForPosition(editor.cursorLine, editor.cursorColumn) + 1 == lastWrappedRow,
            "Up should move between wrapped rows");
        capture(editor, outputDirectory, "03-line-wrap");
        click(editor, 82, 14);
        click(editor, 82, menuBarHeight(editor) + 7 * menuItemHeight(editor) + 8);

        click(editor, 82, 14);
        click(editor, 82, menuBarHeight(editor) + 8 * menuItemHeight(editor) + 8);
        require(!editor.explorerVisible, "View menu should hide the file explorer");
        capture(editor, outputDirectory, "04-explorer-hidden");
        click(editor, 82, 14);
        click(editor, 82, menuBarHeight(editor) + 9 * menuItemHeight(editor) + 8);
        require(!editor.terminalVisible, "View menu should hide the terminal");
        capture(editor, outputDirectory, "05-terminal-hidden");
        click(editor, 82, 14);
        click(editor, 82, menuBarHeight(editor) + 8 * menuItemHeight(editor) + 8);
        click(editor, 82, 14);
        click(editor, 82, menuBarHeight(editor) + 9 * menuItemHeight(editor) + 8);
        require(editor.explorerVisible && editor.terminalVisible, "View menu should restore both panes");

        click(editor, 82, 14);
        click(editor, 82, menuBarHeight(editor) + 10 * menuItemHeight(editor) + 8);
        require(editor.explorerOnRight && editor.editorContentLeft() == 0 &&
            editor.editorContentRight() < editor.width, "View menu should dock the explorer on the right");
        int oldRightExplorerWidth = editor.explorerWidthPx();
        int rightExplorerSplitX = editor.explorerSplitterX();
        editor.handleButtonPress({rightExplorerSplitX, editor.editorContentTop() + 12, 1, false, false});
        editor.handlePointerMove(rightExplorerSplitX - 24, editor.editorContentTop() + 12);
        editor.cancelPointerDrag();
        require(editor.explorerWidthPx() > oldRightExplorerWidth,
            "right-docked explorer splitter should resize the panel");
        click(editor, 82, 14);
        click(editor, 82, menuBarHeight(editor) + 10 * menuItemHeight(editor) + 8);
        require(!editor.explorerOnRight, "View menu should return the explorer to the left");

        int oldExplorerWidth = editor.explorerWidthPx();
        int explorerSplitY = editor.editorContentTop() + 12;
        editor.handleButtonPress({oldExplorerWidth, explorerSplitY, 1, false, false});
        editor.handlePointerMove(oldExplorerWidth + 32, explorerSplitY);
        editor.cancelPointerDrag();
        require(editor.explorerWidthPx() > oldExplorerWidth, "explorer split line should resize the sidebar");

        int oldTerminalHeight = editor.terminalHeightPx();
        int terminalSplitY = editor.editorContentBottom();
        editor.handleButtonPress({editor.editorContentLeft() + 80, terminalSplitY, 1, false, false});
        editor.handlePointerMove(editor.editorContentLeft() + 80, terminalSplitY - 24);
        editor.cancelPointerDrag();
        require(editor.terminalHeightPx() > oldTerminalHeight, "terminal split line should resize the terminal");

        click(editor, width(editor) / 2, EditorTestAccess::height(editor) - 30 - 90);
        EditorTestAccess::sendText(editor, "echo terminal-test\n");
    #ifdef _WIN32
        bool terminalOutputFound = false;
        for (const std::string& line : editor.terminalOutput)
            if (line.find("terminal-test") != std::string::npos) terminalOutputFound = true;
        require(terminalOutputFound, "terminal should execute a command and capture its output");
    #else
        require(waitForTerminalText(editor, "terminal-test"), "interactive Bash should run a command and capture its output");
        EditorTestAccess::sendText(editor, "cd /tmp\npwd\n");
        require(waitForTerminalText(editor, "/tmp"), "interactive Bash should preserve its working directory between commands");
        EditorTestAccess::sendText(editor, "read -p 'answer: ' value\n");
        require(waitForTerminalCurrentText(editor, "answer: "), "interactive Bash should display its read prompt");
        EditorTestAccess::sendText(editor, "hello\nprintf '%s\\n' \"$value\"\n");
        require(waitForTerminalLine(editor, "hello"), "interactive Bash should accept input while a command is waiting");
        EditorTestAccess::sendText(editor, "printf 'old\\rnew\\n'\n");
        require(waitForTerminalLine(editor, "new"), "carriage-return redraw should preserve only the rewritten terminal line");
        require(std::find(editor.terminalOutput.begin(), editor.terminalOutput.end(), "old") == editor.terminalOutput.end(),
            "carriage return should overwrite a line instead of committing stale output");
        EditorTestAccess::sendText(editor, "printf '\\033[31mcolor-probe\\033[0m\\n'\n");
        require(waitForTerminalLine(editor, "color-probe"), "terminal should display ANSI-colored output");
        bool ansiRedFound = false;
        for (size_t lineIndex = 0; lineIndex < editor.terminalOutput.size(); ++lineIndex) {
            if (editor.terminalOutput[lineIndex] == "color-probe" && lineIndex < editor.terminalOutputColors.size() &&
                !editor.terminalOutputColors[lineIndex].empty() && editor.terminalOutputColors[lineIndex][0] == 1)
                ansiRedFound = true;
        }
        require(ansiRedFound, "ANSI SGR red should be retained for terminal rendering");
        EditorTestAccess::sendText(editor, "printf '\\033[Kreadline-erase-probe\\n'\n");
        require(waitForTerminalLine(editor, "readline-erase-probe"), "terminal should retain output around line-erase escapes");
        require(!editor.terminalScreenMode, "a line erase escape alone should not enter TUI screen mode");
        EditorTestAccess::sendText(editor, "printf '\\033[?1049h\\033[2J\\033[3;5H\\033[32mTUI-probe\\033[0m\\033[?25l'\n");
        require(waitForTerminalScreenMode(editor, true), "alternate-screen escape should activate TUI screen mode");
        require(waitForTerminalText(editor, "TUI-probe"), "TUI screen should render cursor-addressed output");
        require(!editor.terminalCursorVisible, "TUI cursor visibility escape should be applied");
        require(editor.terminalScreen[2].substr(0, 4) == U"    " &&
            editor.terminalScreen[2].find(U"TUI-probe") == 4,
            "TUI output should be written to the screen buffer");
        require(editor.terminalScreenColors[2][4] == 2,
            "TUI ANSI color should be retained in screen state");
        int initialScreenRows = editor.terminalScreenRows;
        editor.terminalHeight += 24;
        editor.resizeTerminal();
        require(editor.terminalScreenRows == editor.terminalVisibleRows() &&
            editor.terminalScreenRows >= initialScreenRows,
            "TUI screen rows should follow terminal pane resizing");
        editor.terminalFocused = true;
        EditorTestAccess::sendText(editor, "printf '\\033[?25h\\033[?1049l'\n");
        require(waitForTerminalScreenMode(editor, false), "alternate-screen exit should restore shell output mode");
        const auto completionDirectory = outputDirectory / "bash-completion";
        std::filesystem::create_directories(completionDirectory);
        { std::ofstream output(completionDirectory / "completion-probe-file"); output << "completion-marker\n"; }
        EditorTestAccess::sendText(editor, "cd " + completionDirectory.string() + "\ncat completion-probe-");
        EditorTestAccess::sendTerminalTab(editor);
        EditorTestAccess::sendText(editor, "\n");
        require(waitForTerminalText(editor, "completion-marker"), "Bash Tab should complete a filename in the workspace terminal");
        editor.terminalOutput = {"copy me"};
        editor.terminalOutputColors.clear();
        int terminalTextY = editor.editorContentBottom() + editor.scaleUi(34);
        int terminalTextX = editor.editorContentLeft() + editor.scaleUi(12);
        editor.handleButtonPress({terminalTextX, terminalTextY, 1, false, false});
        int selectedWidth = 0;
        const Glyph* terminalGlyphs = editor.terminalGlyphCache(editor.terminalFontSize);
        for (size_t column = 0; column < 4; ++column)
            selectedWidth += terminalGlyphs[static_cast<unsigned char>("copy me"[column])].advance;
        editor.handlePointerMove(terminalTextX + selectedWidth, terminalTextY);
        editor.cancelPointerDrag();
        EditorTestAccess::terminalShortcut(editor, 'C');
        require(editor.clipboardText == "copy", "Ctrl+Shift+C should copy selected terminal text");
        editor.clipboardText = "echo paste-ok\n";
        editor.publishClipboardText();
        EditorTestAccess::terminalShortcut(editor, 'V');
        require(EditorTestAccess::pumpClipboard(editor), "Ctrl+Shift+V should receive clipboard text");
        require(waitForTerminalText(editor, "paste-ok"), "pasted terminal text should reach Bash");
        editor.terminalOutput.clear();
        for (int line = 0; line < 80; ++line)
            editor.terminalOutput.push_back("terminal scroll line " + std::to_string(line));
        int originalUiFontSize = editor.uiFontSize;
        int originalTerminalFontSize = editor.terminalFontSize;
        int originalExtraTerminalFontSize = editor.extraTerminalSession.fontSize;
        editor.handleButtonPress({terminalTextX, terminalTextY, 4, true, false});
        require(editor.terminalFontSize > originalTerminalFontSize && editor.uiFontSize == originalUiFontSize &&
            editor.extraTerminalSession.fontSize == originalExtraTerminalFontSize,
            "Ctrl+wheel over terminal should zoom only that console");
        editor.terminalOutput.clear();
        editor.terminalOutputColors.clear();
        editor.terminalCurrentLine.clear();
        render(editor);
        int overlapCheckX = editor.editorContentRight() + editor.scaleUi(20);
        int overlapCheckY = editor.terminalOutputTop() + 4;
        unsigned int neighboringPanePixel = editor.softwarePixels[size_t(overlapCheckY) * editor.width + overlapCheckX];
        editor.terminalOutput.assign(1, std::string(200, 'M'));
        render(editor);
        require(editor.softwarePixels[size_t(overlapCheckY) * editor.width + overlapCheckX] == neighboringPanePixel,
            "middle terminal text should be clipped at the neighboring terminal pane");
        editor.terminalOutput.clear();
        for (int line = 0; line < 80; ++line)
            editor.terminalOutput.push_back("terminal scroll line " + std::to_string(line));
        require(editor.maxTerminalScroll() > 0, "long terminal output should have a scrollbar");
        int trackX = editor.width - editor.scrollbarWidthPx() + editor.scaleUi(8);
        int trackTop = editor.terminalOutputTop();
        int trackBottom = editor.terminalOutputBottom();
        int thumbHeight = editor.terminalScrollbarThumbHeight(trackBottom - trackTop);
        size_t maxTerminalScroll = editor.maxTerminalScroll();
        editor.handleButtonPress({trackX, trackTop + 1, 1, false, false});
        require(editor.terminalScroll == maxTerminalScroll,
            "terminal scrollbar top should select the oldest output");
        editor.handleButtonPress({trackX, trackBottom - 2, 1, false, false});
        require(editor.terminalScroll == 0,
            "terminal scrollbar bottom should select the newest output");
        editor.handleButtonPress({trackX, trackBottom - thumbHeight / 2, 1, false, false});
        editor.handlePointerMove(trackX, trackTop + thumbHeight / 2);
        editor.cancelPointerDrag();
        require(editor.terminalScroll == maxTerminalScroll,
            "terminal scrollbar thumb should drag from newest to oldest output");

        int tuiOriginalExplorerWidth = editor.explorerWidthPx();
        int tuiOriginalTerminalHeight = editor.terminalHeightPx();
        editor.terminalFocused = true;
        EditorTestAccess::sendText(editor, "printf '\\033[?1049h\\033[2J'\n");
        require(waitForTerminalScreenMode(editor, true), "alternate screen should reactivate for split resizing");
        int previousScreenColumns = editor.terminalScreenColumns;
        int tuiExplorerSplitY = editor.editorContentTop() + 12;
        editor.handleButtonPress({editor.explorerWidthPx(), tuiExplorerSplitY, 1, false, false});
        editor.handlePointerMove(editor.width * 3 / 4, tuiExplorerSplitY);
        editor.cancelPointerDrag();
        require(editor.explorerWidthPx() > editor.width / 2,
            "explorer split should expand beyond half the window");
        require(editor.terminalScreenColumns < previousScreenColumns,
            "TUI columns should follow the terminal width after expanding the explorer");
        int previousScreenRows = editor.terminalScreenRows;
        int tuiTerminalSplitY = editor.editorContentBottom();
        editor.handleButtonPress({editor.editorContentLeft() + 80, tuiTerminalSplitY, 1, false, false});
        editor.handlePointerMove(editor.editorContentLeft() + 80,
            editor.explorerContentBottom() - editor.height * 3 / 4);
        editor.cancelPointerDrag();
        require(editor.terminalHeightPx() > editor.height / 2,
            "terminal split should expand beyond half the window");
        require(editor.terminalScreenRows == editor.terminalVisibleRows() &&
            editor.terminalScreenRows >= previousScreenRows,
            "TUI screen rows should follow terminal pane resizing");
        editor.handleButtonPress({editor.explorerWidthPx(), tuiExplorerSplitY, 1, false, false});
        editor.handlePointerMove(tuiOriginalExplorerWidth, tuiExplorerSplitY);
        editor.cancelPointerDrag();
        int restoreTerminalSplitY = editor.editorContentBottom();
        editor.handleButtonPress({editor.editorContentLeft() + 80, restoreTerminalSplitY, 1, false, false});
        editor.handlePointerMove(editor.editorContentLeft() + 80,
            editor.explorerContentBottom() - tuiOriginalTerminalHeight);
        editor.cancelPointerDrag();
        editor.terminalFocused = true;
        EditorTestAccess::sendText(editor, "printf '\\033[?1049l'\n");
        require(waitForTerminalScreenMode(editor, false), "alternate screen should exit after split resizing");
    #endif

        movePointer(editor, width(editor) / 2, height(editor) / 2);
        wheel(editor, 5, false);
        require(verticalScroll(editor) > 0, "wheel input should scroll down");
        capture(editor, outputDirectory, "06-vertical-scroll");

        int scrollBeforeUp = verticalScroll(editor);
        for (int step = 0; step < 4; ++step) wheel(editor, 5, false);
        wheel(editor, 4, false);
        require(verticalScroll(editor) < scrollBeforeUp + 12 && verticalScroll(editor) > scrollBeforeUp,
            "scroll-up input should reduce the accumulated downward scroll");
        capture(editor, outputDirectory, "07-vertical-scroll-up");
        require(blinkKeepsCurrentScroll(editor), "caret blink after scrolling should preserve scroll state without a full redraw");
        capture(editor, outputDirectory, "08-caret-blink-after-scroll");

        wheel(editor, 5, true);
        require(horizontalScroll(editor) > 0, "Shift+wheel should scroll horizontally");
        capture(editor, outputDirectory, "09-horizontal-scroll");

        editor.lines.assign(10000, "x");
        editor.lineNumbers = true;
        editor.scroll = 0;
        editor.horizontalExtentDirty = true;
        int topGutterWidth = editor.lineNumberGutterWidth();
        editor.scroll = editor.lines.size() - size_t(editor.visibleRows());
        int bottomGutterWidth = editor.lineNumberGutterWidth();
        require(bottomGutterWidth > topGutterWidth,
            "line-number gutter should size itself from the visible line numbers");

        const auto tabDirectory = outputDirectory / "tabs";
        std::filesystem::create_directories(tabDirectory);
        const auto firstDocument = tabDirectory / "first.txt";
        const auto secondDocument = tabDirectory / "second.txt";
        { std::ofstream output(firstDocument); output << "alpha\n"; }
        { std::ofstream output(secondDocument); output << "beta\n"; }
        require(editor.openDocument(firstDocument.string()), "first test document should open as a tab");
        EditorTestAccess::sendText(editor, "!");
        require(editor.openDocument(secondDocument.string()), "second test document should open as a tab");
        EditorTestAccess::sendText(editor, "?");
        int tabArea = width(editor) - editor.editorContentLeft() - editor.scaleUi(36);
        int tabWidth = std::max(editor.scaleUi(80), std::min(editor.scaleUi(180), tabArea / 3));
        click(editor, editor.editorContentLeft() + tabWidth + 5, editor.menuBarHeight() + 10);
        require(editor.activeTab == 1 && editor.lines[0] == "!alpha", "switching tabs should preserve the first document edit");
        click(editor, editor.editorContentLeft() + tabWidth * 2 + 5, editor.menuBarHeight() + 10);
        require(editor.activeTab == 2 && editor.lines[0] == "?beta", "switching tabs should preserve the second document edit");
        EditorTestAccess::render(editor);
        int closePixelX = editor.editorContentLeft() + tabWidth * 3 - editor.scaleUi(28) + 2;
        int closePixelY = editor.menuBarHeight() +
                  (editor.tabBarHeight() - editor.scaleUi(22)) / 2 + 2;
        size_t closePixelIndex = size_t(closePixelY) * size_t(width(editor)) + size_t(closePixelX);
        unsigned int normalClosePixel = editor.softwarePixels[closePixelIndex];
        int closeX = editor.editorContentLeft() + tabWidth * 3 - editor.scaleUi(15);
        int tabY = editor.menuBarHeight() + 10;
        movePointer(editor, closeX, tabY);
        require(editor.hoveredTabClose == 2, "moving over the tab X should activate its hover state");
        require(!editor.dirty && editor.softwarePixels[closePixelIndex] != normalClosePixel,
            "hover entry should partially redraw the close square without a full-frame redraw");
        movePointer(editor, editor.editorContentLeft() + tabWidth * 2 + 5, tabY);
        require(editor.hoveredTabClose == -1, "moving away from the tab X should clear its hover state");
        require(!editor.dirty, "hover exit should not schedule a full-frame redraw");
        require(editor.softwarePixels[closePixelIndex] == normalClosePixel,
            "hover exit should partially restore the close square");
        click(editor, closeX, tabY);
        require(editor.tabs.size() == 2 && editor.activeTab == 1 && editor.lines[0] == "!alpha",
            "clicking a tab X should close it and activate the neighboring tab");

        const auto workspaceDirectory = outputDirectory / "many-files";
        std::filesystem::create_directories(workspaceDirectory / "nested-folder");
        { std::ofstream output(workspaceDirectory / "nested-folder" / "nested.txt"); output << "nested\n"; }
        for (int index = 0; index < 40; ++index)
            std::ofstream(workspaceDirectory / ("item-" + std::to_string(index) + ".txt"));
        require(editor.setWorkspaceFolder(workspaceDirectory.string()), "workspace folder should open successfully");
        require(editor.maxExplorerScroll() > 0, "large explorer directories should expose a scroll range");
        require(!editor.explorerItems.empty() && editor.explorerItems[0].directory,
                "workspace directories should sort ahead of files");
        editor.activateExplorerEntry(0);
        bool nestedVisible = false;
        for (const auto& item : editor.explorerItems)
            if (item.path.filename() == "nested.txt" && item.depth == 1) nestedVisible = true;
        require(nestedVisible, "clicking a folder should expand it inline");
        size_t explorerScrollBefore = editor.explorerScroll;
        editor.handleButtonPress({10, editor.menuBarHeight() + 60, 5, false, false});
        require(editor.explorerScroll > explorerScrollBefore, "mouse wheel should scroll the explorer list");
        editor.internalFileDialog = true;
        editor.openFile();
        editor.fileDialogTask.wait();
        editor.pollFileDialog();
        require(editor.mode == Editor::Mode::FileDialog && !editor.fileDialogEntries.empty(),
            "internal file dialog should show workspace entries");
        capture(editor, outputDirectory, "10-internal-dialog");
        editor.handleModalKey(EditorKey::Escape, "");

        click(editor, 30, 14);
        click(editor, 30, EditorTestAccess::menuBarHeight(editor) +
                   2 * EditorTestAccess::menuItemHeight(editor) + 8);
        require(editor.mode == Editor::Mode::FileDialog && editor.fileDialogSave,
            "Save As should open the save dialog");
        editor.handleModalKey(EditorKey::Escape, "");
        editor.fileDialogTask.wait();
        editor.pollFileDialog();

        click(editor, 30, 14);
        click(editor, 30, EditorTestAccess::menuBarHeight(editor) +
                   4 * EditorTestAccess::menuItemHeight(editor) + 8);
        require(editor.mode == Editor::Mode::Settings, "File menu should open Settings");
        int settingsWidth = editor.scaleUi(400), settingsHeight = editor.scaleUi(572);
        int settingsLeft = (editor.width - settingsWidth) / 2;
        int settingsTop = (editor.height - settingsHeight) / 2;
        int layoutRowTop = settingsTop + editor.scaleUi(48) + 13 * editor.scaleUi(36);
        click(editor, settingsLeft + settingsWidth - editor.scaleUi(40),
              layoutRowTop + editor.scaleUi(18));
        require(editor.threeColumnLayout, "Settings should select the Three columns layout");
        click(editor, settingsLeft + settingsWidth - editor.scaleUi(20), settingsTop + editor.scaleUi(16));
        require(editor.editorContentRight() < editor.width && editor.extraTerminalWidthPx() > 0,
            "three-column layout should reserve a distinct right terminal column");
        int extraSplit = editor.editorContentRight();
        int extraSplitY = editor.menuBarHeight() + editor.scaleUi(4);
        editor.handleButtonPress({extraSplit, extraSplitY, 1});
        movePointer(editor, extraSplit - editor.scaleUi(40), extraSplitY);
        editor.cancelPointerDrag();
        require(editor.editorContentRight() == extraSplit - editor.scaleUi(40),
            "the second terminal divider should resize from the top of its column");
        click(editor, editor.editorContentRight() + editor.scaleUi(20), extraSplitY);
        require(editor.extraTerminalFocused, "the second terminal should fill the space beside the editor tabs");
        click(editor, editor.editorContentRight() + editor.scaleUi(20), editor.editorContentTop() + editor.scaleUi(50));
        require(editor.extraTerminalFocused, "clicking the third column should focus its shell");
        int extraTerminalUiFontSize = editor.uiFontSize;
        int extraTerminalPrimarySize = editor.terminalFontSize;
        int extraTerminalSize = editor.extraTerminalSession.fontSize;
        editor.handleButtonPress({editor.editorContentRight() + editor.scaleUi(20),
                                  editor.editorContentTop() + editor.scaleUi(50), 4, true, false});
        require(editor.extraTerminalSession.fontSize > extraTerminalSize &&
            editor.terminalFontSize == extraTerminalPrimarySize && editor.uiFontSize == extraTerminalUiFontSize,
            "Ctrl+wheel over the third-column terminal should zoom only that console");
        editor.extraTerminalSession.fontSize = editor.terminalFontSize;
        require(editor.ensureTerminalFontCache(editor.terminalFontSize) &&
            editor.ensureTerminalFontCache(editor.extraTerminalSession.fontSize) &&
            editor.terminalAtlasForSize(editor.terminalFontSize) ==
                editor.terminalAtlasForSize(editor.extraTerminalSession.fontSize),
            "consoles at the same font size should reuse one glyph atlas");
    #ifndef _WIN32
        require(editor.extraTerminalSession.masterFd >= 0, "clicking the third column should keep its PTY live");
    #endif
            require(editor.mode == Editor::Mode::Normal, "closing Settings should restore normal input mode");
        EditorTestAccess::sendText(editor, "echo EXTRA_TERMINAL_PROBE\n");
        #ifdef _WIN32
        require(std::find(editor.extraTerminalSession.output.begin(), editor.extraTerminalSession.output.end(),
                  "EXTRA_TERMINAL_PROBE") != editor.extraTerminalSession.output.end(),
            "the third-column terminal should execute commands independently");
        #else
        require(EditorTestAccess::waitForExtraTerminalText(editor, "EXTRA_TERMINAL_PROBE"),
            "the third-column shell should run commands independently");
        require(std::none_of(editor.terminalOutput.begin(), editor.terminalOutput.end(),
                             [](const std::string& line) { return line.find("EXTRA_TERMINAL_PROBE") != std::string::npos; }),
            "the second shell output should not leak into the primary terminal");
        EditorTestAccess::sendText(editor, "printf '\\033[?1049h\\033[2J\\033[3;5H\\033[32mSECOND_TUI\\033[0m'\n");
        require(EditorTestAccess::waitForExtraTerminalScreenMode(editor, true),
            "the second terminal should use the primary ANSI alternate-screen parser");
        require(editor.extraTerminalSession.screen[2].find(U"SECOND_TUI") != std::u32string::npos &&
            editor.extraTerminalSession.screenColors[2][4] == 2,
            "the second terminal should preserve cursor-positioned ANSI color output");
        EditorTestAccess::sendText(editor, "printf '\\033[?1049l'\n");
        require(EditorTestAccess::waitForExtraTerminalScreenMode(editor, false),
            "the second terminal should exit alternate-screen mode through the shared parser");
        #endif
        capture(editor, outputDirectory, "11-three-column-layout");
    #ifdef _WIN32
        _putenv_s("APPDATA", hadConfig ? savedConfig.c_str() : "");
    #else
        if (hadConfig) setenv("XDG_CONFIG_HOME", savedConfig.c_str(), 1);
        else unsetenv("XDG_CONFIG_HOME");
    #endif
        return 0;
    }

    static void render(Editor& editor) {
        editor.lastFrameMs = 0.0;
        editor.partialRedrawLine = -1;
        editor.partialRedrawCaret = false;
        editor.partialRedrawPanel = Editor::PanelRedraw::NoPanel;
        editor.dirty = true;
        require(editor.renderIfDirty(), "software frame should render");
    }

    static void writeFrame(const Editor& editor, const std::filesystem::path& path) {
        std::ofstream output(path, std::ios::binary);
        require(bool(output), "screenshot file should open");
        output << "P6\n" << editor.width << ' ' << editor.height << "\n255\n";
        for (int y = 0; y < editor.height; ++y) {
            for (int x = 0; x < editor.width; ++x) {
                unsigned int pixel = editor.softwarePixels[size_t(y) * editor.width + x];
                const char channels[] = {char((pixel >> 16) & 0xffu), char((pixel >> 8) & 0xffu), char(pixel & 0xffu)};
                output.write(channels, sizeof(channels));
            }
        }
        require(bool(output), "screenshot pixels should write");
    }
};

static void capture(Editor& editor, const std::filesystem::path& outputDirectory, const char* name) {
    EditorTestAccess::render(editor);
    EditorTestAccess::writeFrame(editor, outputDirectory / (std::string(name) + ".ppm"));
}

int main(int argc, char** argv) {
    require(argc == 3, "usage: editor_ui_replay <input-file> <output-directory>");
    std::filesystem::path outputDirectory = std::filesystem::u8path(argv[2]);
    std::filesystem::create_directories(outputDirectory);
#ifndef _WIN32
    if (const char* command = std::getenv("CITETEXT_TERMINAL_SMOKE_COMMAND")) {
        EditorTestAccess::smokeTerminal(argv[1], outputDirectory, command);
        std::cout << "Terminal CLI smoke capture passed.\n";
        return 0;
    }
#endif
    EditorTestAccess::replay(argv[1], outputDirectory);

    std::cout << "UI replay passed: workspace tree, pane resizing, tabs, gutter sizing, terminal input, and scrolling.\n";
    return 0;
}