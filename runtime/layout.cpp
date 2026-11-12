#include "editor.h"

#include <algorithm>

int Editor::scaleUi(int value) const { return std::max(1, (value * uiZoomPercent + 50) / 100); }
int Editor::textPaddingPx() const { return (textPadding * uiZoomPercent + 50) / 100; }
int Editor::menuBarHeight() const { return terminalMode ? 0 : scaleUi(kMenuBarHeight); }
int Editor::statusBarHeight() const { return terminalMode ? 0 : scaleUi(kStatusBarHeight); }
int Editor::scrollbarWidthPx() const { return scaleUi(scrollbarWidth); }
int Editor::menuItemHeightPx() const { return scaleUi(menuItemHeight); }
int Editor::menuWidthPx() const { return scaleUi(menuWidth); }
int Editor::tabBarHeight() const { return terminalMode ? 0 : scaleUi(kTabBarHeight); }
int Editor::tabNavigationWidth() const {
    int available = std::max(scaleUi(1), editorContentRight() - editorContentLeft());
    int tabWidth = std::max(scaleUi(80), std::min(scaleUi(180), available / 3));
    size_t slots = std::max<size_t>(1, size_t(available / tabWidth));
    return tabs.size() > slots ? scaleUi(36) : 0;
}
int Editor::tabWidthPx() const {
    int available = std::max(scaleUi(1), editorContentRight() - editorContentLeft() - tabNavigationWidth());
    return std::max(scaleUi(80), std::min(scaleUi(180), available / 3));
}
size_t Editor::visibleTabCount() const {
    int available = std::max(scaleUi(1), editorContentRight() - editorContentLeft() - tabNavigationWidth());
    return std::max<size_t>(1, size_t(available / tabWidthPx()));
}
int Editor::editorContentTop() const { return menuBarHeight() + tabBarHeight(); }
int Editor::maxExplorerWidthPx() const {
    return std::max(scaleUi(140), width - scaleUi(220) - (threeColumnLayout ? scaleUi(220) : 0));
}
int Editor::maxTerminalHeightPx() const {
    return std::max(scaleUi(80), height - statusBarHeight() - editorContentTop() - scaleUi(80));
}
int Editor::explorerWidthPx() const { return explorerVisible ? std::clamp(scaleUi(explorerWidth), scaleUi(140), maxExplorerWidthPx()) : 0; }
int Editor::terminalHeightPx() const {
    if (terminalMode) return height;
    return terminalVisible ? std::clamp(scaleUi(terminalHeight), scaleUi(80), maxTerminalHeightPx()) : 0;
}
int Editor::explorerPanelLeftPx() const { return explorerOnRight ? width - explorerWidthPx() : 0; }
int Editor::explorerSplitterX() const { return explorerOnRight ? explorerPanelLeftPx() : explorerWidthPx(); }
int Editor::editorContentLeft() const { return explorerOnRight ? 0 : explorerWidthPx(); }
int Editor::extraTerminalWidthPx() const {
    if (!threeColumnLayout) return 0;
    int rightExplorerWidth = explorerOnRight ? explorerWidthPx() : 0;
    int available = std::max(0, width - editorContentLeft() - rightExplorerWidth);
    int maximum = available - std::min(available / 2, scaleUi(220));
    return std::clamp(extraTerminalWidth > 0 ? scaleUi(extraTerminalWidth) : available / 3,
                      std::min(scaleUi(220), maximum), maximum);
}
int Editor::editorContentRight() const {
    return width - extraTerminalWidthPx() - (explorerOnRight ? explorerWidthPx() : 0);
}
int Editor::textContentLeft() const {
    return editorContentLeft() + textPaddingPx() * 2 + lineNumberGutterWidth() +
           (lineNumbers ? scaleUi(6) : 0);
}
int Editor::textViewportWidth() const {
    return std::max(1, editorContentRight() - scrollbarWidthPx() - textPaddingPx() - textContentLeft());
}
int Editor::editorContentBottom() const { return height - statusBarHeight() - terminalHeightPx(); }
int Editor::explorerContentBottom() const { return height - statusBarHeight(); }
size_t Editor::explorerVisibleEntries() const {
    return size_t(std::max(1, (explorerContentBottom() - menuBarHeight() - scaleUi(38)) / scaleUi(24)));
}
size_t Editor::maxExplorerScroll() const {
    size_t visible = explorerVisibleEntries();
    return explorerItems.size() > visible ? explorerItems.size() - visible : 0;
}
int Editor::visibleRows() const {
    int reservedScrollbarHeight = maxHorizontalScroll() > 0 ? horizontalScrollbarHeight() : 0;
    return std::max(1, (editorContentBottom() - editorContentTop() - textPaddingPx() - scaleUi(6) - reservedScrollbarHeight) / lineHeight);
}
size_t Editor::maxScroll() const {
    size_t rows = totalVisualRows();
    return rows > size_t(visibleRows()) ? rows - size_t(visibleRows()) : 0;
}
size_t Editor::terminalLineCount() const {
#ifndef _WIN32
    if (terminalScreenMode) return terminalScreen.size();
#endif
    size_t count = terminalOutput.size();
#ifndef _WIN32
    if (terminalFocused || !terminalCurrentLine.empty()) ++count;
#endif
    return count;
}
int Editor::terminalOutputTop() const {
    if (terminalMode) return scaleUi(8);
    return (extraTerminalSessionActive ? menuBarHeight() : editorContentBottom()) + scaleUi(32);
}
int Editor::terminalOutputBottom() const { return terminalMode ? height - scaleUi(8) : explorerContentBottom() - scaleUi(6); }
int Editor::terminalColumns() const {
    int paneWidth = extraTerminalSessionActive ? extraTerminalWidthPx() : editorContentRight() - editorContentLeft();
    return std::clamp((paneWidth - scrollbarWidthPx() - scaleUi(24)) /
        std::max(1, terminalGlyphCache(activeTerminalFontSize())['W'].advance), 1, 500);
}

