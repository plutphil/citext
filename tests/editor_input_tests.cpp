#include "editor.h"

#include <X11/keysym.h>
#include <fcntl.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <termios.h>
#include <unistd.h>

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

static void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

struct EditorTestAccess {
    static void verifyCommandPalette() {
        Editor editor(nullptr, true, false);
        auto sendKey = [&](EditorKey key) {
            EditorKeyEvent event{};
            event.key = key;
            return editor.handleKey(event);
        };
        editor.lines = {"unsaved work"};
        const auto originalLines = editor.lines;
        editor.menuOpen = 1;
        editor.draggingSelection = true;
        require(sendKey(EditorKey::F3), "F3 should be handled");
        require(editor.mode == Editor::Mode::CommandPalette && editor.menuOpen == -1 && !editor.draggingSelection,
            "F3 should open the command list and cancel menus and drags");
        sendKey(EditorKey::Up);
        require(editor.commandSelected == editor.matchingCommands().size() - 1 && editor.commandScroll > 0,
            "Up should wrap to the last command and scroll it into view");
        sendKey(EditorKey::Down);
        require(editor.commandSelected == 0 && editor.commandScroll == 0,
            "Down should wrap to the first command and scroll to the top");
        editor.handleKey({EditorKey::Unknown, false, false, false, "not a command"});
        require(editor.matchingCommands().empty(), "unmatched queries should produce an empty list");
        sendKey(EditorKey::Enter);
        require(editor.mode == Editor::Mode::CommandPalette && editor.running,
            "Enter with no results must not execute a command");
        sendKey(EditorKey::Backspace);
        require(editor.commandQuery == "not a comman", "Backspace should edit the filter");
        sendKey(EditorKey::Escape);
        require(editor.mode == Editor::Mode::Normal && editor.lines == originalLines,
            "Escape should close the palette without editing the document");

        for (int focus = 0; focus < 3; ++focus) {
            editor.terminalFocused = focus == 1;
            editor.extraTerminalFocused = focus == 2;
            editor.terminalInput = "pending terminal input";
            editor.handleKey({static_cast<EditorKey>('P'), true, true, false, ""});
            require(editor.mode == Editor::Mode::CommandPalette && editor.commandQuery.empty(),
                "Ctrl+Shift+P should open a fresh command list from either terminal or the editor");
            editor.handleKey({EditorKey::Unknown, false, false, false, "LINE NUM"});
            require(editor.matchingCommands().size() == 1, "filtering should be case-insensitive");
            bool previous = editor.lineNumbers;
            sendKey(EditorKey::Enter);
            require(editor.mode == Editor::Mode::Normal && editor.lineNumbers != previous,
                "Enter should execute the selected command");
            require(editor.lines == originalLines && editor.terminalInput == "pending terminal input",
                "palette keys should not leak into the document or terminal");
            sendKey(EditorKey::F3);
            require(editor.mode == Editor::Mode::CommandPalette, "F3 should also work from either terminal");
            sendKey(EditorKey::Escape);
        }

        editor.uiZoomPercent = 150;
        sendKey(EditorKey::F3);
        auto layout = editor.commandPaletteLayout();
        editor.handleButtonPress({layout.left + editor.scaleUi(20),
                                 layout.top + editor.scaleUi(80) + 1, 5});
        require(editor.commandScroll == 1, "wheel scrolling should reveal more commands");
        editor.handleKey({EditorKey::Unknown, false, false, false, "restart"});
        require(editor.commandScroll == 0 && editor.matchingCommands().size() == 1,
            "filtering should reset the scrolled list");
        editor.softwarePixelStorage.assign(size_t(editor.width) * editor.height, 0u);
        editor.softwarePixels = editor.softwarePixelStorage.data();
        editor.drawModal();
        editor.handleButtonPress({layout.left + editor.scaleUi(20),
                                 layout.top + editor.scaleUi(80) + 1, 1});
        require(editor.mode == Editor::Mode::RestartConfirm && !editor.restartRequested() && editor.running,
            "clicking Restart should require confirmation before exiting");
        editor.drawModal();
        sendKey(EditorKey::Escape);
        require(editor.mode == Editor::Mode::Normal && !editor.restartRequested() && editor.running,
            "Escape should cancel restart");
        sendKey(EditorKey::F3);
        editor.handleKey({EditorKey::Unknown, false, false, false, "restart"});
        sendKey(EditorKey::Enter);
        sendKey(EditorKey::Enter);
        require(editor.restartRequested() && !editor.running && editor.lines == originalLines,
            "confirming restart should request orderly shutdown without saving or modifying the buffer");
    }

