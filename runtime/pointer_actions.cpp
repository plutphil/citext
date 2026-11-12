#include "editor.h"

#include <algorithm>
#include <chrono>
#include <cmath>

using namespace std::chrono;

void Editor::handleButtonPress(const EditorPointerEvent& event) {
    if (mode != Mode::Normal) {
        handleModalClick(event);
        return;
    }
#ifndef _WIN32
    if (handleTerminalPointer(event, TerminalPointerAction::Press)) return;
#endif
    if (event.button == 4 || event.button == 5) {
        if (explorerVisible && event.x >= explorerPanelLeftPx() &&
            event.x < explorerPanelLeftPx() + explorerWidthPx() &&
            event.y >= menuBarHeight() && event.y < explorerContentBottom()) {
            size_t step = 3;
            if (event.button == 4) explorerScroll = explorerScroll > step ? explorerScroll - step : 0;
            else explorerScroll = std::min(maxExplorerScroll(), explorerScroll + step);
            dirty = true;
            return;
        }
        if (terminalVisible && event.x >= editorContentLeft() && event.y >= editorContentBottom() &&
            event.x < editorContentRight() && event.y < explorerContentBottom()) {
            if (event.control) {
                changeTerminalFontSize(activeTerminalFontSize() + (event.button == 4 ? 2 : -2));
                return;
            }
            size_t maxScroll = maxTerminalScroll();
            if (event.button == 4) terminalScroll = std::min(maxScroll, terminalScroll + 3);
            else terminalScroll = terminalScroll > 3 ? terminalScroll - 3 : 0;
            dirty = true;
            return;
        }
        if (threeColumnLayout && event.x >= editorContentRight() &&
            event.x < editorContentRight() + extraTerminalWidthPx() && event.y >= menuBarHeight() &&
            event.y < explorerContentBottom()) {
            if (event.control) {
                withExtraTerminalSession([&] {
                    changeTerminalFontSize(activeTerminalFontSize() + (event.button == 4 ? 2 : -2));
                });
                return;
            }
            withExtraTerminalSession([&] {
                if (event.button == 4) terminalScroll = std::min(maxTerminalScroll(), terminalScroll + 3);
                else terminalScroll = terminalScroll > 3 ? terminalScroll - 3 : 0;
            });
            dirty = true;
            return;
        }
        if (event.control) {
            changeFontSize(fontSize + (event.button == 4 ? 2 : -2));
        } else if (event.shift) {
            int delta = std::max(1, fontSize * 3 / 2);
            horizontalScroll = std::clamp(horizontalScroll + (event.button == 4 ? -delta : delta),
                                           0, maxHorizontalScroll());
            dirty = true;
        } else {
            size_t delta = 3;
            scroll = event.button == 4 ? (scroll > delta ? scroll - delta : 0)
                                             : std::min(maxScroll(), scroll + delta);
            dirty = true;
        }
        return;
    }
    if (event.button != 1) return;

    int barHeight = menuBarHeight();
    if (event.y < barHeight) {
        if (event.x < scaleUi(76)) menuOpen = menuOpen == 0 ? -1 : 0;
        else if (event.x < scaleUi(160)) menuOpen = menuOpen == 1 ? -1 : 1;
        else menuOpen = -1;
        dirty = true;
        return;
    }
    if (menuOpen < 0 && threeColumnLayout && std::abs(event.x - editorContentRight()) <= scaleUi(5) &&
        event.y >= barHeight && event.y < explorerContentBottom()) {
        draggingExtraTerminalSplitter = true;
        terminalFocused = false;
        extraTerminalFocused = false;
        return;
    }
    if (menuOpen < 0 && explorerVisible && std::abs(event.x - explorerSplitterX()) <= scaleUi(5) &&
        event.y >= barHeight && event.y < explorerContentBottom()) {
        draggingExplorerSplitter = true;
        terminalFocused = false;
        extraTerminalFocused = false;
        return;
    }
    if (!terminalMode && menuOpen < 0 && terminalVisible && std::abs(event.y - editorContentBottom()) <= scaleUi(5) &&
        event.x >= editorContentLeft() && event.x < editorContentRight() - scrollbarWidthPx()) {
        draggingTerminalSplitter = true;
        terminalFocused = false;
        extraTerminalFocused = false;
        return;
    }
    if (menuOpen < 0 && event.y >= barHeight && event.y < editorContentTop() &&
        event.x >= editorContentLeft() && event.x < editorContentRight()) {
        int tabAreaRight = editorContentRight() - tabNavigationWidth();
        int tabWidth = tabWidthPx();
        if (event.x >= tabAreaRight) {
            if (event.x < editorContentRight() - scaleUi(18) && tabScroll > 0) --tabScroll;
            else if (tabScroll + visibleTabCount() < tabs.size()) ++tabScroll;
        } else {
            size_t index = tabScroll + size_t((event.x - editorContentLeft()) / tabWidth);
            if (index < tabs.size()) {
                int tabLeft = editorContentLeft() + int(index - tabScroll) * tabWidth;
                if (event.x >= tabLeft + tabWidth - scaleUi(30)) closeTab(index);
                else restoreTab(index);
            }
        }
        dirty = true;
        return;
    }
    if (threeColumnLayout && event.x >= editorContentRight() &&
        event.x < editorContentRight() + extraTerminalWidthPx() && event.y >= menuBarHeight() &&
        event.y < explorerContentBottom()) {
        terminalFocused = false;
        extraTerminalFocused = true;
        menuOpen = -1;
        withExtraTerminalSession([&] {
            int trackTop = terminalOutputTop();
            int trackBottom = terminalOutputBottom();
            if (maxTerminalScroll() > 0 && event.x >= width - scrollbarWidthPx() &&
                event.y >= trackTop && event.y < trackBottom) {
                terminalFocused = true;
                int track = std::max(1, trackBottom - trackTop);
                int thumb = terminalScrollbarThumbHeight(track);
                int travel = std::max(1, track - thumb);
                size_t maximum = maxTerminalScroll();
                size_t fromTop = maximum - std::min(terminalScroll, maximum);
                int thumbTop = trackTop + int(double(fromTop) / maximum * travel);
                if (event.y >= thumbTop && event.y < thumbTop + thumb) {
                    draggingTerminalScrollbar = true;
                    draggingExtraTerminalScrollbar = true;
                    terminalScrollbarGrabOffset = event.y - thumbTop;
                } else {
                    int position = std::clamp(event.y - trackTop - thumb / 2, 0, travel);
                    terminalScroll = maximum - size_t(std::lround(double(position) / travel * maximum));
                }
            } else if (event.y >= trackTop && event.y < trackBottom) {
                terminalFocused = true;
                draggingTerminalSelection = true;
                draggingExtraTerminalSelection = true;
                terminalSelectionActive = false;
                updateTerminalSelection(event.x, event.y);
                terminalSelectionAnchorLine = terminalSelectionEndLine;
                terminalSelectionAnchorColumn = terminalSelectionEndColumn;
            }
        });
        dirty = true;
        return;
    }
    int terminalTrackTop = terminalOutputTop();
    int terminalTrackBottom = terminalOutputBottom();
    if (terminalVisible && maxTerminalScroll() > 0 && event.x >= editorContentRight() - scrollbarWidthPx() &&
        event.x < editorContentRight() &&
        event.y >= terminalTrackTop && event.y < terminalTrackBottom) {
        terminalFocused = true;
        extraTerminalFocused = false;
        int track = std::max(1, terminalTrackBottom - terminalTrackTop);
        int thumb = terminalScrollbarThumbHeight(track);
        int travel = std::max(1, track - thumb);
        size_t maxScroll = maxTerminalScroll();
        size_t scrollFromTop = maxScroll - std::min(terminalScroll, maxScroll);
        int thumbTop = terminalTrackTop + int(double(scrollFromTop) / maxScroll * travel);
        if (event.y >= thumbTop && event.y < thumbTop + thumb) {
            draggingTerminalScrollbar = true;
            terminalScrollbarGrabOffset = event.y - thumbTop;
        } else {
            int position = std::clamp(event.y - terminalTrackTop - thumb / 2, 0, travel);
            terminalScroll = maxScroll - size_t(std::lround(double(position) / travel * maxScroll));
        }
        dirty = true;
        return;
    }
    if (terminalVisible && event.x >= editorContentLeft() && event.x < editorContentRight() &&
        event.y >= editorContentBottom() &&
        event.y < explorerContentBottom()) {
        terminalFocused = true;
        extraTerminalFocused = false;
        menuOpen = -1;
        draggingTerminalSelection = true;
        terminalSelectionActive = false;
        updateTerminalSelection(event.x, event.y);
        terminalSelectionAnchorLine = terminalSelectionEndLine;
        terminalSelectionAnchorColumn = terminalSelectionEndColumn;
        dirty = true;
        return;
    }
    if (menuOpen < 0 && explorerVisible && event.x >= explorerPanelLeftPx() &&
        event.x < explorerPanelLeftPx() + explorerWidthPx() &&
        event.y >= barHeight && event.y < explorerContentBottom()) {
        terminalFocused = false;
        extraTerminalFocused = false;
        int trackTop = barHeight + scaleUi(38);
        if (event.x >= explorerPanelLeftPx() + explorerWidthPx() - scaleUi(10) &&
            event.y >= trackTop && event.y < explorerContentBottom() &&
            maxExplorerScroll() > 0) {
            int trackHeight = std::max(1, explorerContentBottom() - trackTop);
            int thumbHeight = std::max(scaleUi(24), int(double(trackHeight) * explorerVisibleEntries() /
                                                          std::max<size_t>(1, explorerItems.size())));
            int thumbTop = trackTop + int(double(explorerScroll) / maxExplorerScroll() * (trackHeight - thumbHeight));
            if (event.y >= thumbTop && event.y < thumbTop + thumbHeight) {
                draggingExplorerScrollbar = true;
                explorerScrollbarGrabOffset = event.y - thumbTop;
            } else {
                int position = std::clamp(event.y - trackTop - thumbHeight / 2, 0, std::max(1, trackHeight - thumbHeight));
                explorerScroll = size_t(std::lround(double(position) / std::max(1, trackHeight - thumbHeight) * maxExplorerScroll()));
            }
            dirty = true;
        } else if (event.y >= trackTop) {
            int row = (event.y - trackTop) / scaleUi(24);
            activateExplorerEntry(row);
        }
        dirty = true;
        return;
    }
    if (menuOpen >= 0) {
        int menuX = scaleUi(menuOpen == 0 ? 8 : 72);
        int row = (event.y - barHeight) / menuItemHeightPx();
        if (event.x >= menuX && event.x < menuX + menuWidthPx() && row >= 0) {
            if (menuOpen == 0) {
                if (row == 0) openFile();
                if (row == 1) saveFile();
                if (row == 2) saveAs();
                if (row == 3) openFolder();
                if (row == 4) mode = Mode::Settings;
                if (row == 5) running = false;
            } else {
                if (row == 0) changeFontSize(fontSize + 2);
                if (row == 1) changeFontSize(fontSize - 2);
                if (row == 2) changeFontSize(kDefaultFontSize);
                if (row == 3) changeUiZoom(uiZoomPercent + 10);
                if (row == 4) changeUiZoom(uiZoomPercent - 10);
                if (row == 5) changeUiZoom(100);
                if (row == 6) {
                    lineNumbers = !lineNumbers;
                    horizontalScroll = std::min(horizontalScroll, maxHorizontalScroll());
                    ensureCaretHorizontallyVisible();
                }
                if (row == 7) {
                    lineWrap = !lineWrap;
                    scroll = visualRowForPosition(cursorLine, cursorColumn);
                    ensureCaretVerticallyVisible();
                    ensureCaretHorizontallyVisible();
                }
                if (row == 8) explorerVisible = !explorerVisible;
                if (row == 9) terminalVisible = !terminalVisible;
                if (row == 10) {
                    explorerOnRight = !explorerOnRight;
                    horizontalScroll = std::min(horizontalScroll, maxHorizontalScroll());
                    resizeTerminal();
                }
            }
        }
        menuOpen = -1;
        dirty = true;
        return;
    }

    terminalFocused = false;
    extraTerminalFocused = false;
    if (event.x < editorContentLeft() || event.y >= editorContentBottom()) return;
    int horizontalTop = horizontalScrollbarTop();
    int horizontalTrackLeft = horizontalScrollbarTrackLeft();
    int horizontalTrackWidth = horizontalScrollbarTrackWidth();
    if (event.y >= horizontalTop && event.y < height - statusBarHeight()) {
        if (maxHorizontalScroll() > 0 && event.x >= horizontalTrackLeft &&
            event.x < horizontalTrackLeft + horizontalTrackWidth) {
            int thumbWidth = horizontalScrollbarThumbWidth();
            int thumbLeft = horizontalScrollbarThumbLeft();
            int travel = std::max(1, horizontalTrackWidth - thumbWidth);
            if (event.x >= thumbLeft && event.x < thumbLeft + thumbWidth) {
                draggingHorizontalScrollbar = true;
                horizontalScrollbarGrabOffset = event.x - thumbLeft;
            } else {
                int position = std::clamp(event.x - horizontalTrackLeft - thumbWidth / 2, 0, travel);
                horizontalScroll = int(std::lround(double(position) / travel * maxHorizontalScroll()));
            }
            dirty = true;
        }
        return;
    }
    int trackX = editorContentRight() - scrollbarWidthPx();
    int top = editorContentTop() + 4;
    int track = std::max(1, editorContentBottom() - top - scaleUi(8) - horizontalScrollbarHeight());
    if (event.x >= trackX && event.x < editorContentRight() && event.y >= top && event.y < top + track) {
        if (maxScroll() > 0) {
            int thumb = scrollbarThumbHeight(track);
            int travel = std::max(1, track - thumb);
            int thumbTop = top + int(double(scroll) / maxScroll() * travel);
            if (event.y >= thumbTop && event.y < thumbTop + thumb) {
                draggingScrollbar = true;
                scrollbarGrabOffset = event.y - thumbTop;
            } else {
                int position = std::clamp(event.y - top - thumb / 2, 0, travel);
                scroll = size_t(std::lround(double(position) / travel * maxScroll()));
            }
            dirty = true;
        }
        return;
    }
    if (event.y >= editorContentTop() && event.y < editorContentBottom()) {
        size_t oldLine = cursorLine, oldColumn = cursorColumn;
        placeCaret(event.x, event.y);
        if (!event.shift || !selectionActive) {
            selectionAnchorLine = event.shift ? oldLine : cursorLine;
            selectionAnchorColumn = event.shift ? oldColumn : cursorColumn;
        }
        updateSelection();
        draggingSelection = true;
        menuOpen = -1;
        hoveredMenu = -1;
        dirty = true;
        return;
    }
    menuOpen = -1;
    dirty = true;
}

void Editor::placeCaret(int x, int y) {
    int textTop = editorContentTop() + textPaddingPx();
    int localRow = std::max(0, y - textTop) / lineHeight;
    auto position = visualRowPosition(scroll + size_t(localRow));
    cursorLine = position.first;
    const std::string& line = lines[cursorLine];
    float targetX = float(std::max(0, x - textContentLeft()) + (lineWrap ? 0 : horizontalScroll));
    float advanceX = 0;
    cursorColumn = position.second;
    size_t endColumn = wrappedSegmentEnd(cursorLine, cursorColumn);
    while (cursorColumn < endColumn) {
        unsigned char ch = static_cast<unsigned char>(line[cursorColumn]);
        float advance = ch >= 32 && ch <= 126 ? float(glyphs[ch].advance) : float(fontSize) / 2.f;
        if (targetX < advanceX + advance / 2.f) break;
        advanceX += advance;
        ++cursorColumn;
    }
    ensureCaretHorizontallyVisible();
    caretVisible = true;
    nextBlink = Clock::now() + milliseconds(500);
}
