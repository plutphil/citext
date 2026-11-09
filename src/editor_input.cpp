#include "editor.h"

#ifndef _WIN32
#include <X11/Xatom.h>
#include <X11/cursorfont.h>
#include <fcntl.h>
#include <signal.h>
#include <sys/ioctl.h>
#include <sys/wait.h>
#include <termios.h>
#include <unistd.h>
#endif
#ifdef _WIN32
#include <commdlg.h>
#include <objbase.h>
#include <shlobj.h>
#endif

#include <algorithm>
#include <cmath>
#include <codecvt>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <locale>
#include <sstream>
#ifdef _WIN32
#include <fstream>
#include <filesystem>
#endif
#include <string>
#include <utility>

Editor::PointerCursor Editor::pointerCursorAt(int x, int y) const {
    if (x < 0 || y < 0 || x >= width || y >= height) return PointerCursor::Arrow;
    if (mode == Mode::Open || mode == Mode::OpenFolder) {
        int promptWidth = std::min(scaleUi(600), width - scaleUi(40));
        int promptLeft = (width - promptWidth) / 2;
        int promptTop = menuBarHeight() + scaleUi(40);
        if (x >= promptLeft + scaleUi(12) && x < promptLeft + promptWidth - scaleUi(12) &&
            y >= promptTop + scaleUi(38) && y < promptTop + scaleUi(68))
            return PointerCursor::Text;
        return PointerCursor::Arrow;
    }
    if (mode == Mode::FileDialog) return PointerCursor::Hand;
    if (mode == Mode::Settings) {
        int panelWidth = scaleUi(kPanelWidth), panelHeight = scaleUi(kPanelHeight);
        int panelLeft = (width - panelWidth) / 2, panelTop = (height - panelHeight) / 2;
        if (x >= panelLeft && x < panelLeft + panelWidth && y >= panelTop && y < panelTop + panelHeight) {
            int closeLeft = panelLeft + panelWidth - scaleUi(40);
            if (x >= closeLeft && y < panelTop + scaleUi(40)) return PointerCursor::Hand;
            int rowTop = panelTop + scaleUi(48);
            int row = (y - rowTop) / scaleUi(kSettingsRowHeight);
            if (y >= rowTop && row >= 0 && row < kSettingsRows) return PointerCursor::Hand;
        }
        return PointerCursor::Arrow;
    }
    if (mode != Mode::Normal) return PointerCursor::Arrow;
    if (draggingExplorerSplitter || (menuOpen < 0 && explorerVisible &&
        std::abs(x - editorContentLeft()) <= scaleUi(5) && y >= menuBarHeight() && y < explorerContentBottom()))
        return PointerCursor::ResizeHorizontal;
    if (draggingTerminalSplitter || (menuOpen < 0 && terminalVisible &&
        std::abs(y - editorContentBottom()) <= scaleUi(5) && x >= editorContentLeft() &&
        x < width - scrollbarWidthPx()))
        return PointerCursor::ResizeVertical;
    if (draggingTerminalScrollbar || (menuOpen < 0 && terminalVisible && maxTerminalScroll() > 0 &&
        x >= width - scrollbarWidthPx() && x < width && y >= terminalOutputTop() && y < terminalOutputBottom()))
        return PointerCursor::Hand;
    if (draggingSelection) return PointerCursor::Text;

    if (y < menuBarHeight()) {
        if (x < scaleUi(160)) return PointerCursor::Hand;
        return PointerCursor::Arrow;
    }
    if (menuOpen >= 0) {
        int menuX = scaleUi(menuOpen == 0 ? 8 : 72);
        int row = (y - menuBarHeight()) / menuItemHeightPx();
        int count = menuOpen == 0 ? 5 : 10;
        if (x >= menuX && x < menuX + menuWidthPx() && row >= 0 && row < count)
            return PointerCursor::Hand;
    }
    if (explorerVisible && x < explorerWidthPx() && y >= menuBarHeight() && y < explorerContentBottom()) {
        int trackTop = menuBarHeight() + scaleUi(38);
        if (maxExplorerScroll() > 0 && x >= explorerWidthPx() - scaleUi(10) && y >= trackTop)
            return PointerCursor::Hand;
        if (y >= trackTop) {
            size_t row = explorerScroll + size_t((y - trackTop) / scaleUi(24));
            if (row < explorerItems.size()) return PointerCursor::Hand;
        }
        return PointerCursor::Arrow;
    }
    if (y >= menuBarHeight() && y < editorContentTop() && x >= editorContentLeft()) {
        int tabAreaRight = width - tabNavigationWidth();
        if (x >= tabAreaRight) return PointerCursor::Hand;
        size_t index = tabScroll + size_t((x - editorContentLeft()) / tabWidthPx());
        return index < tabs.size() ? PointerCursor::Hand : PointerCursor::Arrow;
    }
    if (terminalVisible && x >= editorContentLeft() && y >= editorContentBottom() &&
        y < explorerContentBottom())
        return PointerCursor::Text;
    if (x >= editorContentLeft() && x < width - scrollbarWidthPx() &&
        y >= editorContentTop() && y < editorContentBottom()) {
        if (maxHorizontalScroll() > 0 && y >= horizontalScrollbarTop()) return PointerCursor::Hand;
        return PointerCursor::Text;
    }
    int scrollbarTop = editorContentTop() + 4;
    int scrollbarTrack = std::max(1, editorContentBottom() - scrollbarTop - scaleUi(8) - horizontalScrollbarHeight());
    if (maxScroll() > 0 && x >= width - scrollbarWidthPx() && y >= scrollbarTop &&
        y < scrollbarTop + scrollbarTrack)
        return PointerCursor::Hand;
    return PointerCursor::Arrow;
}

void Editor::updatePointerCursor(int x, int y) {
    PointerCursor cursor = pointerCursorAt(x, y);
    if (cursor == activePointerCursor) return;
    activePointerCursor = cursor;
#ifdef _WIN32
    LPCWSTR resource = MAKEINTRESOURCEW(32512);
    switch (cursor) {
        case PointerCursor::Text: resource = MAKEINTRESOURCEW(32513); break;
        case PointerCursor::Hand: resource = MAKEINTRESOURCEW(32649); break;
        case PointerCursor::ResizeHorizontal: resource = MAKEINTRESOURCEW(32644); break;
        case PointerCursor::ResizeVertical: resource = MAKEINTRESOURCEW(32645); break;
        case PointerCursor::Arrow: break;
    }
    activeNativeCursor = LoadCursorW(nullptr, resource);
    if (window && activeNativeCursor) {
        SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(activeNativeCursor));
        SetCursor(activeNativeCursor);
    }
#else
    Cursor nativeCursor = arrowCursor;
    switch (cursor) {
        case PointerCursor::Text: nativeCursor = textCursor; break;
        case PointerCursor::Hand: nativeCursor = handCursor; break;
        case PointerCursor::ResizeHorizontal: nativeCursor = resizeHorizontalCursor; break;
        case PointerCursor::ResizeVertical: nativeCursor = resizeVerticalCursor; break;
        case PointerCursor::Arrow: break;
    }
    if (display && window && nativeCursor != None) XDefineCursor(display, window, nativeCursor);
#endif
}

