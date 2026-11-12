#include "editor.h"

#include <algorithm>
#include <cctype>
#include <iterator>

void Editor::openCommandPalette() {
    mode = Mode::CommandPalette;
    commandQuery.clear();
    commandSelected = commandScroll = 0;
    menuOpen = hoveredMenu = hoveredMenuItem = -1;
    cancelPointerDrag();
    dirty = true;
    partialRedrawLine = -1;
    partialRedrawCaret = false;
}

std::vector<size_t> Editor::matchingCommands() const {
    auto lowercase = [](std::string value) {
        for (char& ch : value) ch = char(std::tolower(static_cast<unsigned char>(ch)));
        return value;
    };
    const std::string query = lowercase(commandQuery);
    std::vector<size_t> matches;
    for (size_t index = 0; index < std::size(commands); ++index)
        if (lowercase(commands[index].label).find(query) != std::string::npos) matches.push_back(index);
    return matches;
}

Editor::CommandPaletteLayout Editor::commandPaletteLayout() const {
    int panelWidth = std::max(1, std::min(scaleUi(600), width - scaleUi(24)));
    int top = menuBarHeight() + scaleUi(16);
    int rowHeight = std::max(scaleUi(32), uiLineHeight + scaleUi(8));
    int rows = std::clamp((height - top - scaleUi(100)) / rowHeight, 1, 10);
    return {(width - panelWidth) / 2, top, panelWidth, rowHeight, rows};
}

void Editor::confirmRestart() {
    savePreferences();
    restartPending = true;
    running = false;
    mode = Mode::Normal;
}

void Editor::executeCommand(Command command) {
    mode = Mode::Normal;
    switch (command) {
        case Command::OpenFile: openFile(); break;
        case Command::Save: saveFile(); break;
        case Command::SaveAs: saveAs(); break;
        case Command::OpenFolder: openFolder(); break;
        case Command::Settings: mode = Mode::Settings; break;
        case Command::Quit: running = false; break;
        case Command::ZoomIn: changeFontSize(fontSize + 2); break;
        case Command::ZoomOut: changeFontSize(fontSize - 2); break;
        case Command::ResetZoom: changeFontSize(kDefaultFontSize); break;
        case Command::UiZoomIn: changeUiZoom(uiZoomPercent + 10); break;
        case Command::UiZoomOut: changeUiZoom(uiZoomPercent - 10); break;
        case Command::ResetUiZoom: changeUiZoom(100); break;
        case Command::LineNumbers:
            lineNumbers = !lineNumbers;
            horizontalScroll = std::min(horizontalScroll, maxHorizontalScroll());
            ensureCaretHorizontallyVisible();
            break;
        case Command::LineWrap:
            lineWrap = !lineWrap;
            scroll = visualRowForPosition(cursorLine, cursorColumn);
            ensureCaretVerticallyVisible();
            ensureCaretHorizontallyVisible();
            break;
        case Command::Explorer: explorerVisible = !explorerVisible; break;
        case Command::Terminal: terminalVisible = !terminalVisible; break;
        case Command::ExplorerOnRight:
            explorerOnRight = !explorerOnRight;
            horizontalScroll = std::min(horizontalScroll, maxHorizontalScroll());
            resizeTerminal();
            break;
        case Command::Restart: mode = Mode::RestartConfirm; break;
    }
    menuOpen = -1;
    dirty = true;
    partialRedrawLine = -1;
    partialRedrawCaret = false;
}
