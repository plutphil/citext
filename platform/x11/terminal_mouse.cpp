#include "editor.h"

#include <algorithm>
#include <string>

void Editor::resetTerminalMouse() {
    terminalMouseMode = terminalMouseButton = 0;
    terminalMouseColumn = terminalMouseRow = -1;
    terminalMouseSgr = false;
}

bool Editor::handleTerminalPointer(const EditorPointerEvent& event, TerminalPointerAction action) {
    if (mode != Mode::Normal || menuOpen >= 0) return false;
    if (draggingSelection || draggingTerminalSelection || draggingExtraTerminalSelection ||
        draggingScrollbar || draggingHorizontalScrollbar || draggingTerminalScrollbar ||
        draggingExplorerSplitter || draggingTerminalSplitter || draggingExtraTerminalSplitter ||
        draggingExplorerScrollbar) return false;

    bool handled = false;
    const bool captured = action != TerminalPointerAction::Press;
    if (captured && terminalMouseButton)
        return reportTerminalPointer(event, action);
    if (captured && extraTerminalSession.mouseButton) {
        withExtraTerminalSession([&] { handled = reportTerminalPointer(event, action); });
        return handled;
    }
    if (terminalVisible && event.x >= editorContentLeft() && event.x < editorContentRight())
        handled = reportTerminalPointer(event, action);
    else if (threeColumnLayout && event.x >= editorContentRight() && event.x < width)
        withExtraTerminalSession([&] { handled = reportTerminalPointer(event, action); });
    if (handled && action == TerminalPointerAction::Press && event.button <= 3) {
        extraTerminalFocused = event.x >= editorContentRight();
        terminalFocused = !extraTerminalFocused;
    }
    return handled;
}

bool Editor::reportTerminalPointer(const EditorPointerEvent& event, TerminalPointerAction action) {
    if (!terminalMouseMode || terminalMasterFd < 0) return false;
    const bool press = action == TerminalPointerAction::Press;
    const bool release = action == TerminalPointerAction::Release;
    const bool move = action == TerminalPointerAction::Move;
    if (press && event.control && event.button >= 4) return false;
    const bool captured = !press && terminalMouseButton != 0;
    if (event.shift && !captured) return false;
    if (release && (!captured || event.button != terminalMouseButton)) return false;
    if (press && (event.button < 1 || event.button > 5)) return false;
    if (move && terminalMouseMode != 1003 && !(terminalMouseMode == 1002 && captured)) return false;

    const int left = (extraTerminalSessionActive ? editorContentRight() : editorContentLeft()) + scaleUi(12);
    const int top = terminalOutputTop();
    const Glyph* glyphs = terminalGlyphCache(activeTerminalFontSize());
    const int cellWidth = std::max(1, glyphs['W'].advance);
    const int rowHeight = std::max(1, terminalFontLineHeight(activeTerminalFontSize()) + scaleUi(3));
    const int columns = terminalColumns();
    const int rows = std::clamp(terminalVisibleRows(), 1, 200);
    if (!captured && (terminalScroll != 0 || event.x < left || event.x >= left + columns * cellWidth ||
        event.y < top || event.y >= top + rows * rowHeight || event.y >= terminalOutputBottom())) return false;
    const int column = std::clamp((event.x - left) / cellWidth + 1, 1, columns);
    const int row = std::clamp((event.y - top) / rowHeight + 1, 1, rows);
    if (move && column == terminalMouseColumn && row == terminalMouseRow) return true;

    int button = move ? (terminalMouseButton ? terminalMouseButton - 1 : 3) : event.button - 1;
    if (press && event.button >= 4) button = 64 + event.button - 4;
    if (move) button |= 32;
    if (terminalMouseMode != 9) {
        if (event.shift) button |= 4;
        if (event.alt) button |= 8;
        if (event.control) button |= 16;
    }
    if (release && !terminalMouseSgr) button = (button & ~3) | 3;

    if (press) {
        if (event.button <= 3) {
            terminalSelectionActive = false;
            terminalMouseButton = event.button;
            partialRedrawPanel = extraTerminalSessionActive ? PanelRedraw::ExtraTerminal : PanelRedraw::Terminal;
            dirty = true;
        }
    } else if (release) terminalMouseButton = 0;
    terminalMouseColumn = column;
    terminalMouseRow = row;
    if (release && terminalMouseMode == 9) return true;

    if (terminalMouseSgr) {
        writeTerminalInput("\033[<" + std::to_string(button) + ";" + std::to_string(column) + ";" +
            std::to_string(row) + (release ? "m" : "M"));
    } else if (column <= 223 && row <= 223) {
        std::string report = "\033[M";
        report.push_back(char(button + 32));
        report.push_back(char(column + 32));
        report.push_back(char(row + 32));
        writeTerminalInput(report);
    }
    return true;
}
