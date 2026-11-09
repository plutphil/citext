#include "editor.h"

#include <X11/keysym.h>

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
    EditorTestAccess::verifyPointerCursors();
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