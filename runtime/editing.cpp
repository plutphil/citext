#include "editor.h"
#include <algorithm>
#include <string>
#include <utility>

bool Editor::hasSelection() const {
    return selectionActive && (selectionAnchorLine != cursorLine || selectionAnchorColumn != cursorColumn);
}

void Editor::clearSelection() {
    selectionActive = false;
    draggingSelection = false;
}

void Editor::updateSelection() {
    selectionActive = selectionAnchorLine != cursorLine || selectionAnchorColumn != cursorColumn;
}

void Editor::deleteSelection() {
    if (!hasSelection()) return;
    partialRedrawEditor = true;
    horizontalExtentDirty = true;
    size_t startLine = selectionAnchorLine, startColumn = selectionAnchorColumn;
    size_t endLine = cursorLine, endColumn = cursorColumn;
    if (startLine > endLine || (startLine == endLine && startColumn > endColumn)) {
        std::swap(startLine, endLine);
        std::swap(startColumn, endColumn);
    }
    if (startLine == endLine) {
        lines[startLine].erase(startColumn, endColumn - startColumn);
    } else {
        lines[startLine].erase(startColumn);
        lines[startLine] += lines[endLine].substr(endColumn);
        lines.erase(lines.begin() + startLine + 1, lines.begin() + endLine + 1);
    }
    cursorLine = startLine;
    cursorColumn = startColumn;
    clearSelection();
}

void Editor::insertText(const std::string& text) {
    if (!text.empty()) partialRedrawEditor = true;
    horizontalExtentDirty = true;
    if (hasSelection()) deleteSelection();
    for (char ch : text) {
        if (ch == '\r') continue;
        std::string& line = lines[cursorLine];
        if (ch == '\n') {
            std::string rest = line.substr(cursorColumn);
            line.erase(cursorColumn);
            lines.insert(lines.begin() + cursorLine + 1, std::move(rest));
            ++cursorLine;
            cursorColumn = 0;
        } else {
            line.insert(cursorColumn, 1, ch);
            ++cursorColumn;
        }
    }
    clearSelection();
}

void Editor::copySelection() {
    if (!hasSelection()) return;
    size_t startLine = selectionAnchorLine, startColumn = selectionAnchorColumn;
    size_t endLine = cursorLine, endColumn = cursorColumn;
    if (startLine > endLine || (startLine == endLine && startColumn > endColumn)) {
        std::swap(startLine, endLine);
        std::swap(startColumn, endColumn);
    }
    clipboardText.clear();
    for (size_t row = startLine; row <= endLine; ++row) {
        size_t first = row == startLine ? startColumn : 0;
        size_t last = row == endLine ? endColumn : lines[row].size();
        clipboardText.append(lines[row], first, last - first);
        if (row < endLine) clipboardText.push_back('\n');
    }
    publishClipboardText();
}
