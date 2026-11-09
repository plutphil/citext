#include "editor.h"

#ifndef _WIN32
#include <X11/Xatom.h>
#include <X11/cursorfont.h>
#include <sys/wait.h>
#endif
#ifdef _WIN32
#include <commdlg.h>
#include <objbase.h>
#include <shlobj.h>
#endif

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <functional>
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
    if (draggingSelection) return PointerCursor::Text;

    if (y < menuBarHeight()) {
        if (x < scaleUi(160)) return PointerCursor::Hand;
        return PointerCursor::Arrow;
    }
    if (menuOpen >= 0) {
        int menuX = scaleUi(menuOpen == 0 ? 8 : 72);
        int row = (y - menuBarHeight()) / menuItemHeightPx();
        int count = menuOpen == 0 ? 5 : 9;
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
    } else if (draggingExplorerSplitter) {
        int pixels = std::clamp(x, scaleUi(140), std::max(scaleUi(140), width / 2));
        explorerWidth = std::max(140, (pixels * 100 + uiZoomPercent / 2) / uiZoomPercent);
        dirty = true;
    } else if (draggingTerminalSplitter) {
        int pixels = std::clamp(explorerContentBottom() - y, scaleUi(80), std::max(scaleUi(80), height / 2));
        terminalHeight = std::max(80, (pixels * 100 + uiZoomPercent / 2) / uiZoomPercent);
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
            int count = menuOpen == 0 ? 5 : 9;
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
        draggingTerminalSplitter || draggingExplorerScrollbar) dirty = true;
    draggingScrollbar = false;
    draggingHorizontalScrollbar = false;
    draggingSelection = false;
    draggingExplorerSplitter = false;
    draggingTerminalSplitter = false;
    draggingExplorerScrollbar = false;
}

bool Editor::handleKey(const EditorKeyEvent& event) {
    int previousHorizontalScroll = horizontalScroll;
    caretVisible = true;
    nextBlink = Clock::now() + std::chrono::milliseconds(500);
    EditorKey key = event.key;
    bool control = event.control;
    bool shift = event.shift;
    bool alt = event.alt;
    if (control && key == static_cast<EditorKey>('Q')) return false;
    if (mode != Mode::Normal) return handleModalKey(key, event.text);
    if (terminalFocused) {
        dirty = true;
        if (key == EditorKey::Escape) {
            terminalFocused = false;
        } else if (key == EditorKey::Enter) {
            runTerminalCommand();
        } else if (key == EditorKey::Backspace) {
            if (!terminalInput.empty()) terminalInput.pop_back();
        } else {
            for (unsigned char character : event.text)
                if (character >= 32 && character < 127) terminalInput.push_back(char(character));
        }
        return true;
    }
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
        scroll = std::min(scroll, cursorLine);
        if (cursorLine >= scroll + size_t(visibleRows()))
            scroll = cursorLine - size_t(visibleRows()) + 1;
        ensureCaretHorizontallyVisible();
        dirty = true;
        return true;
    }

    size_t previousLine = cursorLine;
    size_t previousColumn = cursorColumn;
    bool hadSelection = hasSelection();
    std::string previousLineText = lines[cursorLine];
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
            if (cursorLine > 0) --cursorLine;
            cursorColumn = std::min(cursorColumn, lines[cursorLine].size());
            break;
        case EditorKey::Down:
            if (cursorLine + 1 < lines.size()) ++cursorLine;
            cursorColumn = std::min(cursorColumn, lines[cursorLine].size());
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
        scroll = std::min(scroll, cursorLine);
        if (cursorLine >= scroll + size_t(visibleRows()))
            scroll = cursorLine - size_t(visibleRows()) + 1;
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
    scroll = std::min(scroll, cursorLine);
    if (cursorLine >= scroll + size_t(visibleRows()))
        scroll = cursorLine - size_t(visibleRows()) + 1;
    ensureCaretHorizontallyVisible();
    bool commentStateMayChange = previousLineText.find("/*") != std::string::npos ||
                                 previousLineText.find("*/") != std::string::npos ||
                                 lines[cursorLine].find("/*") != std::string::npos ||
                                 lines[cursorLine].find("*/") != std::string::npos;
    if (singleLineEdit && !hadSelection && !commentStateMayChange && cursorLine == previousLine &&
        horizontalScroll == previousHorizontalScroll && scroll <= cursorLine &&
        cursorLine < scroll + size_t(visibleRows()))
        partialRedrawLine = int(cursorLine);
    dirty = true;
    return true;
}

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
                insertText(text);
                scroll = std::min(scroll, cursorLine);
                if (cursorLine >= scroll + size_t(visibleRows()))
                    scroll = cursorLine - size_t(visibleRows()) + 1;
                dirty = true;
            }
            GlobalUnlock(data);
        }
    }
    CloseClipboard();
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
        if (status == Success && data && actualFormat == 8 && itemCount > 0)
            insertText(std::string(reinterpret_cast<char*>(data), itemCount));
        if (data) XFree(data);
        awaitingClipboard = false;
        scroll = std::min(scroll, cursorLine);
        if (cursorLine >= scroll + size_t(visibleRows()))
            scroll = cursorLine - size_t(visibleRows()) + 1;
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
    if (command.empty()) return;
    terminalScroll = 0;
    terminalOutput.push_back("> " + command);
#ifdef _WIN32
    std::string shellCommand = "cd /d \"" + workspaceRoot.u8string() + "\" && " + command + " 2>&1";
    FILE* pipe = _popen(shellCommand.c_str(), "r");
#else
    std::string directory = workspaceRoot.string();
    std::string quotedDirectory = "'";
    for (char character : directory) {
        if (character == '\'') quotedDirectory += "'\\''";
        else quotedDirectory += character;
    }
    quotedDirectory += "'";
    std::string shellCommand = "cd " + quotedDirectory + " && " + command + " 2>&1";
    FILE* pipe = popen(shellCommand.c_str(), "r");
#endif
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
#ifdef _WIN32
        int status = _pclose(pipe);
        terminalOutput.push_back("[exit " + std::to_string(status) + "]");
#else
        int status = pclose(pipe);
        int exitCode = WIFEXITED(status) ? WEXITSTATUS(status) : 1;
        terminalOutput.push_back("[exit " + std::to_string(exitCode) + "]");
#endif
    }
    if (terminalOutput.size() > 100)
        terminalOutput.erase(terminalOutput.begin(), terminalOutput.begin() + (terminalOutput.size() - 100));
    terminalFocused = true;
}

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