int Editor::terminalVisibleRows() const {
    int rowHeight = std::max(1, terminalFontLineHeight(activeTerminalFontSize()) + scaleUi(3));
    return std::max(0, (terminalOutputBottom() - terminalOutputTop()) / rowHeight);
}
int Editor::extraTerminalVisibleRows() const {
    int rowHeight = std::max(1, terminalFontLineHeight(terminalFontSizeFor(extraTerminalSession.fontSize)) + scaleUi(3));
    int top = menuBarHeight() + scaleUi(32);
    return std::max(0, (terminalOutputBottom() - top) / rowHeight);
}
int Editor::extraTerminalColumns() const {
    return std::clamp((extraTerminalWidthPx() - scrollbarWidthPx() - scaleUi(24)) /
        std::max(1, terminalGlyphCache(terminalFontSizeFor(extraTerminalSession.fontSize))['W'].advance), 1, 500);
}
size_t Editor::maxExtraTerminalScroll() const {
#ifndef _WIN32
    if (extraTerminalSession.screenMode)
        return extraTerminalSession.screen.size() > size_t(extraTerminalVisibleRows())
            ? extraTerminalSession.screen.size() - size_t(extraTerminalVisibleRows()) : 0;
#endif
    size_t visible = size_t(extraTerminalVisibleRows());
    size_t count = extraTerminalSession.output.size();
#ifndef _WIN32
    ++count;
#endif
    return count > visible ? count - visible : 0;
}
size_t Editor::maxTerminalScroll() const {
    size_t visible = size_t(terminalVisibleRows());
    size_t count = terminalLineCount();
    return count > visible ? count - visible : 0;
}
int Editor::terminalScrollbarThumbHeight(int track) const {
    size_t count = terminalLineCount();
    size_t visible = size_t(terminalVisibleRows());
    if (count <= visible || count == 0) return track;
    return std::min(track, std::max(scaleUi(28), int(double(track) * visible / count)));
}
int Editor::horizontalScrollbarHeight() const { return scrollbarWidthPx(); }
int Editor::horizontalScrollbarTop() const { return editorContentBottom() - horizontalScrollbarHeight(); }
int Editor::horizontalScrollbarTrackLeft() const { return textContentLeft(); }
int Editor::horizontalScrollbarTrackWidth() const {
    return textViewportWidth();
}
int Editor::horizontalScrollbarThumbWidth() const {
    int trackWidth = horizontalScrollbarTrackWidth();
    int viewportWidth = textViewportWidth();
    int totalWidth = viewportWidth + maxHorizontalScroll();
    if (totalWidth <= viewportWidth) return trackWidth;
    return std::min(trackWidth, std::max(scaleUi(28), int(double(trackWidth) * viewportWidth / totalWidth)));
}
int Editor::horizontalScrollbarThumbLeft() const {
    int travel = std::max(0, horizontalScrollbarTrackWidth() - horizontalScrollbarThumbWidth());
    int range = maxHorizontalScroll();
    return horizontalScrollbarTrackLeft() + (range ? int(double(horizontalScroll) / range * travel) : 0);
}
int Editor::lineNumberGutterWidth() const {
    if (!lineNumbers) return 0;
    if (lineWrap) {
        int numberWidth = 0;
        for (unsigned char digit : std::to_string(lines.size())) numberWidth += glyphs[digit].advance;
        return textPaddingPx() * 3 + numberWidth;
    }
    if (horizontalExtentDirty) {
        maxLinePixelWidthCache = 0;
        for (size_t line = 0; line < lines.size(); ++line)
            maxLinePixelWidthCache = std::max(maxLinePixelWidthCache, textPixelWidth(line, lines[line].size()));
        horizontalExtentDirty = false;
    }
    auto numberPixelWidth = [&](size_t number) {
        int pixels = 0;
        for (unsigned char digit : std::to_string(number)) pixels += glyphs[digit].advance;
        return pixels;
    };
    int gutterWidth = textPaddingPx() * 3 + numberPixelWidth(scroll + 1);
    int availableHeight = std::max(1, editorContentBottom() - editorContentTop() - textPaddingPx() - scaleUi(6));
    for (int attempt = 0; attempt < 3; ++attempt) {
        int viewportWidth = std::max(1, editorContentRight() - scrollbarWidthPx() - editorContentLeft() -
                         textPaddingPx() * 3 - gutterWidth - (lineNumbers ? scaleUi(6) : 0));
        int reservedHeight = maxLinePixelWidthCache > viewportWidth ? horizontalScrollbarHeight() : 0;
        int rows = std::max(1, (availableHeight - reservedHeight) / lineHeight);
        size_t visibleEnd = std::min(lines.size(), scroll + size_t(rows));
        int widestVisibleNumber = 0;
        for (size_t line = scroll; line < visibleEnd; ++line)
            widestVisibleNumber = std::max(widestVisibleNumber, numberPixelWidth(line + 1));
        int nextWidth = textPaddingPx() * 3 + widestVisibleNumber;
        if (nextWidth == gutterWidth) break;
        gutterWidth = nextWidth;
    }
    return gutterWidth;
}
int Editor::textPixelWidth(size_t line, size_t column) const {
    int pixelWidth = 0;
    const std::string& text = lines[line];
    for (size_t index = 0; index < std::min(column, text.size()); ++index) {
        unsigned char ch = static_cast<unsigned char>(text[index]);
        pixelWidth += ch >= 32 && ch <= 126 ? glyphs[ch].advance : fontSize / 2;
    }
    return pixelWidth;
}