    static void verifyTerminalPty() {
        Editor editor(nullptr, true, false);
        editor.uiGlyphs['W'].advance = 8;
        const int master = posix_openpt(O_RDWR | O_NOCTTY | O_NONBLOCK | O_CLOEXEC);
        require(master >= 0 && grantpt(master) == 0 && unlockpt(master) == 0, "test PTY should open");
        const int slave = open(ptsname(master), O_RDWR | O_NOCTTY | O_NONBLOCK | O_CLOEXEC);
        require(slave >= 0, "test PTY slave should open");
        termios attributes{};
        require(tcgetattr(slave, &attributes) == 0, "PTY attributes should be readable");
        cfmakeraw(&attributes);
        require(tcsetattr(slave, TCSANOW, &attributes) == 0, "test PTY should use raw mode");
        editor.terminalMasterFd = master;
        editor.resizeTerminal();
        winsize size{};
        require(ioctl(slave, TIOCGWINSZ, &size) == 0 && size.ws_col == editor.terminalColumns() &&
            size.ws_row == editor.terminalVisibleRows(), "kernel PTY size should match displayed character dimensions");
        editor.terminalFocused = true;
        EditorKeyEvent enterEvent{};
        enterEvent.key = EditorKey::Enter;
        require(editor.handleKey(enterEvent), "terminal Enter should be handled");
        std::string enterInput;
        const auto enterDeadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
        while (std::chrono::steady_clock::now() < enterDeadline && enterInput.empty()) {
            char buffer[16];
            const ssize_t count = read(slave, buffer, sizeof(buffer));
            if (count > 0) enterInput.append(buffer, size_t(count));
        }
        require(enterInput == "\r", "Enter should send one carriage return to raw-mode PTY applications");
        const std::string output = "\033[?1049h\033[2;3Hhello\033[6n\033]11;?\033\\\033(BA\033Pignored\033\\B";
        require(write(slave, output.data(), output.size()) == ssize_t(output.size()), "PTY output should be written");
        std::string replies;
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
        while (std::chrono::steady_clock::now() < deadline) {
            editor.pollTerminalOutput();
            char buffer[256];
            const ssize_t count = read(slave, buffer, sizeof(buffer));
            if (count > 0) replies.append(buffer, size_t(count));
            if (replies.find("\033[2;8R") != std::string::npos &&
                replies.find("\033]11;rgb:") != std::string::npos && editor.terminalScreen[1].substr(2, 7) == U"helloAB") break;
        }
        require(replies.find("\033[2;8R") != std::string::npos, "cursor query should round-trip through the PTY");
        require(replies.find("\033]11;rgb:") != std::string::npos, "theme query should round-trip through the PTY");
        require(editor.terminalScreen[1].substr(2, 7) == U"helloAB", "charset and DCS controls should not leak into output");
        require(write(slave, "\xe2", 1) == 1, "UTF-8 prefix should reach the PTY");
        editor.pollTerminalOutput();
        const std::string utf8Suffix = "\x94\x80\xc3\xa9Z";
        require(write(slave, utf8Suffix.data(), utf8Suffix.size()) == ssize_t(utf8Suffix.size()),
            "UTF-8 continuation should reach the PTY");
        const auto unicodeDeadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
        while (std::chrono::steady_clock::now() < unicodeDeadline && editor.terminalCursorColumn != 12)
            editor.pollTerminalOutput();
        require(editor.terminalScreen[1].substr(9, 3) == U"\u2500\u00e9Z" && editor.terminalCursorColumn == 12,
            "fragmented UTF-8 should decode into one terminal cell per codepoint");
        verifyTerminalMouse(editor, slave);
        close(slave);
    }

