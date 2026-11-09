#include "editor.h"

#include <X11/keysym.h>
#include <fcntl.h>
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
        close(slave);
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
        editor.handleButtonPress({10, 30 + 3 * 32 + 1, 1, false, false});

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
    require(editorKeyFromNative(XK_Left) == EditorKey::Left, "X11 Left key should map to EditorKey::Left");
    require(editorKeyFromNative(XK_KP_Enter) == EditorKey::Enter, "X11 keypad Enter should map to EditorKey::Enter");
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
    if (hadConfigHome) setenv("XDG_CONFIG_HOME", savedConfigHome.c_str(), 1);
    else unsetenv("XDG_CONFIG_HOME");
    std::filesystem::remove_all(tempRoot);

    std::cout << "Dummy input events match across X11 software and configured renderer modes.\n";
    return 0;
}