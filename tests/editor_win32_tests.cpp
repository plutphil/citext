#include "editor.h"

#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string>

static void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

struct EditorTestAccess {
    static void verifyCommandPaletteShortcuts() {
        Editor editor(nullptr, true, false);
        editor.terminalFocused = true;
        MSG message{};
        message.message = WM_KEYDOWN;
        message.wParam = VK_F3;
        bool open = true;
        require(editor.dispatchWin32InputMessage(message, false, false, false, open) &&
                editor.mode == Editor::Mode::CommandPalette && open,
            "native F3 should open the palette even with terminal focus");
        message.wParam = VK_ESCAPE;
        editor.dispatchWin32InputMessage(message, false, false, false, open);
        require(editor.mode == Editor::Mode::Normal, "native Escape should close the palette");
        editor.terminalFocused = false;
        editor.extraTerminalFocused = true;
        message.wParam = 'P';
        require(editor.dispatchWin32InputMessage(message, true, true, false, open) &&
                editor.mode == Editor::Mode::CommandPalette,
            "native Ctrl+Shift+P should open the palette from the extra terminal");
        message.message = WM_CHAR;
        for (char character : std::string("restart")) {
            message.wParam = character;
            require(editor.dispatchWin32InputMessage(message, false, false, false, open),
                "native character messages should filter commands");
        }
        require(editor.matchingCommands().size() == 1, "native typing should filter to Restart");
        message.message = WM_KEYDOWN;
        message.wParam = VK_RETURN;
        editor.dispatchWin32InputMessage(message, false, false, false, open);
        require(editor.mode == Editor::Mode::RestartConfirm && !editor.restartRequested() && open,
            "native Enter should open restart confirmation without exiting");
        message.wParam = VK_ESCAPE;
        editor.dispatchWin32InputMessage(message, false, false, false, open);
        require(editor.mode == Editor::Mode::Normal && !editor.restartRequested(),
            "native Escape should cancel restart");
    }

    static int injectSystemZoomKey() {
        Editor editor(nullptr, true, false);
        MSG message{};
        message.message = WM_SYSKEYDOWN;
        message.wParam = VK_OEM_PLUS;
        bool open = true;
        require(editor.dispatchWin32InputMessage(message, true, false, true, open),
                "injected Ctrl+Alt+Plus message should be handled");
        require(open, "zoom shortcut should keep the editor open");
        return editor.uiZoomPercent;
    }

    static bool injectSystemKey(UINT key, bool control, bool alt) {
        Editor editor(nullptr, true, false);
        MSG message{};
        message.message = WM_SYSKEYDOWN;
        message.wParam = key;
        bool open = true;
        return editor.dispatchWin32InputMessage(message, control, false, alt, open);
    }

    static bool injectTextMessage(UINT type, WPARAM character, bool control, bool alt) {
        Editor editor(nullptr, true, false);
        MSG message{};
        message.message = type;
        message.wParam = character;
        bool open = true;
        bool handled = editor.dispatchWin32InputMessage(message, control, false, alt, open);
        return handled && open && editor.lines.size() == 1 && editor.lines[0] == std::string(1, char(character));
    }

    static bool hasActiveDrag(const Editor& editor) {
        return editor.draggingScrollbar || editor.draggingHorizontalScrollbar || editor.draggingSelection;
    }

    static bool injectCaptureLost() {
        Editor editor(nullptr, true, false);
        editor.draggingScrollbar = true;
        editor.draggingHorizontalScrollbar = true;
        editor.draggingSelection = true;
        MSG message{};
        message.message = WM_CAPTURECHANGED;
        bool open = true;
        return editor.dispatchWin32InputMessage(message, false, false, false, open) && !hasActiveDrag(editor);
    }

    static bool injectWheel(Editor& editor, int direction) {
        MSG message{};
        message.message = WM_MOUSEWHEEL;
        message.wParam = MAKEWPARAM(0, direction > 0 ? WHEEL_DELTA : -WHEEL_DELTA);
        bool open = true;
        return editor.dispatchWin32InputMessage(message, false, false, false, open);
    }