    static void verifyTerminalMouse(Editor& editor, int slave) {
        using Action = Editor::TerminalPointerAction;
        auto expectInput = [&](const std::string& expected) {
            std::string received;
            pollfd descriptor{slave, POLLIN, 0};
            const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
            while (std::chrono::steady_clock::now() < deadline &&
                poll(&descriptor, 1, expected.empty() ? 20 : 100) > 0) {
                char buffer[256];
                const ssize_t count = read(slave, buffer, sizeof(buffer));
                if (count > 0) received.append(buffer, size_t(count));
                if (received.size() >= expected.size()) break;
            }
            require(received == expected, "mouse reports should match the negotiated protocol on the PTY");
        };
        auto control = [&](const std::string& sequence, char command) {
            editor.terminalEscapeSequence = sequence;
            editor.executeTerminalControl(command);
        };
        const int cellWidth = editor.uiGlyphs['W'].advance;
        const int rowHeight = editor.uiLineHeight + editor.scaleUi(3);
        const int left = editor.editorContentLeft() + editor.scaleUi(12);
        const int top = editor.terminalOutputTop();
        EditorPointerEvent click{left + 2 * cellWidth + 1, top + rowHeight + 1, 1};
        editor.handleButtonPress(click);
        require(editor.draggingTerminalSelection, "ordinary clicks should still start terminal selection");
        editor.cancelPointerDrag();
        expectInput("");

        const std::string enable = "\033[?1000;1006h";
        require(write(slave, enable.data(), enable.size()) == ssize_t(enable.size()), "mouse modes should reach the PTY");
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
        while (std::chrono::steady_clock::now() < deadline && !editor.terminalMouseSgr)
            editor.pollTerminalOutput();
        require(editor.terminalMouseMode == 1000 && editor.terminalMouseSgr,
            "PTY output should negotiate mouse tracking and SGR encoding");
        editor.terminalFocused = false;
        editor.handleButtonPress(click);
        require(editor.terminalFocused && !editor.draggingTerminalSelection,
            "TUI clicks should focus the terminal without selecting text");
        expectInput("\033[<0;3;2M");
        require(editor.handleTerminalPointer(click, Action::Release), "SGR releases should be handled");
        expectInput("\033[<0;3;2m");

        click.button = 3;
        click.control = click.alt = true;
        editor.handleButtonPress(click);
        expectInput("\033[<26;3;2M");
        editor.handleTerminalPointer(click, Action::Release);
        expectInput("\033[<26;3;2m");
        click.control = click.alt = false;
        click.button = 2;
        editor.handleButtonPress(click);
        expectInput("\033[<1;3;2M");
        editor.handleTerminalPointer(click, Action::Release);
        expectInput("\033[<1;3;2m");

        click.button = 4;
        editor.handleButtonPress(click);
        expectInput("\033[<64;3;2M");
        click.button = 5;
        editor.handleButtonPress(click);
        expectInput("\033[<65;3;2M");
        require(!editor.handleTerminalPointer(click, Action::Release), "wheel releases should not be reported");
        expectInput("");
        click.button = 1;
        click.shift = true;
        editor.handleButtonPress(click);
        require(editor.draggingTerminalSelection, "Shift should bypass application mouse reporting");
        expectInput("");
        editor.cancelPointerDrag();
        click.shift = false;
        require(!editor.handleTerminalPointer({left, top - 1, 1}, Action::Press),
            "terminal headers should not be reported as TUI cells");
        require(!editor.handleTerminalPointer({left - 1, top, 1}, Action::Press),
            "terminal padding should not be reported as TUI cells");
        editor.handlePointerMove(click.x + cellWidth, click.y);
        expectInput("");

        control("?1002", 'h');
        editor.handleButtonPress(click);
        expectInput("\033[<0;3;2M");
        editor.handlePointerMove(click.x + cellWidth, click.y);
        expectInput("\033[<32;4;2M");
        editor.handlePointerMove(click.x + cellWidth + 1, click.y);
        expectInput("");
        require(editor.handleTerminalPointer({-10, -10, 1}, Action::Release),
            "releases outside the terminal should end captured clicks");
        expectInput("\033[<0;1;1m");
        require(editor.terminalMouseButton == 0, "release should clear the captured mouse button");
        control("?1003", 'h');
        editor.handlePointerMove(click.x, click.y);
        expectInput("\033[<35;3;2M");

        control("?1003;1006", 'l');
        control("?1000", 'h');
        editor.handleButtonPress(click);
        expectInput("\033[M" + std::string{char(32), char(35), char(34)});
        editor.handleTerminalPointer(click, Action::Release);
        expectInput("\033[M" + std::string{char(35), char(35), char(34)});
        control("?9", 'h');
        editor.handleButtonPress(click);
        expectInput("\033[M" + std::string{char(32), char(35), char(34)});
        editor.handleTerminalPointer(click, Action::Release);
        expectInput("");
        control("?9", 'l');
        editor.handleButtonPress(click);
        require(editor.draggingTerminalSelection, "disabling mouse tracking should restore ordinary selection");
        editor.cancelPointerDrag();
        expectInput("");

        editor.threeColumnLayout = true;
        editor.withExtraTerminalSession([&] { control("?1000;1006", 'h'); });
        require(editor.terminalMouseMode == 0 && editor.extraTerminalSession.mouseMode == 1000 &&
            editor.extraTerminalSession.mouseSgr, "mouse negotiation should remain isolated between terminal sessions");
        std::swap(editor.terminalMasterFd, editor.extraTerminalSession.masterFd);
        const int extraLeft = editor.editorContentRight() + editor.scaleUi(12);
        const int extraTop = editor.menuBarHeight() + editor.scaleUi(32);
        EditorPointerEvent extraClick{extraLeft + cellWidth + 1, extraTop + rowHeight + 1, 1};
        editor.handleButtonPress(extraClick);
        require(editor.extraTerminalFocused && !editor.terminalFocused,
            "clicking the extra TUI should focus only its terminal");
        expectInput("\033[<0;2;2M");
        editor.handleTerminalPointer(extraClick, Action::Release);
        expectInput("\033[<0;2;2m");
        editor.withExtraTerminalSession([&] { editor.stopTerminalShell(); });
        require(editor.extraTerminalSession.mouseMode == 0 && !editor.extraTerminalSession.mouseSgr,
            "closing a terminal should reset its mouse negotiation");
    }

