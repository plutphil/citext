#include "editor.h"
#include <algorithm>
#include <chrono>
#include <string>

bool Editor::handleKey(const EditorKeyEvent& event) {
    const bool wasDirty = dirty;
    partialRedrawPanel = PanelRedraw::NoPanel;
    partialRedrawCaret = false;
    partialRedrawLine = -1;
    partialRedrawEditor = false;
    const size_t previousScroll = scroll;
    int previousHorizontalScroll = horizontalScroll;
    caretVisible = true;
    nextBlink = Clock::now() + std::chrono::milliseconds(500);
    EditorKey key = event.key;
    bool control = event.control;
    bool shift = event.shift;
    bool alt = event.alt;
    if (!alt && ((key == EditorKey::F3 && !control && !shift) ||
                 (control && shift && key == static_cast<EditorKey>('P'))) &&
        (mode == Mode::Normal || mode == Mode::CommandPalette)) {
        openCommandPalette();
        return true;
    }
    if (mode != Mode::Normal) return handleModalKey(key, event.text);
    if (extraTerminalFocused) return handleExtraTerminalKey(event);
    if (terminalFocused) return handleTerminalKey(event);
    if (control && key == static_cast<EditorKey>('Q')) return false;
    if (control && alt && (key == static_cast<EditorKey>('+') || key == static_cast<EditorKey>('=') || key == EditorKey::Add)) {
        changeUiZoom(uiZoomPercent + 10);
        return true;
    }
    if (control && alt && (key == static_cast<EditorKey>('-') || key == EditorKey::Subtract)) {
        changeUiZoom(uiZoomPercent - 10);
        return true;
    }
    if (control && alt && (key == static_cast<EditorKey>('0') || key == EditorKey::Numpad0)) {
        changeUiZoom(100);
        return true;
    }
    if (control && key == static_cast<EditorKey>('O')) {
        openFile();
        return true;
    }
    if (control && (key == static_cast<EditorKey>('+') || key == static_cast<EditorKey>('=') || key == EditorKey::Add)) {
        changeFontSize(fontSize + 2);
        return true;
    }
    if (control && (key == static_cast<EditorKey>('-') || key == EditorKey::Subtract)) {
        changeFontSize(fontSize - 2);
        return true;
    }
    if (control && (key == static_cast<EditorKey>('0') || key == EditorKey::Numpad0)) {
        changeFontSize(kDefaultFontSize);
        return true;
    }
    if (control && key == static_cast<EditorKey>('S')) {
        saveFile();
        dirty = true;
        return true;
    }
    if (control && key == static_cast<EditorKey>('C')) {
        copySelection();
        return true;
    }
    if (control && key == static_cast<EditorKey>('X')) {
        copySelection();
        if (hasSelection()) deleteSelection();
        dirty = true;
        return true;
    }
    if (control && key == static_cast<EditorKey>('V')) {
        pasteClipboard();
        return true;
    }
    if (control && key == static_cast<EditorKey>('A')) {
        selectionAnchorLine = selectionAnchorColumn = 0;
        cursorLine = lines.size() - 1;
        cursorColumn = lines.back().size();
        updateSelection();
        ensureCaretVerticallyVisible();
        ensureCaretHorizontallyVisible();
        dirty = true;
        return true;
    }

    size_t previousLine = cursorLine;
    size_t previousColumn = cursorColumn;
    bool hadSelection = hasSelection();
    std::string previousLineText = lines[cursorLine];
    auto moveCaretWrappedRow = [&](int direction) {
        size_t rows = totalVisualRows();
        if (rows == 0) return;
        size_t currentRow = visualRowForPosition(cursorLine, cursorColumn);
        size_t targetRow = direction < 0 ? (currentRow > 0 ? currentRow - 1 : 0)
                                        : std::min(rows - 1, currentRow + 1);
        if (targetRow == currentRow) return;
        auto currentPosition = visualRowPosition(currentRow);
        auto targetPosition = visualRowPosition(targetRow);
        int targetPixel = textPixelWidth(cursorLine, cursorColumn) - textPixelWidth(cursorLine, currentPosition.second);
        cursorLine = targetPosition.first;
        cursorColumn = targetPosition.second;
        int currentPixel = 0;
        size_t endColumn = wrappedSegmentEnd(cursorLine, cursorColumn);
        while (cursorColumn < endColumn) {
            unsigned char character = static_cast<unsigned char>(lines[cursorLine][cursorColumn]);
            int advance = character >= 32 && character <= 126 ? glyphs[character].advance : fontSize / 2;
            if (targetPixel < currentPixel + advance / 2) break;
            currentPixel += advance;
            ++cursorColumn;
        }
    };
    bool movement = true;
    switch (key) {
        case EditorKey::Left:
            if (cursorColumn > 0) --cursorColumn;
            else if (cursorLine > 0) { --cursorLine; cursorColumn = lines[cursorLine].size(); }
            break;
        case EditorKey::Right:
            if (cursorColumn < lines[cursorLine].size()) ++cursorColumn;
            else if (cursorLine + 1 < lines.size()) { ++cursorLine; cursorColumn = 0; }
            break;
        case EditorKey::Up:
            if (lineWrap) moveCaretWrappedRow(-1);
            else {
                if (cursorLine > 0) --cursorLine;
                cursorColumn = std::min(cursorColumn, lines[cursorLine].size());
            }
            break;
        case EditorKey::Down:
            if (lineWrap) moveCaretWrappedRow(1);
            else {
                if (cursorLine + 1 < lines.size()) ++cursorLine;
                cursorColumn = std::min(cursorColumn, lines[cursorLine].size());
            }
            break;
        case EditorKey::Home:
            cursorColumn = 0;
            break;
        case EditorKey::End:
            cursorColumn = lines[cursorLine].size();
            break;
        default:
            movement = false;
            break;
    }
    if (movement) {
        if (shift) {
            if (!selectionActive) {
                selectionAnchorLine = previousLine;
                selectionAnchorColumn = previousColumn;
            }
            updateSelection();
        } else {
            clearSelection();
        }
        ensureCaretVerticallyVisible();
        ensureCaretHorizontallyVisible();
        partialRedrawCaret = !wasDirty && !hadSelection && !hasSelection() &&
            cursorLine == previousLine && scroll == previousScroll &&
            horizontalScroll == previousHorizontalScroll &&
            visualRowForPosition(cursorLine, cursorColumn) == visualRowForPosition(previousLine, previousColumn);
        if (!wasDirty) partialRedrawEditor = true;
        dirty = true;
        return true;
    }

    const int previousHorizontalRange = maxHorizontalScroll();
    horizontalExtentDirty = true;
    bool singleLineEdit = false;
    switch (key) {
        case EditorKey::Backspace:
            if (hasSelection()) deleteSelection();
            else if (cursorColumn) {
                lines[cursorLine].erase(cursorColumn - 1, 1);
                --cursorColumn;
                singleLineEdit = true;
            } else if (cursorLine > 0) {
                size_t previousLength = lines[cursorLine - 1].size();
                lines[cursorLine - 1] += lines[cursorLine];
                lines.erase(lines.begin() + cursorLine);
                --cursorLine;
                cursorColumn = previousLength;
            }
            break;
        case EditorKey::Delete:
            if (hasSelection()) deleteSelection();
            else if (cursorColumn < lines[cursorLine].size()) {
                lines[cursorLine].erase(cursorColumn, 1);
                singleLineEdit = true;
            }
            else if (cursorLine + 1 < lines.size()) {
                lines[cursorLine] += lines[cursorLine + 1];
                lines.erase(lines.begin() + cursorLine + 1);
            }
            break;
        case EditorKey::Enter:
            insertText("\n");
            break;
        case EditorKey::Tab:
            insertText(std::string(size_t(tabWidth), ' '));
            singleLineEdit = true;
            break;
        default:
            if (!control && !event.text.empty()) {
                std::string text;
                for (unsigned char ch : event.text) {
                    if (ch >= 32 && ch < 127) text.push_back(char(ch));
                }
                if (!text.empty()) {
                    insertText(text);
                    singleLineEdit = text.find('\n') == std::string::npos;
                }
            }
            break;
    }
    clearSelection();
    ensureCaretVerticallyVisible();
    ensureCaretHorizontallyVisible();
    bool commentStateMayChange = previousLineText.find("/*") != std::string::npos ||
                                 previousLineText.find("*/") != std::string::npos ||
                                 lines[cursorLine].find("/*") != std::string::npos ||
                                 lines[cursorLine].find("*/") != std::string::npos;
    size_t caretVisualRow = visualRowForPosition(cursorLine, cursorColumn);
    if (!wasDirty && singleLineEdit && !lineWrap && !hadSelection && !commentStateMayChange && cursorLine == previousLine &&
        scroll == previousScroll &&
        maxHorizontalScroll() == previousHorizontalRange &&
        horizontalScroll == previousHorizontalScroll && scroll <= caretVisualRow &&
        caretVisualRow < scroll + size_t(visibleRows()))
        partialRedrawLine = int(cursorLine);
    if (partialRedrawLine < 0) partialRedrawEditor = true;
    dirty = true;
    return true;
}
