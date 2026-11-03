#include "editor.h"

#ifndef _WIN32
#include <X11/Xatom.h>
#endif
#ifdef _WIN32
#include <commdlg.h>
#endif

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#ifdef _WIN32
#include <fstream>
#include <filesystem>
#endif
#include <string>
#include <utility>

void Editor::handlePointerMove(int x, int y) {
    bool overEditor = x >= 0 && x < width && y >= menuBarHeight() && y < height - statusBarHeight();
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
        int top = menuBarHeight() + 4;
        int track = std::max(1, height - statusBarHeight() - top - scaleUi(8) - horizontalScrollbarHeight());
        int thumb = scrollbarThumbHeight(track);
        int travel = std::max(1, track - thumb);
        int position = std::clamp(y - top - scrollbarGrabOffset, 0, travel);
        scroll = size_t(std::lround(double(position) / travel * maxScroll()));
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
            int count = menuOpen == 0 ? 4 : 7;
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

void Editor::cancelPointerDrag() {
    if (draggingScrollbar || draggingHorizontalScrollbar || draggingSelection) dirty = true;
    draggingScrollbar = false;
    draggingHorizontalScrollbar = false;
    draggingSelection = false;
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
    if (mode == Mode::Open) {
        if (key == EditorKey::Enter) {
            std::string previous = filePath;
            filePath = promptText;
            if (loadFile()) {
                cursorLine = cursorColumn = scroll = 0;
                clearSelection();
                title = "Lazy Text Editor - " + filePath;
                updateWindowTitle();
                savePreferences();
                mode = Mode::Normal;
            } else {
                filePath = previous;
                promptError = "Cannot open file";
            }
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
    }
    dirty = true;
    if (row != 0 && row != 4 && row != 5) savePreferences();
}

void Editor::handleModalClick(const EditorPointerEvent& event) {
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

void Editor::openFile() {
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
            std::string previous = filePath;
            filePath = std::move(selectedUtf8);
            if (loadFile()) {
                cursorLine = cursorColumn = scroll = 0;
                clearSelection();
                title = "Lazy Text Editor - " + filePath;
                updateWindowTitle();
                savePreferences();
            } else {
                filePath = previous;
            }
        }
    }
    dirty = true;
#else
    // Try the desktop's native picker; fall back to the in-window prompt if none is installed.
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
        mode = Mode::Open;
        promptText.clear();
        promptError.clear();
    } else if (picked) {
        std::string previous = filePath;
        filePath = path;
        if (loadFile()) {
            cursorLine = cursorColumn = scroll = 0;
            clearSelection();
            title = "Lazy Text Editor - " + filePath;
            updateWindowTitle();
            savePreferences();
        } else {
            filePath = previous;
        }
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
}