    struct State {
        std::vector<std::string> lines;
        size_t cursorLine;
        size_t cursorColumn;
        int menuOpen;
        int mode;
        bool pointerOverEditorArea;
        RendererBackend backend;
    };

    static State replayDummyEvents(bool softwareBackend) {
        Editor editor(nullptr, softwareBackend, false);

        EditorKeyEvent textEvent;
        textEvent.text = "alpha";
        require(editor.handleKey(textEvent), "text input should keep the editor open");

        EditorKeyEvent enterEvent;
        enterEvent.key = EditorKey::Enter;
        require(editor.handleKey(enterEvent), "Enter should keep the editor open");

        textEvent.text = "beta";
        require(editor.handleKey(textEvent), "second text input should keep the editor open");

        EditorKeyEvent selectLastCharacter;
        selectLastCharacter.key = EditorKey::Left;
        selectLastCharacter.shift = true;
        require(editor.handleKey(selectLastCharacter), "selection movement should keep the editor open");

        textEvent.text = "X";
        require(editor.handleKey(textEvent), "replacing selected text should keep the editor open");

        EditorKeyEvent homeEvent;
        homeEvent.key = EditorKey::Home;
        require(editor.handleKey(homeEvent), "Home should keep the editor open");

        EditorKeyEvent deleteEvent;
        deleteEvent.key = EditorKey::Delete;
        require(editor.handleKey(deleteEvent), "Delete should keep the editor open");

        editor.handlePointerMove(300, 100);
        editor.handleButtonPress({10, 10, 1, false, false});
        editor.handleButtonPress({10, 30 + 4 * 32 + 1, 1, false, false});

        return {editor.lines, editor.cursorLine, editor.cursorColumn, editor.menuOpen,
                static_cast<int>(editor.mode), editor.pointerOverEditorArea, editor.rendererBackend()};
    }

