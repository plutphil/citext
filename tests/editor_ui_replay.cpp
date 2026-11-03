#include "editor.h"

#include <filesystem>
#include <fstream>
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
        Editor editor(inputPath, true, false);
        require(editor.initializeWindow(), "test editor window should initialize");
        stopCaretBlink(editor);
        editor.lines.emplace_back(240, 'W');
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

        movePointer(editor, width(editor) / 2, height(editor) / 2);
        wheel(editor, 5, false);
        require(verticalScroll(editor) > 0, "wheel input should scroll down");
        capture(editor, outputDirectory, "04-vertical-scroll");

        int scrollBeforeUp = verticalScroll(editor);
        for (int step = 0; step < 4; ++step) wheel(editor, 5, false);
        wheel(editor, 4, false);
        require(verticalScroll(editor) < scrollBeforeUp + 12 && verticalScroll(editor) > scrollBeforeUp,
            "scroll-up input should reduce the accumulated downward scroll");
        capture(editor, outputDirectory, "05-vertical-scroll-up");
        require(blinkKeepsCurrentScroll(editor), "caret blink after scrolling should preserve scroll state without a full redraw");
        capture(editor, outputDirectory, "06-caret-blink-after-scroll");

        wheel(editor, 5, true);
        require(horizontalScroll(editor) > 0, "Shift+wheel should scroll horizontally");
        capture(editor, outputDirectory, "07-horizontal-scroll");
        return 0;
    }

    static void render(Editor& editor) {
        editor.lastFrameMs = 0.0;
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

    std::cout << "UI replay passed: typing, View menu, line numbers, vertical and horizontal scrolling.\n";
    return 0;
}