void Editor::handlePointerMove(int x, int y) {
    updatePointerCursor(x, y);
    updateTabCloseHover(x, y);
    bool overEditor = x >= editorContentLeft() && x < width && y >= editorContentTop() && y < editorContentBottom();
    if (pointerOverEditorArea != overEditor) {
        pointerOverEditorArea = overEditor;
        dirty = true;
    }
    if (draggingHorizontalScrollbar) {
        int trackWidth = horizontalScrollbarTrackWidth();
        int thumbWidth = horizontalScrollbarThumbWidth();
        int travel = std::max(1, trackWidth - thumbWidth);
        int position = std::clamp(x - horizontalScrollbarTrackLeft() - horizontalScrollbarGrabOffset, 0, travel);
        horizontalScroll = maxHorizontalScroll()
            ? int(std::lround(double(position) / travel * maxHorizontalScroll())) : 0;
        dirty = true;
    } else if (draggingScrollbar) {
        int top = editorContentTop() + 4;
        int track = std::max(1, editorContentBottom() - top - scaleUi(8) - horizontalScrollbarHeight());
        int thumb = scrollbarThumbHeight(track);
        int travel = std::max(1, track - thumb);
        int position = std::clamp(y - top - scrollbarGrabOffset, 0, travel);
        scroll = size_t(std::lround(double(position) / travel * maxScroll()));
        dirty = true;
    } else if (draggingTerminalScrollbar) {
        int trackTop = terminalOutputTop();
        int track = std::max(1, terminalOutputBottom() - trackTop);
        int thumb = terminalScrollbarThumbHeight(track);
        int travel = std::max(1, track - thumb);
        int position = std::clamp(y - trackTop - terminalScrollbarGrabOffset, 0, travel);
        terminalScroll = size_t(std::lround(double(position) / travel * maxTerminalScroll()));
        dirty = true;
    } else if (draggingExplorerSplitter) {
        int pixels = std::clamp(x, scaleUi(140), maxExplorerWidthPx());
        explorerWidth = std::max(140, (pixels * 100 + uiZoomPercent / 2) / uiZoomPercent);
#ifndef _WIN32
        resizeTerminal();
#endif
        dirty = true;
    } else if (draggingTerminalSplitter) {
        int pixels = std::clamp(explorerContentBottom() - y, scaleUi(80), maxTerminalHeightPx());
        terminalHeight = std::max(80, (pixels * 100 + uiZoomPercent / 2) / uiZoomPercent);
#ifndef _WIN32
        resizeTerminal();
#endif
        dirty = true;
    } else if (draggingExplorerScrollbar) {
        int trackTop = menuBarHeight() + scaleUi(38);
        int trackHeight = std::max(1, explorerContentBottom() - trackTop);
        int thumbHeight = std::max(scaleUi(24), int(double(trackHeight) * explorerVisibleEntries() /
                                                      std::max<size_t>(1, explorerItems.size())));
        int travel = std::max(1, trackHeight - thumbHeight);
        int position = std::clamp(y - trackTop - explorerScrollbarGrabOffset, 0, travel);
        explorerScroll = size_t(std::lround(double(position) / travel * maxExplorerScroll()));
        dirty = true;
    } else if (draggingTerminalSelection) {
        updateTerminalSelection(x, y);
    } else if (draggingSelection) {
        placeCaret(x, y);
        updateSelection();
        dirty = true;
    } else {
        int nextMenu = -1;
        if (y < menuBarHeight()) {
            if (x < scaleUi(76)) nextMenu = 0;
            else if (x < scaleUi(160)) nextMenu = 1;
        }
        int nextItem = -1;
        if (menuOpen >= 0 && y >= menuBarHeight()) {
            int menuX = scaleUi(menuOpen == 0 ? 8 : 72);
            int count = menuOpen == 0 ? 5 : 10;
            int row = (y - menuBarHeight()) / menuItemHeightPx();
            if (x >= menuX && x < menuX + menuWidthPx() && row >= 0 && row < count) nextItem = row;
        }
        if (menuOpen >= 0 && nextMenu >= 0 && nextMenu != menuOpen) {
            menuOpen = nextMenu;
            nextItem = -1;
        }
        if (hoveredMenu != nextMenu || hoveredMenuItem != nextItem) {
            hoveredMenu = nextMenu;
            hoveredMenuItem = nextItem;
            dirty = true;
        }
    }
}

void Editor::updateTabCloseHover(int x, int y) {
    int nextTabClose = -1;
    if (mode == Mode::Normal && y >= menuBarHeight() && y < editorContentTop() && x >= editorContentLeft()) {
        int tabAreaRight = width - tabNavigationWidth();
        int tabWidth = tabWidthPx();
        if (x < tabAreaRight) {
            size_t index = tabScroll + size_t((x - editorContentLeft()) / tabWidth);
            int tabLeft = editorContentLeft() + int(index - tabScroll) * tabWidth;
            if (index < tabs.size() && x >= tabLeft + tabWidth - scaleUi(30))
                nextTabClose = int(index);
        }
    }
    if (hoveredTabClose == nextTabClose) return;

    int previousTabClose = hoveredTabClose;
    hoveredTabClose = nextTabClose;
    if (rendererBackend() == RendererBackend::Software && softwareReady && !dirty) {
        if (previousTabClose >= 0) redrawSoftwareTabClose(size_t(previousTabClose));
        if (nextTabClose >= 0) redrawSoftwareTabClose(size_t(nextTabClose));
    } else {
        dirty = true;
    }
}

void Editor::cancelPointerDrag() {
    if (draggingScrollbar || draggingHorizontalScrollbar || draggingSelection || draggingExplorerSplitter ||
        draggingTerminalSplitter || draggingExplorerScrollbar || draggingTerminalSelection || draggingTerminalScrollbar) dirty = true;
    draggingScrollbar = false;
    draggingHorizontalScrollbar = false;
    draggingSelection = false;
    draggingExplorerSplitter = false;
    draggingTerminalSplitter = false;
    draggingExplorerScrollbar = false;
    draggingTerminalSelection = false;
    draggingTerminalScrollbar = false;
}

bool Editor::handleKey(const EditorKeyEvent& event) {
    int previousHorizontalScroll = horizontalScroll;
    caretVisible = true;
    nextBlink = Clock::now() + std::chrono::milliseconds(500);
    EditorKey key = event.key;
    bool control = event.control;
    bool shift = event.shift;
    bool alt = event.alt;
    if (mode != Mode::Normal) return handleModalKey(key, event.text);
    if (terminalFocused) {
        dirty = true;
        if (control && shift && key == static_cast<EditorKey>('C')) {
            copyTerminalSelection();
        } else if (control && shift && key == static_cast<EditorKey>('V')) {
            clipboardPasteToTerminal = true;
            pasteClipboard();
        } else if (key == EditorKey::Escape) {
#ifdef _WIN32
            terminalFocused = false;
#else
            writeTerminalInput("\x1b");
#endif
        } else if (key == EditorKey::Enter) {
            runTerminalCommand();
        } else if (key == EditorKey::Backspace) {
            if (!terminalInput.empty()) terminalInput.pop_back();
#ifndef _WIN32
            writeTerminalInput("\x7f");
#endif
        } else {
#ifndef _WIN32
            if (control && key >= static_cast<EditorKey>('A') && key <= static_cast<EditorKey>('Z')) {
                char controlCharacter = char(static_cast<unsigned int>(key) - static_cast<unsigned int>('A') + 1);
                writeTerminalInput(std::string(1, controlCharacter));
                if (controlCharacter == 3) terminalInput.clear();
                return true;
            }
            switch (key) {
                case EditorKey::Tab: writeTerminalInput(shift ? "\x1b[Z" : "\t"); return true;
                case EditorKey::Left: writeTerminalInput("\x1b[D"); return true;
                case EditorKey::Right: writeTerminalInput("\x1b[C"); return true;
                case EditorKey::Up: writeTerminalInput("\x1b[A"); return true;
                case EditorKey::Down: writeTerminalInput("\x1b[B"); return true;
                case EditorKey::Home: writeTerminalInput("\x1b[H"); return true;
                case EditorKey::End: writeTerminalInput("\x1b[F"); return true;
                case EditorKey::Delete: writeTerminalInput("\x1b[3~"); return true;
                default: break;
            }
#endif
            for (unsigned char character : event.text)
                if (character >= 32 && character != 127) {
                    terminalInput.push_back(char(character));
#ifndef _WIN32
                    writeTerminalInput(std::string(1, char(character)));
#endif
                }
        }
        return true;
    }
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
        dirty = true;
        return true;
    }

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
    if (singleLineEdit && !lineWrap && !hadSelection && !commentStateMayChange && cursorLine == previousLine &&
        horizontalScroll == previousHorizontalScroll && scroll <= caretVisualRow &&
        caretVisualRow < scroll + size_t(visibleRows()))
        partialRedrawLine = int(cursorLine);
    dirty = true;
    return true;
}

bool Editor::hasSelection() const {
    return selectionActive && (selectionAnchorLine != cursorLine || selectionAnchorColumn != cursorColumn);
}