    static void verifyTerminalRedraw() {
        Editor editor(nullptr, true, false);
        editor.uiGlyphs['W'].advance = 8;
        for (unsigned char character : std::string("first\r\nsecond"))
            editor.writeTerminalCharacter(character);
        editor.terminalEscapeSequence = "1";
        editor.executeTerminalControl('A');
        require(editor.terminalScreenMode, "inline TUI cursor movement should activate the screen buffer");
        editor.terminalEscapeSequence.clear();
        editor.executeTerminalControl('G');
        editor.writeTerminalCharacter('X');
        require(editor.terminalScreen[editor.terminalCursorRow].substr(0, 5) == U"Xirst",
            "cursor-up redraw should overwrite the previous line without losing existing output");
        editor.terminalEscapeSequence = "6";
        editor.executeTerminalControl('n');
        require(editor.terminalPendingInput == "\033[1;2R", "cursor position query should receive a reply");
        editor.terminalPendingInput.clear();
        editor.terminalEscapeSequence = "5";
        editor.executeTerminalControl('n');
        require(editor.terminalPendingInput == "\033[0n", "terminal status query should receive a reply");
        editor.terminalEscapeSequence = "2";
        editor.executeTerminalControl('X');
        require(editor.terminalScreen[0].substr(0, 5) == U"X  st", "erase characters should start at the cursor");
        editor.terminalEscapeSequence = "1;" + std::to_string(editor.terminalScreenColumns);
        editor.executeTerminalControl('H');
        editor.writeTerminalCharacter('Z');
        require(editor.terminalCursorRow == 0 && editor.terminalWrapPending,
            "writing the last column should defer wrapping until the next printable character");
        editor.writeTerminalCharacter('\r');
        editor.writeTerminalCharacter('Y');
        require(editor.terminalCursorRow == 0 && editor.terminalScreen[0][0] == 'Y',
            "carriage return should cancel pending wrap");
        editor.terminalEscapeSequence = "1;3";
        editor.executeTerminalControl('H');
        editor.terminalEscapeSequence = "1";
        editor.executeTerminalControl('J');
        require(editor.terminalScreen[0][0] == U' ' && editor.terminalScreen[0][3] == U's',
            "erase-to-cursor should retain characters after the cursor");
        Editor unicodeEditor(nullptr, true, false);
        unicodeEditor.uiGlyphs['W'].advance = 8;
        for (unsigned char character : std::string("\xc3\xa9\r\nnext"))
            unicodeEditor.writeTerminalCharacter(character);
        unicodeEditor.terminalEscapeSequence = "1";
        unicodeEditor.executeTerminalControl('A');
        require(unicodeEditor.terminalScreen[0][0] == U'\u00e9' && unicodeEditor.terminalScreen[0][1] == U' ',
            "importing shell output should decode UTF-8 rather than copy individual bytes");
    }

    static void verifyTerminalPeriodInput() {
        Editor editor(nullptr, true, false);
        editor.terminalFocused = true;
        EditorKeyEvent periodEvent{};
        periodEvent.key = editorKeyFromNative(XK_period);
        periodEvent.text = ".";
        require(editor.handleKey(periodEvent), "terminal period input should be handled");
        require(editor.terminalInput == ".", "period should reach the terminal input buffer");
    }

