#include "editor.h"
#include <algorithm>
#include <cstdio>
#include <string>

void Editor::changeFontSize(int requested) {
    int next = std::clamp(requested, 10, 64);
    if (next == fontSize) return;
    fontSize = next;
    horizontalExtentDirty = true;
    if (!rebuildFontCache(false)) {
        std::fprintf(stderr, "Could not rebuild glyph cache at %d px\n", fontSize);
        return;
    }
    ensureCaretHorizontallyVisible();
    title = "Lazy Text Editor - " + std::to_string(fontSize) + " px";
    updateWindowTitle();
    dirty = true;
    savePreferences();
}

void Editor::changeUiZoom(int requested) {
    int next = std::clamp(requested, 75, 200);
    if (next == uiZoomPercent) return;
    uiZoomPercent = next;
    ensureCaretHorizontallyVisible();
    dirty = true;
    savePreferences();
}

void Editor::changeUiFontSize(int requested) {
    int next = std::clamp(requested, 8, 32);
    if (next == uiFontSize) return;
    int previous = uiFontSize;
    uiFontSize = next;
    if (!rebuildFontCache(true)) {
        uiFontSize = previous;
        std::fprintf(stderr, "Could not rebuild UI glyph cache at %d px\n", next);
        return;
    }
#ifndef _WIN32
    terminalGlyphs.clear();
    extraTerminalSession.glyphs.clear();
#endif
    dirty = true;
    savePreferences();
}

void Editor::changeTerminalFontSize(int requested) {
    int next = std::clamp(requested, 8, 48);
    if (next == activeTerminalFontSize()) return;
    if (!ensureTerminalFontCache(next)) {
        std::fprintf(stderr, "Could not build terminal glyph cache at %d px\n", next);
        return;
    }
    terminalFontSize = next;
#ifndef _WIN32
    terminalGlyphs.clear();
#endif
    terminalScroll = std::min(terminalScroll, maxTerminalScroll());
    resizeTerminal();
    dirty = true;
    savePreferences();
}

bool Editor::handleModalKey(EditorKey key, const std::string& text) {
    dirty = true;
    if (key == EditorKey::Escape) {
        mode = Mode::Normal;
        return true;
    }
    if (mode == Mode::RestartConfirm) {
        if (key == EditorKey::Enter) confirmRestart();
        return true;
    }
    if (mode == Mode::CommandPalette) {
        auto matches = matchingCommands();
        if (key == EditorKey::Enter) {
            if (commandSelected < matches.size()) executeCommand(commands[matches[commandSelected]].command);
            return true;
        }
        if (key == EditorKey::Up && !matches.empty()) {
            commandSelected = commandSelected == 0 ? matches.size() - 1 : commandSelected - 1;
        } else if (key == EditorKey::Down && !matches.empty()) {
            commandSelected = (commandSelected + 1) % matches.size();
        } else if (key == EditorKey::Backspace) {
            if (!commandQuery.empty()) commandQuery.pop_back();
            commandSelected = commandScroll = 0;
        } else if (!text.empty()) {
            for (unsigned char ch : text)
                if (ch >= 32 && ch < 127) commandQuery.push_back(char(ch));
            commandSelected = commandScroll = 0;
        }
        size_t rows = size_t(commandPaletteLayout().rows);
        if (commandSelected < commandScroll) commandScroll = commandSelected;
        if (commandSelected >= commandScroll + rows) commandScroll = commandSelected - rows + 1;
        return true;
    }
    if (mode == Mode::FileDialog) {
        if (fileDialogSave && key == EditorKey::Backspace) {
            if (!fileDialogName.empty()) fileDialogName.pop_back();
        } else if (fileDialogSave && !text.empty()) {
            for (unsigned char ch : text)
                if (ch >= 32 && ch < 127) fileDialogName.push_back(char(ch));
        } else if (key == EditorKey::Backspace) navigateFileDialog(fileDialogPath.parent_path());
        else if (key == EditorKey::Enter) acceptFileDialog();
        else if (key == EditorKey::Up && fileDialogSelected > 0) --fileDialogSelected;
        else if (key == EditorKey::Down && fileDialogSelected + 1 < fileDialogEntries.size()) ++fileDialogSelected;
        if (fileDialogSelected < fileDialogScroll) fileDialogScroll = fileDialogSelected;
        if (fileDialogSelected >= fileDialogScroll + size_t(fileDialogRows()))
            fileDialogScroll = fileDialogSelected - size_t(fileDialogRows()) + 1;
        return true;
    }
    if (mode == Mode::Open || mode == Mode::OpenFolder) {
        if (key == EditorKey::Enter) {
            bool opened = mode == Mode::Open ? openDocument(promptText) : setWorkspaceFolder(promptText);
            if (opened) mode = Mode::Normal;
            else promptError = mode == Mode::Open ? "Cannot open file" : "Cannot open folder";
        } else if (key == EditorKey::Backspace) {
            if (!promptText.empty()) promptText.pop_back();
        } else {
            for (unsigned char ch : text) {
                if (ch >= 32 && ch < 127) promptText.push_back(char(ch));
            }
        }
        return true;
    }
    if (key == EditorKey::Up) settingsRow = (settingsRow + kSettingsRows - 1) % kSettingsRows;
    else if (key == EditorKey::Down) settingsRow = (settingsRow + 1) % kSettingsRows;
    else if (key == EditorKey::Left) adjustSetting(settingsRow, -1);
    else if (key == EditorKey::Right || key == EditorKey::Enter || key == EditorKey::Space) adjustSetting(settingsRow, 1);
    return true;
}