void Editor::copyTerminalSelection() {
    if (!terminalSelectionActive) return;
    size_t startLine = terminalSelectionAnchorLine;
    size_t startColumn = terminalSelectionAnchorColumn;
    size_t endLine = terminalSelectionEndLine;
    size_t endColumn = terminalSelectionEndColumn;
    if (startLine > endLine || (startLine == endLine && startColumn > endColumn)) {
        std::swap(startLine, endLine);
        std::swap(startColumn, endColumn);
    }
    clipboardText.clear();
    size_t lineCount = terminalOutput.size();
#ifndef _WIN32
    if (terminalFocused || !terminalCurrentLine.empty()) ++lineCount;
#endif
    if (lineCount == 0) return;
    endLine = std::min(endLine, lineCount - 1);
    for (size_t row = startLine; row <= endLine; ++row) {
#ifdef _WIN32
        const std::string& line = terminalOutput[row];
#else
        const std::string& line = row < terminalOutput.size() ? terminalOutput[row] : terminalCurrentLine;
#endif
        size_t first = row == startLine ? std::min(startColumn, line.size()) : 0;
        size_t last = row == endLine ? std::min(endColumn, line.size()) : line.size();
        if (last < first) std::swap(first, last);
        clipboardText.append(line, first, last - first);
        if (row < endLine) clipboardText.push_back('\n');
    }
    publishClipboardText();
}