    static void verifyExtraTerminalLayout() {
        Editor editor(nullptr, true, false);
        editor.width = 1200;
        editor.height = 800;
        editor.uiGlyphs['W'].advance = 8;
        editor.threeColumnLayout = true;
        const int master = posix_openpt(O_RDWR | O_NOCTTY | O_NONBLOCK | O_CLOEXEC);
        require(master >= 0 && grantpt(master) == 0 && unlockpt(master) == 0, "extra terminal PTY should open");
        const int slave = open(ptsname(master), O_RDWR | O_NOCTTY | O_NONBLOCK | O_CLOEXEC);
        require(slave >= 0, "extra terminal PTY slave should open");
        editor.extraTerminalSession.masterFd = master;
        auto verifySize = [&] {
            winsize size{};
            require(ioctl(slave, TIOCGWINSZ, &size) == 0 && size.ws_col == editor.extraTerminalColumns() &&
                size.ws_row == editor.extraTerminalVisibleRows(),
                "resizing the right divider should update the extra terminal PTY dimensions");
        };
        editor.resizeTerminal();
        verifySize();
        editor.withExtraTerminalSession([&] {
            require(editor.terminalOutputTop() == editor.menuBarHeight() + editor.scaleUi(32),
                "the second terminal should start below the menu, without a blank tab-bar gap");
            require(editor.terminalVisibleRows() == editor.extraTerminalVisibleRows(),
                "the second terminal should use its full column height");
        });
        const int split = editor.editorContentRight();
        const int top = editor.menuBarHeight() + editor.scaleUi(4);
        editor.handleButtonPress({split + editor.scaleUi(20), top, 1});
        require(editor.extraTerminalFocused, "clicking the former gap should focus the second terminal");
        editor.cancelPointerDrag();
        require(editor.pointerCursorAt(split, top) == Editor::PointerCursor::ResizeHorizontal,
            "the right divider should show a horizontal resize cursor above the editor tabs");
        const int oldWidth = editor.extraTerminalWidthPx();
        const int oldColumns = editor.terminalColumns();
        const int oldHeight = editor.terminalHeightPx();
        editor.handleButtonPress({split, top, 1});
        require(editor.draggingExtraTerminalSplitter && !editor.draggingTerminalSelection,
            "the right divider should start a splitter drag instead of text selection");
        editor.handlePointerMove(split - 80, top);
        require(editor.extraTerminalWidthPx() == oldWidth + 80 && editor.terminalColumns() < oldColumns,
            "dragging the right divider left should widen the second terminal and shrink the editor column");
        require(editor.terminalHeightPx() == oldHeight, "resizing the second terminal should preserve bottom pane height");
        verifySize();
        editor.handlePointerMove(editor.width + 100, top);
        require(editor.extraTerminalWidthPx() == editor.scaleUi(220),
            "dragging beyond the right edge should preserve the terminal minimum width");
        verifySize();
        editor.handlePointerMove(-100, top);
        require(editor.editorContentRight() - editor.editorContentLeft() >= editor.scaleUi(220),
            "dragging beyond the left edge should preserve the editor minimum width");
        verifySize();
        editor.cancelPointerDrag();
        require(!editor.draggingExtraTerminalSplitter, "releasing a drag should stop resizing the second terminal");
        const int releasedWidth = editor.extraTerminalWidthPx();
        editor.handlePointerMove(split, top);
        require(editor.extraTerminalWidthPx() == releasedWidth, "pointer movement after release should not resize the pane");
        editor.uiZoomPercent = 150;
        editor.handleButtonPress({editor.editorContentRight(), editor.menuBarHeight() + 10, 1});
        editor.handlePointerMove(editor.width - editor.scaleUi(260), editor.menuBarHeight() + 10);
        require(editor.extraTerminalWidthPx() == editor.scaleUi(260), "splitter drags should respect UI zoom");
        verifySize();
        editor.cancelPointerDrag();
        editor.threeColumnLayout = false;
        require(editor.extraTerminalWidthPx() == 0 && editor.editorContentRight() == editor.width,
            "the normal layout should not reserve space for the second terminal");
        close(slave);
    }

            static void verifyPointerCursors() {
            Editor editor(nullptr, true, false);
            require(editor.pointerCursorAt(300, 100) == Editor::PointerCursor::Text,
                "editor text should use the text cursor");
            require(editor.pointerCursorAt(20, 10) == Editor::PointerCursor::Hand,
                "menu items should use the hand cursor");
            require(editor.pointerCursorAt(300, 40) == Editor::PointerCursor::Hand,
                "document tabs should use the hand cursor");
            require(editor.pointerCursorAt(editor.editorContentLeft(), 100) == Editor::PointerCursor::ResizeHorizontal,
                "explorer splitter should use the horizontal resize cursor");
            require(editor.pointerCursorAt(300, editor.editorContentBottom()) == Editor::PointerCursor::ResizeVertical,
                "terminal splitter should use the vertical resize cursor");
            editor.mode = Editor::Mode::Open;
            require(editor.pointerCursorAt(500, editor.menuBarHeight() + editor.scaleUi(40) + editor.scaleUi(48)) ==
                    Editor::PointerCursor::Text,
                "open-file prompt should use the text cursor");
            editor.mode = Editor::Mode::Settings;
            require(editor.pointerCursorAt(300, (editor.height - editor.scaleUi(Editor::kPanelHeight)) / 2 +
                              editor.scaleUi(60)) == Editor::PointerCursor::Hand,
                "settings rows should use the hand cursor");
            }