void Editor::adjustSetting(int row, int delta) {
    if (row == 0) changeFontSize(fontSize + 2 * delta);
    else if (row == 1) tabWidth = std::clamp(tabWidth + delta, 1, 8);
    else if (row == 2) {
        blinkEnabled = !blinkEnabled;
        caretVisible = true;
    } else if (row == 3) highlightLine = !highlightLine;
    else if (row == 4) changeUiZoom(uiZoomPercent + 10 * delta);
    else if (row == 5) changeUiFontSize(uiFontSize + 2 * delta);
    else if (row == 6) caretWidth = std::clamp(caretWidth + delta, 1, 12);
    else if (row == 7) {
        scrollbarWidth = std::clamp(scrollbarWidth + 2 * delta, 16, 32);
        horizontalScroll = std::min(horizontalScroll, maxHorizontalScroll());
        ensureCaretHorizontallyVisible();
    } else if (row == 8) {
        textPadding = std::clamp(textPadding + 2 * delta, 0, 16);
        horizontalScroll = std::min(horizontalScroll, maxHorizontalScroll());
        ensureCaretHorizontallyVisible();
    } else if (row == 9) {
        lineNumbers = !lineNumbers;
        horizontalScroll = std::min(horizontalScroll, maxHorizontalScroll());
        ensureCaretHorizontallyVisible();
    } else if (row == 11) {
#if EDITOR_ENABLE_OPENGL
        preferredSoftware = !preferredSoftware;
#endif
    } else if (row == 12) internalFileDialog = !internalFileDialog;
        else if (row == 13) {
        threeColumnLayout = !threeColumnLayout;
        extraTerminalFocused = false;
    #ifndef _WIN32
        if (threeColumnLayout && !startExtraTerminalShell()) extraTerminalSession.output.emplace_back("Unable to start Bash");
    #endif
        resizeTerminal();
        resizeExtraTerminal();
        horizontalScroll = std::min(horizontalScroll, maxHorizontalScroll());
        }
    dirty = true;
    if (row != 0 && row != 4 && row != 5) savePreferences();
}