    static bool caretBlinkKeepsUiVisible() {
        Editor editor(nullptr, true, false);
        editor.width = 320;
        editor.height = 240;
        editor.lines.assign(100, "");
        editor.pointerOverEditorArea = true;
        editor.softwareReady = true;
        editor.caretVisible = false;
        editor.scroll = 10;
        editor.cursorLine = 12;
        editor.dirty = true;
        require(editor.ensureSoftwareImage(), "software test buffer should initialize");
        require(editor.renderIfDirty(), "scrolled software frame should render");
        editor.lastFrameMs = 123.0;

        unsigned int menuPixel = editor.softwarePixels[1 * editor.width + 1];
        unsigned int scrollbarPixel = editor.softwarePixels[(editor.menuBarHeight() + 4) * editor.width + editor.width - 1];
        std::vector<unsigned int> frameWithoutCaret = editor.softwarePixelStorage;
        int caretLeft = editor.textPaddingPx() * 2 + editor.lineNumberGutterWidth() +
                        editor.textPixelWidth(editor.cursorLine, editor.cursorColumn) - editor.horizontalScroll;
        int caretTop = editor.menuBarHeight() + editor.textPaddingPx() +
                       int(editor.cursorLine - editor.scroll) * editor.lineHeight;
        editor.caretVisible = true;
        editor.drawCaretLine();

        bool caretChanged = false;
        for (int y = 0; y < editor.height; ++y) {
            for (int x = 0; x < editor.width; ++x) {
                size_t index = size_t(y) * editor.width + x;
                if (frameWithoutCaret[index] == editor.softwarePixels[index]) continue;
                caretChanged = true;
                if (x < caretLeft || x >= caretLeft + editor.caretWidth ||
                    y < caretTop || y >= caretTop + editor.lineHeight - 2) return false;
            }
        }
        menuPixel = editor.softwarePixels[1 * editor.width + 1];
        scrollbarPixel = editor.softwarePixels[(editor.menuBarHeight() + 4) * editor.width + editor.width - 1];
        if (!caretChanged || editor.dirty || editor.lastFrameMs != 123.0 ||
            menuPixel != 0x0014161cu || scrollbarPixel != 0x00191c21u) return false;

        editor.cursorLine = 0;
        editor.caretVisible = false;
        require(injectWheel(editor, -1) && injectWheel(editor, -1) && injectWheel(editor, 1),
            "injected wheel down/up messages should be handled");
        require(editor.scroll == 13 && editor.dirty, "scroll-up input should update the current scroll offset");
        require(editor.renderIfDirty(), "scroll-up frame should render");
        std::vector<unsigned int> frameWithCaretOffscreen = editor.softwarePixelStorage;
        editor.lastFrameMs = 456.0;
        editor.caretVisible = true;
        editor.drawCaretLine();
        return editor.scroll == 13 && !editor.dirty && editor.lastFrameMs == 456.0 &&
               editor.softwarePixelStorage == frameWithCaretOffscreen;
    }

    static bool roundTripUnicodePath() {
        const auto path = std::filesystem::temp_directory_path() /
                          std::filesystem::u8path(u8"lazy-editor-test-\u00e9.txt");
        const std::string utf8Path = path.u8string();
        std::error_code error;
        std::filesystem::remove(path, error);

        {
            Editor editor(utf8Path.c_str(), true, false);
            editor.lines = {"unicode path round trip"};
            editor.saveFile();
        }
        Editor loaded(utf8Path.c_str(), true, false);
        bool matches = loaded.lines.size() == 1 && loaded.lines[0] == "unicode path round trip";
        std::filesystem::remove(path, error);
        return matches;
    }
};

int main() {
    EditorTestAccess::verifyCommandPaletteShortcuts();
    require(EditorTestAccess::injectSystemZoomKey() == 110,
        "injected Ctrl+Alt+Plus should increase UI zoom on Windows");

    require(!EditorTestAccess::injectSystemKey(VK_F4, false, true),
        "Alt+F4 should remain a Windows system command");
    require(EditorTestAccess::injectTextMessage(WM_SYSCHAR, '@', true, true),
        "injected AltGr WM_SYSCHAR should insert text");
    require(EditorTestAccess::injectTextMessage(WM_CHAR, '@', true, true),
        "injected AltGr WM_CHAR should insert text");
    require(!EditorTestAccess::injectTextMessage(WM_CHAR, 'a', true, false),
        "injected control shortcut should not insert text");

    require(EditorTestAccess::injectCaptureLost(),
        "injected WM_CAPTURECHANGED should cancel every active drag mode");
    require(EditorTestAccess::caretBlinkKeepsUiVisible(),
        "caret blink redraw should keep menu and scrollbar pixels visible");
    require(EditorTestAccess::roundTripUnicodePath(), "UTF-8 paths should save and load on Windows");

    std::cout << "Win32 input and Unicode path regression tests passed.\n";
    return 0;
}