size_t Editor::wrappedSegmentEnd(size_t line, size_t startColumn) const {
    if (!lineWrap) return lines[line].size();
    const std::string& text = lines[line];
    int available = textViewportWidth();
    int used = 0;
    size_t column = startColumn;
    while (column < text.size()) {
        unsigned char ch = static_cast<unsigned char>(text[column]);
        int advance = ch >= 32 && ch <= 126 ? glyphs[ch].advance : fontSize / 2;
        if (column > startColumn && used + advance > available) break;
        used += advance;
        ++column;
    }
    return column;
}

size_t Editor::visualRowCount(size_t line) const {
    if (!lineWrap) return 1;
    size_t count = 0, column = 0;
    do {
        size_t next = wrappedSegmentEnd(line, column);
        if (next == column && column < lines[line].size()) ++next;
        column = next;
        ++count;
    } while (column < lines[line].size());
    return count;
}

size_t Editor::totalVisualRows() const {
    size_t rows = 0;
    for (size_t line = 0; line < lines.size(); ++line) rows += visualRowCount(line);
    return rows;
}

std::pair<size_t, size_t> Editor::visualRowPosition(size_t visualRow) const {
    for (size_t line = 0; line < lines.size(); ++line) {
        size_t count = visualRowCount(line);
        if (visualRow < count) {
            size_t column = 0;
            for (size_t segment = 0; segment < visualRow; ++segment)
                column = wrappedSegmentEnd(line, column);
            return {line, column};
        }
        visualRow -= count;
    }
    return {lines.empty() ? 0 : lines.size() - 1, lines.empty() ? 0 : lines.back().size()};
}

size_t Editor::visualRowForPosition(size_t line, size_t column) const {
    size_t visualRow = 0;
    for (size_t current = 0; current < std::min(line, lines.size()); ++current)
        visualRow += visualRowCount(current);
    if (!lineWrap || line >= lines.size()) return visualRow;
    size_t start = 0;
    while (start < lines[line].size()) {
        size_t end = wrappedSegmentEnd(line, start);
        if (column < end || end >= lines[line].size()) return visualRow;
        start = end;
        ++visualRow;
    }
    return visualRow;
}

int Editor::maxHorizontalScroll() const {
    if (lineWrap) return 0;
    if (horizontalExtentDirty) {
        maxLinePixelWidthCache = 0;
        for (size_t line = 0; line < lines.size(); ++line)
            maxLinePixelWidthCache = std::max(maxLinePixelWidthCache, textPixelWidth(line, lines[line].size()));
        horizontalExtentDirty = false;
    }
    int viewportWidth = textViewportWidth();
    return std::max(0, maxLinePixelWidthCache - viewportWidth);
}

void Editor::ensureCaretHorizontallyVisible() {
    if (lineWrap) {
        horizontalScroll = 0;
        return;
    }
    int viewportWidth = textViewportWidth();
    int caretX = textPixelWidth(cursorLine, cursorColumn);
    if (caretX < horizontalScroll) horizontalScroll = caretX;
    else if (caretX + caretWidth > horizontalScroll + viewportWidth)
        horizontalScroll = caretX + caretWidth - viewportWidth;
    horizontalScroll = std::clamp(horizontalScroll, 0, maxHorizontalScroll());
}

void Editor::ensureCaretVerticallyVisible() {
    size_t caretRow = visualRowForPosition(cursorLine, cursorColumn);
    if (caretRow < scroll) scroll = caretRow;
    else if (caretRow >= scroll + size_t(visibleRows()))
        scroll = caretRow - size_t(visibleRows()) + 1;
    scroll = std::min(scroll, maxScroll());
}

int Editor::scrollbarThumbHeight(int track) const {
    size_t rows = totalVisualRows();
    if (rows <= size_t(visibleRows())) return track;
    return std::min(track, std::max(scaleUi(28), int(double(track) * visibleRows() / rows)));
}