void Editor::handleModalClick(const EditorPointerEvent& event) {
    if (mode == Mode::CommandPalette || mode == Mode::RestartConfirm) {
        auto layout = commandPaletteLayout();
        int listTop = layout.top + scaleUi(80);
        bool insideX = event.x >= layout.left && event.x < layout.left + layout.width;
        if (mode == Mode::RestartConfirm) {
            if (event.button == 1 && insideX && event.y >= layout.top + scaleUi(100) &&
                event.y < layout.top + scaleUi(132)) {
                if (event.x >= layout.left + layout.width - scaleUi(110)) confirmRestart();
                else if (event.x >= layout.left + layout.width - scaleUi(220)) mode = Mode::Normal;
            }
            dirty = true;
            return;
        }
        auto matches = matchingCommands();
        size_t rows = size_t(layout.rows);
        size_t maximum = matches.size() > rows ? matches.size() - rows : 0;
        if (insideX && event.y >= listTop && event.y < listTop + layout.rows * layout.rowHeight &&
            (event.button == 4 || event.button == 5)) {
            if (event.button == 4 && commandScroll > 0) --commandScroll;
            else if (event.button == 5 && commandScroll < maximum) ++commandScroll;
            commandSelected = std::clamp(commandSelected, commandScroll, commandScroll + rows - 1);
        } else if (event.button == 1) {
            if (!insideX || event.y < layout.top ||
                event.y >= listTop + layout.rows * layout.rowHeight + scaleUi(12)) {
                mode = Mode::Normal;
            } else if (event.y >= listTop && event.y < listTop + layout.rows * layout.rowHeight) {
                size_t index = commandScroll + size_t((event.y - listTop) / layout.rowHeight);
                if (index < matches.size()) executeCommand(commands[matches[index]].command);
            }
        }
        dirty = true;
        return;
    }
    if (mode == Mode::FileDialog) {
        int left = fileDialogLeft(), top = fileDialogTop(), dialogWidth = fileDialogWidth(), dialogHeight = fileDialogHeight();
        int sidebar = std::min(scaleUi(170), dialogWidth / 3);
        int listTop = top + scaleUi(84), rowHeight = scaleUi(28);
        if (event.button == 4 || event.button == 5) {
            size_t maximum = fileDialogEntries.size() > size_t(fileDialogRows()) ? fileDialogEntries.size() - size_t(fileDialogRows()) : 0;
            if (event.button == 4 && fileDialogScroll > 0) --fileDialogScroll;
            else if (event.button == 5 && fileDialogScroll < maximum) ++fileDialogScroll;
            dirty = true;
            return;
        }
        if (event.button != 1) return;
        if (event.x < left || event.x >= left + dialogWidth || event.y < top || event.y >= top + dialogHeight) return;
        if (event.y >= top + dialogHeight - scaleUi(44)) {
            if (event.x >= left + dialogWidth - scaleUi(100)) acceptFileDialog();
            else if (event.x >= left + dialogWidth - scaleUi(200)) { mode = Mode::Normal; dirty = true; }
        } else if (event.y >= top + scaleUi(44) && event.y < top + scaleUi(76) && event.x < left + scaleUi(46)) {
            navigateFileDialog(fileDialogPath.parent_path());
        } else if (event.y >= listTop && event.y < top + dialogHeight - scaleUi(fileDialogSave ? 92 : 52)) {
            size_t row = size_t((event.y - listTop) / rowHeight);
            if (event.x < left + sidebar) {
                if (row < fileDialogPlaces.size()) navigateFileDialog(fileDialogPlaces[row].second);
            } else activateFileDialogEntry(fileDialogScroll + row);
        }
        return;
    }
    if (mode != Mode::Settings || event.button != 1) return;
    int panelWidth = scaleUi(kPanelWidth), panelHeight = scaleUi(kPanelHeight);
    int px = (width - panelWidth) / 2, py = (height - panelHeight) / 2;
    if (event.x < px || event.x >= px + panelWidth || event.y < py || event.y >= py + panelHeight) {
        mode = Mode::Normal;
        dirty = true;
        return;
    }
    int closeLeft = px + panelWidth - scaleUi(40);
    if (event.x >= closeLeft && event.y >= py && event.y < py + scaleUi(40)) {
        mode = Mode::Normal;
        dirty = true;
        return;
    }
    int rowTop = py + scaleUi(48);
    int rowHeight = scaleUi(kSettingsRowHeight);
    int row = (event.y - rowTop) / rowHeight;
    if (event.y < rowTop || row < 0 || row >= kSettingsRows) return;
    settingsRow = row;
    int boxX = px + panelWidth - scaleUi(130);
    if (event.x >= boxX && event.x < boxX + scaleUi(120))
        adjustSetting(row, event.x < boxX + scaleUi(60) ? -1 : 1);
    dirty = true;
}