            static void roundTripPreferences(const std::filesystem::path& document) {
            {
                Editor editor(document.string().c_str(), true, false);
                    require(editor.setWorkspaceFolder(document.parent_path().string()),
                        "workspace folder should be accepted before saving preferences");
                editor.adjustSetting(1, 1);
                editor.adjustSetting(12, 1);
                editor.recentLocations.push_back(document.parent_path().string());
                editor.savePreferences();
        #if EDITOR_ENABLE_OPENGL
                editor.adjustSetting(11, 1);
        #endif
            }
            Editor restored(nullptr, false, false, false, true);
            require(restored.filePath == document.string(), "startup should restore the last opened document");
            require(restored.workspaceRoot == document.parent_path(), "startup should restore the selected workspace folder");
            require(restored.tabWidth == 5, "settings should survive an editor restart");
            require(restored.internalFileDialog, "file dialog preference should survive an editor restart");
            require(restored.recentLocations.size() == 1 && restored.recentLocations[0] == document.parent_path().string(),
                "recent locations should survive an editor restart");
        #if EDITOR_ENABLE_OPENGL
            require(restored.rendererBackend() == RendererBackend::OpenGL,
                "the configured renderer should be selected at startup");
        #else
            require(restored.rendererBackend() == RendererBackend::Software,
                "renderer selection should fall back to software without OpenGL support");
        #endif
            }

    static void verifyFileDialog(const std::filesystem::path& directory, const std::filesystem::path& document) {
        Editor editor(nullptr, true, false);
        editor.internalFileDialog = true;
        editor.workspaceRoot = directory;
        editor.openFile();
        require(editor.mode == Editor::Mode::FileDialog, "open file should use internal dialog when configured");
        require(editor.fileDialogTask.valid(), "directory listing should run in the background");
        editor.fileDialogTask.wait();
        editor.pollFileDialog();
        require(editor.fileDialogError.empty(), "directory listing should succeed");
        require(!editor.fileDialogPlaces.empty(), "dialog should provide known locations");
        bool configuredDocuments = false;
        for (const auto& place : editor.fileDialogPlaces)
            if (place.first == "Documents" && place.second == directory / "custom documents") configuredDocuments = true;
        require(configuredDocuments, "dialog should use the configured XDG documents directory");
        size_t selected = editor.fileDialogEntries.size();
        for (size_t index = 0; index < editor.fileDialogEntries.size(); ++index)
            if (editor.fileDialogEntries[index].path == document) selected = index;
        require(selected < editor.fileDialogEntries.size(), "dialog should list files");
        editor.activateFileDialogEntry(selected);
        require(editor.fileDialogTask.valid(), "file reading should run in the background");
        editor.fileDialogTask.wait();
        editor.pollFileDialog();
        require(editor.mode == Editor::Mode::Normal && editor.lines[0] == "remember me",
            "selecting a file should open its contents");
        require(!editor.recentLocations.empty() && editor.recentLocations[0] == directory.string(),
            "opening a file should remember its directory");

        editor.openFolder();
        editor.fileDialogTask.wait();
        editor.pollFileDialog();
        editor.acceptFileDialog();
        require(editor.fileDialogTask.valid(), "folder selection should run in the background");
        editor.fileDialogTask.wait();
        editor.pollFileDialog();
        require(editor.mode == Editor::Mode::Normal && editor.workspaceRoot == directory,
            "selecting a folder should update the workspace");

        editor.openFile();
        editor.handleModalKey(EditorKey::Escape, "");
        editor.fileDialogTask.wait();
        editor.pollFileDialog();
        require(editor.mode == Editor::Mode::Normal, "cancelled background work should not reopen the dialog");

        editor.openFolder();
        editor.navigateFileDialog(directory / "missing directory");
        editor.fileDialogTask.wait();
        editor.pollFileDialog();
        if (editor.fileDialogTask.valid()) {
            editor.fileDialogTask.wait();
            editor.pollFileDialog();
        }
        require(!editor.fileDialogError.empty(), "unreadable directories should report an error");
        editor.acceptFileDialog();
        require(editor.mode == Editor::Mode::FileDialog && !editor.fileDialogTask.valid(),
            "failed navigation should not select the previous directory");
    }
};