void Editor::updateTerminalSelection(int x, int y) {
    int outputTop = terminalOutputTop();
    int panelBottom = terminalOutputBottom();
    int rowHeight = std::max(1, uiLineHeight + scaleUi(3));
    int visible = std::max(0, (panelBottom - outputTop) / rowHeight);
    size_t lineCount = terminalLineCount();
    if (lineCount == 0 || visible == 0) return;
    size_t end = lineCount - std::min(terminalScroll, lineCount);
    size_t first = end > size_t(visible) ? end - size_t(visible) : 0;
    int row = std::clamp((y - outputTop) / rowHeight, 0, visible - 1);
    size_t lineIndex = std::min(first + size_t(row), lineCount - 1);
#ifdef _WIN32
    const std::string& line = terminalOutput[lineIndex];
#else
    const std::string& line = lineIndex < terminalOutput.size() ? terminalOutput[lineIndex] : terminalCurrentLine;
#endif
    int cursorX = x - (editorContentLeft() + scaleUi(12));
    size_t column = 0;
    int advance = 0;
    while (column < line.size()) {
        unsigned char character = static_cast<unsigned char>(line[column]);
        int glyphAdvance = character >= 32 ? uiGlyphs[std::min<int>(character, 127)].advance : 0;
        if (cursorX < advance + glyphAdvance / 2) break;
        advance += glyphAdvance;
        ++column;
    }
    if (draggingTerminalSelection) {
        terminalSelectionEndLine = lineIndex;
        terminalSelectionEndColumn = column;
        terminalSelectionActive = terminalSelectionAnchorLine != terminalSelectionEndLine ||
                                  terminalSelectionAnchorColumn != terminalSelectionEndColumn;
    }
    dirty = true;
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

void Editor::publishClipboardText() {
#ifdef _WIN32
    if (!OpenClipboard(window)) return;
    EmptyClipboard();
    int wideCount = MultiByteToWideChar(CP_UTF8, 0, clipboardText.c_str(), -1, nullptr, 0);
    if (wideCount > 0) {
        HGLOBAL data = GlobalAlloc(GMEM_MOVEABLE, size_t(wideCount) * sizeof(wchar_t));
        if (data) {
            wchar_t* wideText = static_cast<wchar_t*>(GlobalLock(data));
            if (wideText) {
                MultiByteToWideChar(CP_UTF8, 0, clipboardText.c_str(), -1, wideText, wideCount);
                GlobalUnlock(data);
                if (!SetClipboardData(CF_UNICODETEXT, data)) GlobalFree(data);
            } else GlobalFree(data);
        }
    }
    CloseClipboard();
#else
    XSetSelectionOwner(display, clipboardAtom, window, CurrentTime);
    XFlush(display);
#endif
}

void Editor::pasteClipboard() {
#ifdef _WIN32
    if (!OpenClipboard(window)) return;
    HANDLE data = GetClipboardData(CF_UNICODETEXT);
    if (data) {
        const wchar_t* wideText = static_cast<const wchar_t*>(GlobalLock(data));
        if (wideText) {
            int byteCount = WideCharToMultiByte(CP_UTF8, 0, wideText, -1, nullptr, 0, nullptr, nullptr);
            if (byteCount > 1) {
                std::string text(size_t(byteCount), '\0');
                WideCharToMultiByte(CP_UTF8, 0, wideText, -1, text.data(), byteCount, nullptr, nullptr);
                text.resize(size_t(byteCount - 1));
                if (clipboardPasteToTerminal) {
#ifndef _WIN32
                    writeTerminalInput(text);
#else
                    terminalInput += text;
#endif
                } else {
                    insertText(text);
                    ensureCaretVerticallyVisible();
                }
                dirty = true;
            }
            GlobalUnlock(data);
        }
    }
    CloseClipboard();
    clipboardPasteToTerminal = false;
#else
    awaitingClipboard = true;
    clipboardFallback = false;
    XConvertSelection(display, clipboardAtom, utf8Atom, clipboardProperty, window, CurrentTime);
    XFlush(display);
#endif
}

#ifndef _WIN32
void Editor::handleSelectionEvent(XEvent& event) {
    if (event.type == SelectionRequest) {
        XSelectionRequestEvent& request = event.xselectionrequest;
        XEvent response{};
        response.xselection.type = SelectionNotify;
        response.xselection.display = request.display;
        response.xselection.requestor = request.requestor;
        response.xselection.selection = request.selection;
        response.xselection.target = request.target;
        response.xselection.time = request.time;
        response.xselection.property = None;
        Atom property = request.property == None ? request.target : request.property;
        if (request.selection == clipboardAtom && request.target == targetsAtom) {
            Atom targets[] = {targetsAtom, utf8Atom, XA_STRING};
            XChangeProperty(display, request.requestor, property, XA_ATOM, 32, PropModeReplace,
                            reinterpret_cast<unsigned char*>(targets), 3);
            response.xselection.property = property;
        } else if (request.selection == clipboardAtom &&
                   (request.target == utf8Atom || request.target == XA_STRING)) {
            XChangeProperty(display, request.requestor, property, request.target, 8, PropModeReplace,
                            reinterpret_cast<const unsigned char*>(clipboardText.data()),
                            int(clipboardText.size()));
            response.xselection.property = property;
        }
        XSendEvent(display, request.requestor, False, 0, &response);
        XFlush(display);
    } else if (event.type == SelectionNotify && awaitingClipboard) {
        if (event.xselection.property == None) {
            if (!clipboardFallback) {
                clipboardFallback = true;
                XConvertSelection(display, clipboardAtom, XA_STRING, clipboardProperty, window, CurrentTime);
                XFlush(display);
            } else {
                awaitingClipboard = false;
                clipboardPasteToTerminal = false;
            }
            return;
        }
        Atom actualType = None;
        int actualFormat = 0;
        unsigned long itemCount = 0, bytesAfter = 0;
        unsigned char* data = nullptr;
        int status = XGetWindowProperty(display, window, clipboardProperty, 0, 1L << 20, True,
                                        AnyPropertyType, &actualType, &actualFormat,
                                        &itemCount, &bytesAfter, &data);
        if (status == Success && data && actualFormat == 8 && itemCount > 0) {
            std::string text(reinterpret_cast<char*>(data), itemCount);
            if (clipboardPasteToTerminal) writeTerminalInput(text);
            else insertText(text);
        }
        if (data) XFree(data);
        awaitingClipboard = false;
        if (!clipboardPasteToTerminal) {
            ensureCaretVerticallyVisible();
        }
        clipboardPasteToTerminal = false;
        dirty = true;
    }
}
#endif

void Editor::changeFontSize(int requested) {
    int next = std::clamp(requested, 10, 64);
    if (next == fontSize) return;
    fontSize = next;
    horizontalExtentDirty = true;
    if (x11Only) {
        if (softwareReady && !buildGlyphCache(fontSize, glyphs, false, &ascent, &lineHeight)) {
            std::fprintf(stderr, "Could not rebuild glyph cache at %d px\n", fontSize);
            return;
        }
    }
#if EDITOR_ENABLE_OPENGL
    else if (glReady) {
#ifdef _WIN32
        wglMakeCurrent(deviceContext, context);
#else
        glXMakeCurrent(display, window, context);
#endif
        if (!buildGlyphCache(fontSize, glyphs, false, &ascent, &lineHeight)) {
            std::fprintf(stderr, "Could not rebuild glyph cache at %d px\n", fontSize);
            return;
        }
    }
#endif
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
    bool rebuilt = true;
    if (x11Only && softwareReady)
        rebuilt = buildGlyphCache(uiFontSize, uiGlyphs, true, &uiAscent, &uiLineHeight);
#if EDITOR_ENABLE_OPENGL
    else if (!x11Only && glReady) {
#ifdef _WIN32
        wglMakeCurrent(deviceContext, context);
#else
        glXMakeCurrent(display, window, context);
#endif
        rebuilt = buildGlyphCache(uiFontSize, uiGlyphs, true, &uiAscent, &uiLineHeight);
    }
#endif
    if (!rebuilt) {
        uiFontSize = previous;
        std::fprintf(stderr, "Could not rebuild UI glyph cache at %d px\n", next);
        return;
    }
    dirty = true;
    savePreferences();
}

bool Editor::handleModalKey(EditorKey key, const std::string& text) {
    dirty = true;
    if (key == EditorKey::Escape) {
        mode = Mode::Normal;
        return true;
    }
    if (mode == Mode::FileDialog) {
        if (key == EditorKey::Backspace) navigateFileDialog(fileDialogPath.parent_path());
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
    dirty = true;
    if (row != 0 && row != 4 && row != 5) savePreferences();
}

void Editor::handleModalClick(const EditorPointerEvent& event) {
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
        } else if (event.y >= listTop && event.y < top + dialogHeight - scaleUi(52)) {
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

void Editor::captureActiveTab() {
    if (activeTab >= tabs.size()) return;
    DocumentTab& tab = tabs[activeTab];
    tab.filePath = filePath;
    tab.lines = lines;
    tab.cursorLine = cursorLine;
    tab.cursorColumn = cursorColumn;
    tab.scroll = scroll;
    tab.horizontalScroll = horizontalScroll;
    tab.selectionAnchorLine = selectionAnchorLine;
    tab.selectionAnchorColumn = selectionAnchorColumn;
    tab.selectionActive = selectionActive;
}

void Editor::adjustTabScroll() {
    if (tabs.empty()) {
        tabScroll = 0;
        return;
    }
    size_t visible = visibleTabCount();
    size_t maxScroll = tabs.size() > visible ? tabs.size() - visible : 0;
    tabScroll = std::min(tabScroll, maxScroll);
    if (activeTab < tabScroll) tabScroll = activeTab;
    else if (activeTab >= tabScroll + visible) tabScroll = activeTab - visible + 1;
}

void Editor::restoreTab(size_t index) {
    if (index >= tabs.size()) return;
    if (activeTab != index) captureActiveTab();
    activeTab = index;
    const DocumentTab& tab = tabs[index];
    filePath = tab.filePath;
    lines = tab.lines.empty() ? std::vector<std::string>{""} : tab.lines;
    cursorLine = std::min(tab.cursorLine, lines.size() - 1);
    cursorColumn = std::min(tab.cursorColumn, lines[cursorLine].size());
    scroll = std::min(tab.scroll, maxScroll());
    horizontalScroll = tab.horizontalScroll;
    selectionAnchorLine = std::min(tab.selectionAnchorLine, lines.size() - 1);
    selectionAnchorColumn = std::min(tab.selectionAnchorColumn, lines[selectionAnchorLine].size());
    selectionActive = tab.selectionActive;
    terminalFocused = false;
    horizontalExtentDirty = true;
    title = filePath.empty() ? "Lazy Text Editor" : "Lazy Text Editor - " + filePath;
    adjustTabScroll();
    updateWindowTitle();
    dirty = true;
}

void Editor::closeTab(size_t index) {
    if (index >= tabs.size()) return;
    hoveredTabClose = -1;
    captureActiveTab();
    tabs.erase(tabs.begin() + index);
    if (tabs.empty()) {
        DocumentTab blankTab;
        blankTab.lines.emplace_back("");
        tabs.push_back(std::move(blankTab));
        activeTab = 0;
    } else if (index < activeTab) {
        --activeTab;
    } else if (index == activeTab) {
        activeTab = std::min(index, tabs.size() - 1);
    }
    restoreTab(activeTab);
}

bool Editor::openDocument(const std::string& path) {
    if (path.empty()) return false;
    std::error_code error;
    std::filesystem::path target = std::filesystem::u8path(path);
    if (target.is_relative()) target = std::filesystem::absolute(target, error);
    if (!error) target = target.lexically_normal();
    const std::string normalizedPath = target.u8string();
    auto keyFor = [](const std::string& value) {
        std::error_code pathError;
        std::filesystem::path candidate = std::filesystem::u8path(value);
        if (candidate.is_relative()) candidate = std::filesystem::absolute(candidate, pathError);
        return (pathError ? candidate : candidate.lexically_normal()).u8string();
    };
    captureActiveTab();
    for (size_t index = 0; index < tabs.size(); ++index) {
        if (!tabs[index].filePath.empty() && keyFor(tabs[index].filePath) == normalizedPath) {
            restoreTab(index);
            return true;
        }
    }

    bool replaceBlank = tabs.size() == 1 && tabs[0].filePath.empty() &&
                        tabs[0].lines.size() == 1 && tabs[0].lines[0].empty();
    const std::string previousPath = filePath;
    const std::vector<std::string> previousLines = lines;
    filePath = normalizedPath;
    if (!loadFile()) {
        filePath = previousPath;
        lines = previousLines;
        return false;
    }
    cursorLine = cursorColumn = scroll = 0;
    horizontalScroll = 0;
    selectionAnchorLine = selectionAnchorColumn = 0;
    selectionActive = false;
    terminalFocused = false;
    DocumentTab tab;
    tab.filePath = filePath;
    tab.lines = lines;
    if (replaceBlank) tabs[activeTab] = std::move(tab);
    else {
        tabs.push_back(std::move(tab));
        activeTab = tabs.size() - 1;
    }
    title = "Lazy Text Editor - " + filePath;
    explorerScroll = 0;
    refreshExplorer();
    adjustTabScroll();
    updateWindowTitle();
    savePreferences();
    dirty = true;
    return true;
}

bool Editor::setWorkspaceFolder(const std::string& path) {
    if (path.empty()) return false;
    std::error_code error;
    std::filesystem::path selected = std::filesystem::u8path(path);
    if (selected.is_relative()) selected = std::filesystem::absolute(selected, error);
    if (error || !std::filesystem::is_directory(selected, error) || error) return false;
    std::filesystem::path canonical = std::filesystem::weakly_canonical(selected, error);
    workspaceRoot = error ? selected.lexically_normal() : std::move(canonical);
    expandedExplorerFolders.clear();
    explorerScroll = 0;
    refreshExplorer();
    savePreferences();
    dirty = true;
    return true;
}

void Editor::openFolder() {
    if (internalFileDialog) { startFileDialog(true); return; }
#ifdef _WIN32
    BROWSEINFOW browse{};
    browse.hwndOwner = window;
    browse.lpszTitle = L"Select a workspace folder";
    browse.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE;
    PIDLIST_ABSOLUTE selected = SHBrowseForFolderW(&browse);
    if (selected) {
        wchar_t widePath[MAX_PATH]{};
        if (SHGetPathFromIDListW(selected, widePath)) {
            int count = WideCharToMultiByte(CP_UTF8, 0, widePath, -1, nullptr, 0, nullptr, nullptr);
            if (count > 1) {
                std::string path(size_t(count), '\0');
                if (WideCharToMultiByte(CP_UTF8, 0, widePath, -1, path.data(), count, nullptr, nullptr)) {
                    path.resize(size_t(count - 1));
                    setWorkspaceFolder(path);
                }
            }
        }
        CoTaskMemFree(selected);
    }
#else
    static const char* commands[] = {
        "zenity --file-selection --directory --title='Open Folder' 2>/dev/null",
        "kdialog --getexistingdirectory \"$HOME\" 2>/dev/null",
    };
    bool available = false;
    for (const char* command : commands) {
        FILE* pipe = popen(command, "r");
        if (!pipe) continue;
        char buffer[512];
        std::string path;
        while (std::fgets(buffer, sizeof(buffer), pipe)) path += buffer;
        int status = pclose(pipe);
        if (WIFEXITED(status) && WEXITSTATUS(status) == 127) continue;
        available = true;
        while (!path.empty() && (path.back() == '\n' || path.back() == '\r')) path.pop_back();
        if (WIFEXITED(status) && WEXITSTATUS(status) == 0 && !path.empty()) setWorkspaceFolder(path);
        break;
    }
    if (!available) {
        startFileDialog(true);
    }
#endif
    dirty = true;
}

void Editor::refreshExplorer() {
    explorerItems.clear();
    if (workspaceRoot.empty()) return;
    std::function<void(const std::filesystem::path&, int)> appendChildren;
    appendChildren = [&](const std::filesystem::path& directory, int depth) {
        std::vector<std::filesystem::directory_entry> entries;
        std::error_code error;
        std::filesystem::directory_iterator entry(directory,
            std::filesystem::directory_options::skip_permission_denied, error);
        const std::filesystem::directory_iterator end;
        while (!error && entry != end) {
            std::error_code entryError;
            if (!entry->is_symlink(entryError) && !entryError) entries.push_back(*entry);
            entry.increment(error);
        }
        std::sort(entries.begin(), entries.end(), [](const auto& left, const auto& right) {
            std::error_code leftError, rightError;
            bool leftDirectory = left.is_directory(leftError);
            bool rightDirectory = right.is_directory(rightError);
            if (leftDirectory != rightDirectory) return leftDirectory;
            return left.path().filename().u8string() < right.path().filename().u8string();
        });
        for (const auto& child : entries) {
            std::error_code childError;
            bool directoryChild = child.is_directory(childError);
            if (childError) continue;
            explorerItems.push_back({child.path(), depth, directoryChild});
            std::string key = child.path().lexically_normal().u8string();
            if (directoryChild && expandedExplorerFolders.count(key)) appendChildren(child.path(), depth + 1);
        }
    };
    appendChildren(workspaceRoot, 0);
    explorerScroll = std::min(explorerScroll, maxExplorerScroll());
}

void Editor::activateExplorerEntry(int row) {
    size_t index = explorerScroll + size_t(row);
    if (index >= explorerItems.size()) return;
    const ExplorerItem item = explorerItems[index];
    if (item.directory) {
        std::string key = item.path.lexically_normal().u8string();
        if (expandedExplorerFolders.erase(key) == 0) expandedExplorerFolders.insert(std::move(key));
        refreshExplorer();
        return;
    }
    openDocument(item.path.u8string());
}

void Editor::runTerminalCommand() {
    std::string command = terminalInput;
    terminalInput.clear();
    terminalScroll = 0;
#ifdef _WIN32
    if (command.empty()) return;
    terminalOutput.push_back("> " + command);
    std::string shellCommand = "cd /d \"" + workspaceRoot.u8string() + "\" && " + command + " 2>&1";
    FILE* pipe = _popen(shellCommand.c_str(), "r");
    if (!pipe) {
        terminalOutput.emplace_back("Unable to start command");
    } else {
        char buffer[512];
        while (std::fgets(buffer, sizeof(buffer), pipe)) {
            std::string output(buffer);
            while (!output.empty() && (output.back() == '\n' || output.back() == '\r')) output.pop_back();
            if (output.size() > 120) output.resize(120);
            terminalOutput.push_back(std::move(output));
        }
        int status = _pclose(pipe);
        terminalOutput.push_back("[exit " + std::to_string(status) + "]");
    }
#else
    if (!startTerminalShell()) terminalOutput.emplace_back("Unable to start Bash");
    writeTerminalInput("\n");
#endif
    if (terminalOutput.size() > 100)
        terminalOutput.erase(terminalOutput.begin(), terminalOutput.begin() + (terminalOutput.size() - 100));
    terminalFocused = true;
}

#ifndef _WIN32
bool Editor::startTerminalShell() {
    if (terminalMasterFd >= 0) return true;
    int master = posix_openpt(O_RDWR | O_NOCTTY | O_NONBLOCK | O_CLOEXEC);
    if (master < 0 || grantpt(master) != 0 || unlockpt(master) != 0) {
        if (master >= 0) close(master);
        return false;
    }
    char* slaveName = ptsname(master);
    if (!slaveName) {
        close(master);
        return false;
    }
    winsize initialSize{};
    initialSize.ws_row = static_cast<unsigned short>(std::clamp(terminalVisibleRows(), 1, 200));
    initialSize.ws_col = static_cast<unsigned short>(terminalColumns());
    if (ioctl(master, TIOCSWINSZ, &initialSize) != 0) {
        close(master);
        return false;
    }
    pid_t child = fork();
    if (child < 0) {
        close(master);
        return false;
    }
    if (child == 0) {
        setsid();
        int slave = open(slaveName, O_RDWR);
        if (slave < 0 || ioctl(slave, TIOCSCTTY, 0) != 0) _exit(127);
        dup2(slave, STDIN_FILENO);
        dup2(slave, STDOUT_FILENO);
        dup2(slave, STDERR_FILENO);
        if (slave > STDERR_FILENO) close(slave);
        close(master);
        if (!workspaceRoot.empty()) chdir(workspaceRoot.c_str());
        setenv("TERM", "xterm-256color", 1);
        setenv("COLORTERM", "truecolor", 1);
        execlp("bash", "bash", "-i", static_cast<char*>(nullptr));
        _exit(127);
    }
    terminalMasterFd = master;
    terminalShellPid = int(child);
    resizeTerminal();
    return true;
}

void Editor::resizeTerminal() {
    if (terminalMasterFd < 0) return;
    const unsigned short rows = static_cast<unsigned short>(std::clamp(terminalVisibleRows(), 1, 200));
    const unsigned short columns = static_cast<unsigned short>(terminalColumns());
    winsize size{};
    size.ws_row = rows;
    size.ws_col = columns;
    if (ioctl(terminalMasterFd, TIOCSWINSZ, &size) == 0) {
        if (terminalScreenMode) enterTerminalScreen();
    }
}

void Editor::enterTerminalScreen() {
    const size_t rows = size_t(std::clamp(terminalVisibleRows(), 1, 200));
    const size_t columns = size_t(terminalColumns());
    const bool importOutput = terminalScreen.empty() && !terminalAlternateScreen;
    if (rows == size_t(terminalScreenRows) && columns == size_t(terminalScreenColumns) &&
        terminalScreen.size() == rows && !terminalScreen.empty() && terminalScreen.front().size() == columns) return;
    terminalScreenRows = int(rows);
    terminalScreenColumns = int(columns);
    terminalScreen.resize(rows);
    terminalScreenColors.resize(rows);
    for (size_t row = 0; row < rows; ++row) {
        terminalScreen[row].resize(columns, ' ');
        terminalScreenColors[row].resize(columns, 256);
    }
    terminalCursorRow = std::min(terminalCursorRow, rows - 1);
    terminalCursorColumn = std::min(terminalCursorColumn, columns - 1);
    terminalScrollTop = 0;
    terminalScrollBottom = rows - 1;
    terminalWrapPending = false;
    if (importOutput) {
        std::codecvt_utf8<char32_t> converter;
        const size_t count = terminalOutput.size() + 1;
        const size_t first = count > rows ? count - rows : 0;
        for (size_t index = first; index < count; ++index) {
            const auto& text = index == terminalOutput.size() ? terminalCurrentLine : terminalOutput[index];
            const auto* colors = index == terminalOutput.size() ? &terminalCurrentColors
                : (index < terminalOutputColors.size() ? &terminalOutputColors[index] : nullptr);
            std::u32string decoded(text.size(), U' ');
            std::mbstate_t conversionState{};
            const char* nextByte = text.data();
            char32_t* nextCodepoint = decoded.data();
            const auto result = converter.in(conversionState, text.data(), text.data() + text.size(), nextByte,
                decoded.data(), decoded.data() + decoded.size(), nextCodepoint);
            decoded.resize(size_t(nextCodepoint - decoded.data()));
            if (result == std::codecvt_base::error || result == std::codecvt_base::partial)
                decoded.push_back(U'\ufffd');
            size_t byteOffset = 0;
            for (size_t column = 0; column < std::min(columns, decoded.size()); ++column) {
                terminalScreen[index - first][column] = decoded[column];
                if (colors && byteOffset < colors->size())
                    terminalScreenColors[index - first][column] = (*colors)[byteOffset];
                const char32_t codepoint = decoded[column];
                byteOffset += codepoint < 0x80 ? 1 : (codepoint < 0x800 ? 2 : (codepoint < 0x10000 ? 3 : 4));
            }
            if (index == terminalOutput.size()) terminalCursorColumn = std::min(columns - 1, decoded.size());
        }
        terminalCursorRow = count - first - 1;
    }
}

void Editor::scrollTerminalScreen(int lines) {
    if (terminalScreen.empty() || lines == 0) return;
    const size_t top = std::min(terminalScrollTop, terminalScreen.size() - 1);
    const size_t bottom = std::min(terminalScrollBottom, terminalScreen.size() - 1);
    if (top > bottom) return;
    const size_t count = std::min<size_t>(size_t(std::abs(lines)), bottom - top + 1);
    if (lines > 0) {
        for (size_t row = top; row + count <= bottom; ++row) {
            terminalScreen[row] = std::move(terminalScreen[row + count]);
            terminalScreenColors[row] = std::move(terminalScreenColors[row + count]);
        }
        for (size_t row = bottom + 1 - count; row <= bottom; ++row) {
            terminalScreen[row].assign(size_t(terminalScreenColumns), ' ');
            terminalScreenColors[row].assign(size_t(terminalScreenColumns), 256);
        }
    } else {
        for (size_t row = bottom + 1 - count; row > top; --row) {
            terminalScreen[row + count - 1] = std::move(terminalScreen[row - 1]);
            terminalScreenColors[row + count - 1] = std::move(terminalScreenColors[row - 1]);
        }
        for (size_t row = top; row < top + count; ++row) {
            terminalScreen[row].assign(size_t(terminalScreenColumns), ' ');
            terminalScreenColors[row].assign(size_t(terminalScreenColumns), 256);
        }
    }
}

void Editor::writeTerminalCharacter(unsigned char character) {
    if (!terminalScreenMode || character < 128) {
        terminalUtf8Remaining = 0;
        writeTerminalCodepoint(character);
        return;
    }
    if (terminalUtf8Remaining && (character & 0xc0) == 0x80) {
        terminalUtf8Codepoint = (terminalUtf8Codepoint << 6) | (character & 0x3f);
        if (--terminalUtf8Remaining == 0)
            writeTerminalCodepoint(terminalUtf8Codepoint >= terminalUtf8Minimum && terminalUtf8Codepoint <= 0x10ffff &&
                !(terminalUtf8Codepoint >= 0xd800 && terminalUtf8Codepoint <= 0xdfff)
                    ? terminalUtf8Codepoint : U'\ufffd');
    } else if (character >= 0xc2 && character <= 0xf4) {
        terminalUtf8Remaining = character < 0xe0 ? 1 : (character < 0xf0 ? 2 : 3);
        terminalUtf8Minimum = terminalUtf8Remaining == 1 ? 0x80 : (terminalUtf8Remaining == 2 ? 0x800 : 0x10000);
        terminalUtf8Codepoint = character & (terminalUtf8Remaining == 1 ? 0x1f :
            (terminalUtf8Remaining == 2 ? 0x0f : 0x07));
    } else {
        terminalUtf8Remaining = 0;
        writeTerminalCodepoint(U'\ufffd');
    }
}

void Editor::writeTerminalCodepoint(char32_t character) {
    if (terminalScreenMode) {
        enterTerminalScreen();
        if (character < 32 || character == 0x7f) terminalWrapPending = false;
        if (character == '\r') terminalCursorColumn = 0;
        else if (character == '\n') {
            if (terminalCursorRow == terminalScrollBottom) scrollTerminalScreen(1);
            else if (terminalCursorRow < size_t(terminalScreenRows - 1)) ++terminalCursorRow;
        } else if (character == '\b' || character == 0x7f) {
            if (terminalCursorColumn > 0) --terminalCursorColumn;
        } else if (character == '\t') {
            terminalCursorColumn = std::min(size_t(terminalScreenColumns - 1),
                (terminalCursorColumn + 8) & ~size_t(7));
        } else if (character >= 32) {
            if (terminalWrapPending) {
                terminalCursorColumn = 0;
                if (terminalCursorRow == terminalScrollBottom) scrollTerminalScreen(1);
                else if (terminalCursorRow < size_t(terminalScreenRows - 1)) ++terminalCursorRow;
                terminalWrapPending = false;
            }
            terminalScreen[terminalCursorRow][terminalCursorColumn] = character;
            terminalScreenColors[terminalCursorRow][terminalCursorColumn] = terminalForeground;
            if (terminalCursorColumn + 1 >= size_t(terminalScreenColumns)) {
                terminalWrapPending = terminalAutoWrap;
            } else ++terminalCursorColumn;
        }
        return;
    }
    if (character == '\r') {
        terminalCarriageReturn = true;
    } else if (character == '\n') {
        terminalCarriageReturn = false;
        terminalOutput.push_back(std::move(terminalCurrentLine));
        terminalCurrentLine.clear();
        terminalOutputColors.push_back(std::move(terminalCurrentColors));
        terminalCurrentColors.clear();
    } else {
        if (terminalCarriageReturn) {
            terminalCurrentLine.clear();
            terminalCurrentColors.clear();
            terminalCarriageReturn = false;
        }
        if (character == '\b' || character == 0x7f) {
            if (!terminalCurrentLine.empty()) {
                terminalCurrentLine.pop_back();
                terminalCurrentColors.pop_back();
            }
        } else if (character == '\t' || character >= 32) {
            terminalCurrentLine.push_back(char(character));
            terminalCurrentColors.push_back(terminalForeground);
        }
    }
}

void Editor::executeTerminalControl(char command) {
    std::string sequence = terminalEscapeSequence;
    bool privateMode = !sequence.empty() && sequence.front() == '?';
    if (privateMode) sequence.erase(sequence.begin());
    std::vector<int> parameters;
    std::stringstream parser(sequence);
    std::string parameter;
    while (std::getline(parser, parameter, ';'))
        parameters.push_back(parameter.empty() ? 0 : std::atoi(parameter.c_str()));
    auto parameterAt = [&](size_t index, int fallback = 1) {
        return index < parameters.size() && parameters[index] != 0 ? parameters[index] : fallback;
    };
    if (command != 'm') terminalWrapPending = false;
    if (command == 'n' && !privateMode) {
        if (parameterAt(0, 0) == 5) terminalPendingInput += "\033[0n";
        if (parameterAt(0, 0) == 6) {
            const size_t row = terminalScreenMode ? terminalCursorRow
                : std::min(terminalOutput.size(), size_t(std::max(1, terminalVisibleRows()) - 1));
            const size_t column = terminalScreenMode ? terminalCursorColumn : terminalCurrentLine.size();
            terminalPendingInput += "\033[" + std::to_string(row + 1) + ";" +
                std::to_string(std::min(column, size_t(terminalColumns() - 1)) + 1) + "R";
        }
        return;
    }
    if (command == 'c') {
        terminalPendingInput += sequence.empty() || sequence == "0" ? "\033[?1;2c" : "";
        return;
    }
    if (command == 't' && parameterAt(0, 0) == 18) {
        terminalPendingInput += "\033[8;" + std::to_string(std::clamp(terminalVisibleRows(), 1, 200)) +
            ";" + std::to_string(terminalColumns()) + "t";
        return;
    }
    if (privateMode && (command == 'h' || command == 'l')) {
        const bool enabled = command == 'h';
        for (int mode : parameters) {
            if (mode == 1049 || mode == 1047) {
                terminalAlternateScreen = enabled;
                terminalScreenMode = enabled;
                if (enabled) {
                    terminalScreen.clear();
                    terminalScreenColors.clear();
                    terminalScroll = 0;
                    terminalCursorRow = terminalCursorColumn = 0;
                    enterTerminalScreen();
                    for (auto& row : terminalScreen) std::fill(row.begin(), row.end(), ' ');
                } else {
                    terminalScreen.clear();
                    terminalScreenColors.clear();
                }
            } else if (mode == 25) terminalCursorVisible = enabled;
            else if (mode == 7) terminalAutoWrap = enabled;
        }
        return;
    }
    if (command == 'm') {
        if (parameters.empty()) terminalForeground = 256;
        for (size_t index = 0; index < parameters.size(); ++index) {
            int code = parameters[index];
            if (code == 0 || code == 39) terminalForeground = 256;
            else if (code >= 30 && code <= 37) terminalForeground = static_cast<unsigned short>(code - 30);
            else if (code >= 90 && code <= 97) terminalForeground = static_cast<unsigned short>(code - 90 + 8);
            else if (code == 38 && index + 2 < parameters.size() && parameters[index + 1] == 5) {
                terminalForeground = static_cast<unsigned short>(std::clamp(parameters[index + 2], 0, 255));
                index += 2;
            } else if (code == 38 && index + 4 < parameters.size() && parameters[index + 1] == 2) {
                const int red = std::clamp(parameters[index + 2], 0, 255);
                const int green = std::clamp(parameters[index + 3], 0, 255);
                const int blue = std::clamp(parameters[index + 4], 0, 255);
                static constexpr int levels[] = {0, 95, 135, 175, 215, 255};
                auto nearestLevel = [&](int value) {
                    int best = 0;
                    for (int level = 1; level < 6; ++level)
                        if (std::abs(levels[level] - value) < std::abs(levels[best] - value)) best = level;
                    return best;
                };
                terminalForeground = static_cast<unsigned short>(16 + 36 * nearestLevel(red) +
                    6 * nearestLevel(green) + nearestLevel(blue));
                index += 4;
            }
        }
        return;
    }
    if (command == 'H' || command == 'f') {
        enterTerminalScreen();
        terminalScreenMode = true;
        terminalCursorRow = size_t(std::clamp(parameterAt(0) - 1, 0, terminalScreenRows - 1));
        terminalCursorColumn = size_t(std::clamp(parameterAt(1) - 1, 0, terminalScreenColumns - 1));
    } else if (command == 'A' || command == 'B' || command == 'C' || command == 'D' ||
               command == 'G' || command == 'd' || command == 'E' || command == 'F') {
        enterTerminalScreen();
        terminalScreenMode = true;
        int amount = parameterAt(0);
        if (command == 'A' || command == 'F') terminalCursorRow = size_t(std::max(0, int(terminalCursorRow) - amount));
        if (command == 'B' || command == 'E') terminalCursorRow = std::min(size_t(terminalScreenRows - 1), terminalCursorRow + size_t(amount));
        if (command == 'C') terminalCursorColumn = std::min(size_t(terminalScreenColumns - 1), terminalCursorColumn + size_t(amount));
        if (command == 'D') terminalCursorColumn = size_t(std::max(0, int(terminalCursorColumn) - amount));
        if (command == 'G') terminalCursorColumn = size_t(std::clamp(amount - 1, 0, terminalScreenColumns - 1));
        if (command == 'd') terminalCursorRow = size_t(std::clamp(amount - 1, 0, terminalScreenRows - 1));
        if (command == 'E' || command == 'F') terminalCursorColumn = 0;
    } else if (command == 'J' || command == 'K') {
        if (command == 'K' && !terminalScreenMode) return;
        enterTerminalScreen();
        terminalScreenMode = true;
        int mode = parameterAt(0, 0);
        size_t rowBegin = command == 'J' && mode == 1 ? 0 : terminalCursorRow;
        size_t rowEnd = command == 'J' && mode == 0 ? size_t(terminalScreenRows - 1) : terminalCursorRow;
        for (size_t row = rowBegin; row <= rowEnd; ++row) {
            size_t begin = command == 'J' ? (row == terminalCursorRow && mode == 0 ? terminalCursorColumn : 0)
                                           : (row == terminalCursorRow && mode == 1 ? 0 : terminalCursorColumn);
            size_t end = command == 'J' ? (row == terminalCursorRow && mode == 1
                                             ? terminalCursorColumn + 1 : size_t(terminalScreenColumns))
                                         : (row == terminalCursorRow && mode == 0 ? size_t(terminalScreenColumns) : terminalCursorColumn + 1);
            if (mode == 2 || mode == 3) { begin = 0; end = size_t(terminalScreenColumns); }
            end = std::min(end, size_t(terminalScreenColumns));
            for (size_t column = begin; column < end; ++column) {
                terminalScreen[row][column] = ' ';
                terminalScreenColors[row][column] = 256;
            }
        }
        if (command == 'J' && (mode == 2 || mode == 3)) {
            for (size_t row = 0; row < terminalScreen.size(); ++row) {
                std::fill(terminalScreen[row].begin(), terminalScreen[row].end(), ' ');
                std::fill(terminalScreenColors[row].begin(), terminalScreenColors[row].end(), 256);
            }
            if (mode == 3) {
                terminalOutput.clear();
                terminalOutputColors.clear();
                terminalScroll = 0;
            }
        }
    } else if (command == 'S' || command == 'T') {
        if (!terminalScreenMode) return;
        scrollTerminalScreen(command == 'S' ? parameterAt(0) : -parameterAt(0));
    } else if (command == '@' || command == 'P' || command == 'X') {
        if (!terminalScreenMode) return;
        enterTerminalScreen();
        size_t count = std::min<size_t>(size_t(parameterAt(0)), size_t(terminalScreenColumns) - terminalCursorColumn);
        auto& row = terminalScreen[terminalCursorRow];
        auto& colors = terminalScreenColors[terminalCursorRow];
        if (command == '@') {
            for (size_t column = size_t(terminalScreenColumns) - count; column-- > terminalCursorColumn;) {
                row[column + count] = row[column];
                colors[column + count] = colors[column];
            }
        } else if (command == 'P') {
            for (size_t column = terminalCursorColumn; column + count < size_t(terminalScreenColumns); ++column) {
                row[column] = row[column + count];
                colors[column] = colors[column + count];
            }
        }
        const size_t clearBegin = command == '@' || command == 'X' ? terminalCursorColumn
            : size_t(terminalScreenColumns) - count;
        for (size_t column = clearBegin; column < clearBegin + count; ++column) {
            row[column] = ' ';
            colors[column] = 256;
        }
    } else if (command == 'L' || command == 'M') {
        if (!terminalScreenMode || terminalCursorRow < terminalScrollTop || terminalCursorRow > terminalScrollBottom) return;
        const size_t count = std::min<size_t>(size_t(parameterAt(0)), terminalScrollBottom - terminalCursorRow + 1);
        const size_t previousTop = terminalScrollTop;
        terminalScrollTop = terminalCursorRow;
        scrollTerminalScreen(command == 'L' ? -int(count) : int(count));
        terminalScrollTop = previousTop;
    } else if (command == 's') {
        terminalSavedCursorRow = terminalCursorRow;
        terminalSavedCursorColumn = terminalCursorColumn;
    } else if (command == 'u') {
        terminalCursorRow = std::min(terminalSavedCursorRow, size_t(std::max(0, terminalScreenRows - 1)));
        terminalCursorColumn = std::min(terminalSavedCursorColumn, size_t(std::max(0, terminalScreenColumns - 1)));
    } else if (command == 'r') {
        enterTerminalScreen();
        terminalScreenMode = true;
        terminalScrollTop = size_t(std::clamp(parameterAt(0) - 1, 0, terminalScreenRows - 1));
        terminalScrollBottom = size_t(std::clamp(parameterAt(1, terminalScreenRows) - 1,
                                                 int(terminalScrollTop), terminalScreenRows - 1));
        terminalCursorRow = terminalScrollTop;
        terminalCursorColumn = 0;
    }
}

void Editor::writeTerminalInput(const std::string& input) {
    if (!startTerminalShell()) {
        terminalOutput.emplace_back("Unable to start Bash");
        return;
    }
    terminalPendingInput += input;
    flushTerminalInput();
}

void Editor::flushTerminalInput() {
    size_t written = 0;
    while (terminalMasterFd >= 0 && written < terminalPendingInput.size()) {
        ssize_t result = write(terminalMasterFd, terminalPendingInput.data() + written,
                               terminalPendingInput.size() - written);
        if (result > 0) written += size_t(result);
        else if (result < 0 && errno == EINTR) continue;
        else break;
    }
    if (written > 0) terminalPendingInput.erase(0, written);
}

void Editor::pollTerminalOutput() {
    if (terminalMasterFd < 0) return;
    char buffer[1024];
    bool changed = false;
    for (;;) {
        ssize_t count = read(terminalMasterFd, buffer, sizeof(buffer));
        if (count < 0 && errno == EINTR) continue;
        if (count == 0 || (count < 0 && errno == EIO)) {
            close(terminalMasterFd);
            terminalMasterFd = -1;
            int status = 0;
            if (terminalShellPid > 0) {
                pid_t result = waitpid(pid_t(terminalShellPid), &status, WNOHANG);
                if (result == 0) {
                    kill(pid_t(terminalShellPid), SIGTERM);
                    while (waitpid(pid_t(terminalShellPid), &status, 0) < 0 && errno == EINTR) {}
                }
            }
            terminalShellPid = -1;
            changed = true;
            break;
        }
        if (count < 0) break;
        changed = true;
        for (ssize_t index = 0; index < count; ++index) {
            unsigned char character = static_cast<unsigned char>(buffer[index]);
            if (terminalEscapeState == 1) {
                if (character == '[') {
                    terminalEscapeSequence.clear();
                    terminalEscapeState = 2;
                }
                else if (character == ']') {
                    terminalEscapeSequence.clear();
                    terminalEscapeState = 3;
                } else if (character == '(' || character == ')' || character == '*' || character == '+') {
                    terminalEscapeState = 5;
                } else if (character == 'P' || character == '^' || character == '_') {
                    terminalEscapeState = 6;
                } else {
                    terminalEscapeState = 0;
                    terminalEscapeSequence.clear();
                    if (character == '7') executeTerminalControl('s');
                    else if (character == '8') executeTerminalControl('u');
                    else if (character == 'D' || character == 'E' || character == 'M') {
                        enterTerminalScreen();
                        terminalScreenMode = true;
                        if (character == 'M') {
                            if (terminalCursorRow == terminalScrollTop) scrollTerminalScreen(-1);
                            else if (terminalCursorRow > 0) --terminalCursorRow;
                        } else {
                            if (character == 'E') writeTerminalCharacter('\r');
                            writeTerminalCharacter('\n');
                        }
                    }
                }
                continue;
            }
            if (terminalEscapeState == 2) {
                if (character >= 0x40 && character <= 0x7e) {
                    executeTerminalControl(char(character));
                    terminalEscapeSequence.clear();
                    terminalEscapeState = 0;
                } else if (character >= 0x20 && character <= 0x3f) {
                    terminalEscapeSequence.push_back(char(character));
                }
                continue;
            }
            if (terminalEscapeState == 3) {
                if (character == '\a' || character == '\x1b') {
                    if (terminalEscapeSequence == "10;?" || terminalEscapeSequence == "11;?") {
                        terminalPendingInput += terminalEscapeSequence == "10;?"
                            ? "\033]10;rgb:afaf/baba/c4c4\033\\"
                            : "\033]11;rgb:1212/1414/1919\033\\";
                    }
                    terminalEscapeSequence.clear();
                    terminalEscapeState = character == '\a' ? 0 : 4;
                } else if (terminalEscapeSequence.size() < 4096) terminalEscapeSequence.push_back(char(character));
                continue;
            }
            if (terminalEscapeState == 4) {
                terminalEscapeState = character == '\\' ? 0 : 3;
                continue;
            }
            if (terminalEscapeState == 5) {
                terminalEscapeState = 0;
                continue;
            }
            if (terminalEscapeState == 6 || terminalEscapeState == 7) {
                terminalEscapeState = terminalEscapeState == 7 && character == '\\' ? 0
                    : (character == '\x1b' ? 7 : 6);
                continue;
            }
            if (character == '\x1b') {
                terminalEscapeState = 1;
            } else writeTerminalCharacter(character);
        }
    }
    flushTerminalInput();
    if (terminalOutput.size() > 100) {
        size_t excess = terminalOutput.size() - 100;
        terminalOutput.erase(terminalOutput.begin(), terminalOutput.begin() + (terminalOutput.size() - 100));
        if (terminalOutputColors.size() >= excess)
            terminalOutputColors.erase(terminalOutputColors.begin(), terminalOutputColors.begin() + excess);
    }
    if (changed) {
        terminalScroll = 0;
        dirty = true;
    }
}

void Editor::stopTerminalShell() {
    if (terminalMasterFd >= 0) {
        close(terminalMasterFd);
        terminalMasterFd = -1;
    }
    if (terminalShellPid > 0) {
        kill(pid_t(terminalShellPid), SIGHUP);
        int status = 0;
        while (waitpid(pid_t(terminalShellPid), &status, 0) < 0 && errno == EINTR) {}
        terminalShellPid = -1;
    }
}
#endif

void Editor::openFile() {
    if (internalFileDialog) { startFileDialog(false); return; }
#ifdef _WIN32
    wchar_t selectedPath[32768]{};
    if (!filePath.empty())
        MultiByteToWideChar(CP_UTF8, 0, filePath.c_str(), -1, selectedPath, int(std::size(selectedPath)));
    static wchar_t filter[] = L"Text files\0*.txt\0All files\0*.*\0\0";
    OPENFILENAMEW dialog{};
    dialog.lStructSize = sizeof(dialog);
    dialog.hwndOwner = window;
    dialog.lpstrFilter = filter;
    dialog.lpstrFile = selectedPath;
    dialog.nMaxFile = DWORD(std::size(selectedPath));
    dialog.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_HIDEREADONLY;
    if (GetOpenFileNameW(&dialog)) {
        int utf8Count = WideCharToMultiByte(CP_UTF8, 0, selectedPath, -1, nullptr, 0, nullptr, nullptr);
        if (utf8Count > 0) {
            std::string selectedUtf8(size_t(utf8Count), '\0');
            if (!WideCharToMultiByte(CP_UTF8, 0, selectedPath, -1, selectedUtf8.data(), utf8Count, nullptr, nullptr)) {
                dirty = true;
                return;
            }
            selectedUtf8.resize(size_t(utf8Count - 1));
            openDocument(selectedUtf8);
        }
    }
    dirty = true;
#else
    static const char* commands[] = {
        "zenity --file-selection --title=Open 2>/dev/null",
        "kdialog --getopenfilename \"$HOME\" 2>/dev/null",
    };
    bool picked = false, available = false;
    std::string path;
    for (const char* command : commands) {
        FILE* pipe = popen(command, "r");
        if (!pipe) continue;
        char chunk[512];
        std::string out;
        while (std::fgets(chunk, sizeof(chunk), pipe)) out += chunk;
        int status = pclose(pipe);
        if (WIFEXITED(status) && WEXITSTATUS(status) == 127) continue;
        available = true;
        while (!out.empty() && (out.back() == '\n' || out.back() == '\r')) out.pop_back();
        if (WEXITSTATUS(status) == 0 && !out.empty()) {
            path = out;
            picked = true;
        }
        break;
    }
    if (!available) {
        startFileDialog(false);
    } else if (picked) {
        openDocument(path);
    }
    dirty = true;
#endif
}

bool Editor::loadFile() {
    savePreferences();
#ifdef _WIN32
    std::ifstream file(std::filesystem::u8path(filePath), std::ios::binary);
    if (!file) return false;
    lines.clear();
    std::string line;
    while (std::getline(file, line)) {
        while (!line.empty() && line.back() == '\r') line.pop_back();
        lines.push_back(std::move(line));
    }
#else
    FILE* file = std::fopen(filePath.c_str(), "rb");
    if (!file) return false;
    lines.clear();
    char* buffer = nullptr;
    size_t capacity = 0;
    while (getline(&buffer, &capacity, file) != -1) {
        std::string line(buffer);
        while (!line.empty() && (line.back() == '\n' || line.back() == '\r')) line.pop_back();
        lines.push_back(std::move(line));
    }
    std::free(buffer);
    std::fclose(file);
#endif
    if (lines.empty()) lines.emplace_back();
    horizontalScroll = 0;
    horizontalExtentDirty = true;
    return true;
}

void Editor::saveFile() {
    if (filePath.empty()) filePath = "untitled.txt";
#ifdef _WIN32
    std::ofstream file(std::filesystem::u8path(filePath), std::ios::binary);
    if (!file) {
        std::fprintf(stderr, "Could not save %s\n", filePath.c_str());
        return;
    }
    for (const auto& line : lines) {
        file.write(line.data(), std::streamsize(line.size()));
        file.put('\n');
    }
    if (!file) {
        std::fprintf(stderr, "Could not save %s\n", filePath.c_str());
        return;
    }
#else
    FILE* file = std::fopen(filePath.c_str(), "wb");
    if (!file) {
        std::perror("save");
        return;
    }
    for (const auto& line : lines) std::fprintf(file, "%s\n", line.c_str());
    std::fclose(file);
#endif
    std::printf("Saved %s\n", filePath.c_str());
    title = "Lazy Text Editor - " + filePath;
    captureActiveTab();
    updateWindowTitle();
    refreshExplorer();
}
