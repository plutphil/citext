#include "editor.h"

#include <filesystem>
#include <fstream>
#include <cstdlib>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

static void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

static void capture(Editor& editor, const std::filesystem::path& outputDirectory, const char* name);

struct EditorTestAccess {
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
        Editor editor(inputPath, true, false);
        require(editor.initializeWindow(), "test editor window should initialize");
        stopCaretBlink(editor);
        editor.lineNumbers = false;
        editor.lines.emplace_back(240, 'W');
        require(editor.explorerVisible && editor.terminalVisible, "explorer and terminal should be visible initially");
        require(horizontalScroll(editor) == 0, "horizontal scroll should start at zero");
        capture(editor, outputDirectory, "00-initial");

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
        require(!editor.explorerVisible, "View menu should hide the file explorer");
        capture(editor, outputDirectory, "04-explorer-hidden");
        click(editor, 82, 14);
        click(editor, 82, menuBarHeight(editor) + 8 * menuItemHeight(editor) + 8);
        require(!editor.terminalVisible, "View menu should hide the terminal");
        capture(editor, outputDirectory, "05-terminal-hidden");
        click(editor, 82, 14);
        click(editor, 82, menuBarHeight(editor) + 7 * menuItemHeight(editor) + 8);
        click(editor, 82, 14);
        click(editor, 82, menuBarHeight(editor) + 8 * menuItemHeight(editor) + 8);
        require(editor.explorerVisible && editor.terminalVisible, "View menu should restore both panes");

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
        bool terminalOutputFound = false;
        for (const std::string& line : editor.terminalOutput)
            if (line.find("terminal-test") != std::string::npos) terminalOutputFound = true;
        require(terminalOutputFound, "terminal should execute a command and capture its output");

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
    EditorTestAccess::replay(argv[1], outputDirectory);

    std::cout << "UI replay passed: workspace tree, pane resizing, tabs, gutter sizing, terminal input, and scrolling.\n";
    return 0;
}