static bool sameState(const EditorTestAccess::State& left, const EditorTestAccess::State& right) {
    return left.lines == right.lines && left.cursorLine == right.cursorLine &&
           left.cursorColumn == right.cursorColumn && left.menuOpen == right.menuOpen &&
           left.mode == right.mode && left.pointerOverEditorArea == right.pointerOverEditorArea;
}

int main() {
    EditorTestAccess::verifyTerminalPty();
    EditorTestAccess::verifyTerminalRedraw();
    EditorTestAccess::verifyPointerCursors();
    EditorTestAccess::verifyTerminalPeriodInput();
    EditorTestAccess::verifyExtraTerminalLayout();
    require(editorKeyFromNative(XK_Left) == EditorKey::Left, "X11 Left key should map to EditorKey::Left");
    require(editorKeyFromNative(XK_KP_Enter) == EditorKey::Enter, "X11 keypad Enter should map to EditorKey::Enter");
    require(editorKeyFromNative(XK_F3) == EditorKey::F3, "X11 F3 should map to the command-list shortcut");
    require(editorKeyFromNative(XK_a) == static_cast<EditorKey>('A'), "X11 lowercase key should map to uppercase editor key");

    const auto x11SoftwareState = EditorTestAccess::replayDummyEvents(true);
    const auto otherRendererState = EditorTestAccess::replayDummyEvents(false);

    require(x11SoftwareState.lines.size() == 2, "editing should leave two lines");
    require(x11SoftwareState.lines[0] == "alpha", "first line should remain unchanged");
    require(x11SoftwareState.lines[1] == "etX", "selection replacement and Delete should update the second line");
    require(x11SoftwareState.cursorLine == 1, "cursor should remain on the second line");
    require(x11SoftwareState.cursorColumn == 0, "Home should move the cursor to column zero");
    require(x11SoftwareState.menuOpen == -1, "opening Settings should close the menu");
    require(x11SoftwareState.mode == 2, "clicking the Settings item should open settings mode");
    require(x11SoftwareState.pointerOverEditorArea, "pointer movement should enter the editor area");
    require(x11SoftwareState.backend == RendererBackend::Software, "X11 reference instance should use software rendering");
    require(sameState(x11SoftwareState, otherRendererState), "input behavior should match across renderer modes");
#if EDITOR_ENABLE_OPENGL
    require(otherRendererState.backend == RendererBackend::OpenGL, "comparison instance should select OpenGL when enabled");
#else
    require(otherRendererState.backend == RendererBackend::Software, "comparison instance should fall back to software when OpenGL is disabled");
#endif

    const auto tempRoot = std::filesystem::temp_directory_path() /
        ("citetext-preferences-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::filesystem::create_directories(tempRoot);
    const char* previousConfigHome = std::getenv("XDG_CONFIG_HOME");
    const bool hadConfigHome = previousConfigHome != nullptr;
    const std::string savedConfigHome = hadConfigHome ? previousConfigHome : "";
    setenv("XDG_CONFIG_HOME", tempRoot.string().c_str(), 1);
    const auto document = tempRoot / "remembered file.txt";
    {
        std::ofstream output(document);
        output << "remember me\n";
    }
    {
        std::ofstream output(tempRoot / "user-dirs.dirs");
        output << "XDG_DOCUMENTS_DIR=" << std::quoted((tempRoot / "custom documents").string()) << '\n';
    }
    EditorTestAccess::roundTripPreferences(document);
    EditorTestAccess::verifyFileDialog(tempRoot, document);
    EditorTestAccess::verifyCommandPalette();
    if (hadConfigHome) setenv("XDG_CONFIG_HOME", savedConfigHome.c_str(), 1);
    else unsetenv("XDG_CONFIG_HOME");
    std::filesystem::remove_all(tempRoot);

    std::cout << "Dummy input events match across X11 software and configured renderer modes.\n";
    return 0;
}