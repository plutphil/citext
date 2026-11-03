#include "editor.h"

#include <X11/keysym.h>

#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

static void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

struct EditorTestAccess {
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

        editor.handlePointerMove(200, 100);
        editor.handleButtonPress({10, 10, 1, false, false});
        editor.handleButtonPress({10, 30 + 2 * 32 + 1, 1, false, false});

        return {editor.lines, editor.cursorLine, editor.cursorColumn, editor.menuOpen,
                static_cast<int>(editor.mode), editor.pointerOverEditorArea, editor.rendererBackend()};
    }
};

static bool sameState(const EditorTestAccess::State& left, const EditorTestAccess::State& right) {
    return left.lines == right.lines && left.cursorLine == right.cursorLine &&
           left.cursorColumn == right.cursorColumn && left.menuOpen == right.menuOpen &&
           left.mode == right.mode && left.pointerOverEditorArea == right.pointerOverEditorArea;
}

int main() {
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

    std::cout << "Dummy input events match across X11 software and configured renderer modes.\n";
    return 0;
}