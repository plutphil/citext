#include "editor.h"
#include <algorithm>
#include <cmath>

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
    if (draggingExtraTerminalSplitter || (menuOpen < 0 && threeColumnLayout &&
        std::abs(x - editorContentRight()) <= scaleUi(5) && y >= menuBarHeight() && y < explorerContentBottom()))
        return PointerCursor::ResizeHorizontal;
    if (draggingExplorerSplitter || (menuOpen < 0 && explorerVisible &&
        std::abs(x - explorerSplitterX()) <= scaleUi(5) && y >= menuBarHeight() && y < explorerContentBottom()))
        return PointerCursor::ResizeHorizontal;
    if (draggingTerminalSplitter || (!terminalMode && menuOpen < 0 && terminalVisible &&
        std::abs(y - editorContentBottom()) <= scaleUi(5) && x >= editorContentLeft() &&
        x < editorContentRight() - scrollbarWidthPx()))
        return PointerCursor::ResizeVertical;
    if (draggingTerminalScrollbar || (menuOpen < 0 && terminalVisible && maxTerminalScroll() > 0 &&
        x >= editorContentRight() - scrollbarWidthPx() && x < editorContentRight() &&
        y >= terminalOutputTop() && y < terminalOutputBottom()))
        return PointerCursor::Hand;
    if (draggingSelection) return PointerCursor::Text;

    if (y < menuBarHeight()) {
        if (x < scaleUi(160)) return PointerCursor::Hand;
        return PointerCursor::Arrow;
    }
    if (menuOpen >= 0) {
        int menuX = scaleUi(menuOpen == 0 ? 8 : 72);
        int row = (y - menuBarHeight()) / menuItemHeightPx();
        int count = menuOpen == 0 ? 6 : 11;
        if (x >= menuX && x < menuX + menuWidthPx() && row >= 0 && row < count)
            return PointerCursor::Hand;
    }
    if (explorerVisible && x >= explorerPanelLeftPx() &&
        x < explorerPanelLeftPx() + explorerWidthPx() && y >= menuBarHeight() && y < explorerContentBottom()) {
        int trackTop = menuBarHeight() + scaleUi(38);
        if (maxExplorerScroll() > 0 &&
            x >= explorerPanelLeftPx() + explorerWidthPx() - scaleUi(10) && y >= trackTop)
            return PointerCursor::Hand;
        if (y >= trackTop) {
            size_t row = explorerScroll + size_t((y - trackTop) / scaleUi(24));
            if (row < explorerItems.size()) return PointerCursor::Hand;
        }
        return PointerCursor::Arrow;
    }
    if (y >= menuBarHeight() && y < editorContentTop() && x >= editorContentLeft() && x < editorContentRight()) {
        int tabAreaRight = editorContentRight() - tabNavigationWidth();
        if (x >= tabAreaRight) return PointerCursor::Hand;
        size_t index = tabScroll + size_t((x - editorContentLeft()) / tabWidthPx());
        return index < tabs.size() ? PointerCursor::Hand : PointerCursor::Arrow;
    }
    if (threeColumnLayout && x >= editorContentRight() && x < editorContentRight() + extraTerminalWidthPx() &&
        y >= menuBarHeight() + scaleUi(32) && x >= width - scrollbarWidthPx() && x < width &&
        y < explorerContentBottom() - scaleUi(6) &&
        maxExtraTerminalScroll() > 0) return PointerCursor::Hand;
    if (threeColumnLayout && x >= editorContentRight() && x < editorContentRight() + extraTerminalWidthPx() &&
        y >= menuBarHeight() &&
        y < height - statusBarHeight()) return PointerCursor::Text;
    if (terminalVisible && x >= editorContentLeft() && x < editorContentRight() && y >= editorContentBottom() &&
        y < explorerContentBottom())
        return PointerCursor::Text;
    if (x >= editorContentLeft() && x < editorContentRight() - scrollbarWidthPx() &&
        y >= editorContentTop() && y < editorContentBottom()) {
        if (maxHorizontalScroll() > 0 && y >= horizontalScrollbarTop()) return PointerCursor::Hand;
        return PointerCursor::Text;
    }
    int scrollbarTop = editorContentTop() + 4;
    int scrollbarTrack = std::max(1, editorContentBottom() - scrollbarTop - scaleUi(8) - horizontalScrollbarHeight());
    if (maxScroll() > 0 && x >= editorContentRight() - scrollbarWidthPx() && x < editorContentRight() &&
        y >= scrollbarTop &&
        y < scrollbarTop + scrollbarTrack)
        return PointerCursor::Hand;
    return PointerCursor::Arrow;
}

void Editor::handlePointerMove(int x, int y) {
    const bool wasDirty = dirty;
    partialRedrawPanel = PanelRedraw::NoPanel;
    updatePointerCursor(x, y);
    updateTabCloseHover(x, y);
    bool overEditor = x >= editorContentLeft() && x < width && y >= editorContentTop() && y < editorContentBottom();
    if (pointerOverEditorArea != overEditor) {
        pointerOverEditorArea = overEditor;
        dirty = true;
    }
#ifndef _WIN32
    if (handleTerminalPointer({x, y}, TerminalPointerAction::Move)) return;
#endif
    if (draggingHorizontalScrollbar) {
        int trackWidth = horizontalScrollbarTrackWidth();
        int thumbWidth = horizontalScrollbarThumbWidth();
        int travel = std::max(1, trackWidth - thumbWidth);
        int position = std::clamp(x - horizontalScrollbarTrackLeft() - horizontalScrollbarGrabOffset, 0, travel);
        horizontalScroll = maxHorizontalScroll()
            ? int(std::lround(double(position) / travel * maxHorizontalScroll())) : 0;
        if (!wasDirty) partialRedrawEditor = true;
        dirty = true;
    } else if (draggingScrollbar) {
        int top = editorContentTop() + 4;
        int track = std::max(1, editorContentBottom() - top - scaleUi(8) - horizontalScrollbarHeight());
        int thumb = scrollbarThumbHeight(track);
        int travel = std::max(1, track - thumb);
        int position = std::clamp(y - top - scrollbarGrabOffset, 0, travel);
        scroll = size_t(std::lround(double(position) / travel * maxScroll()));
        if (!wasDirty) partialRedrawEditor = true;
        dirty = true;
    } else if (draggingTerminalScrollbar && draggingExtraTerminalScrollbar) {
        withExtraTerminalSession([&] {
            int trackTop = terminalOutputTop();
            int track = std::max(1, terminalOutputBottom() - trackTop);
            int thumb = terminalScrollbarThumbHeight(track);
            int travel = std::max(1, track - thumb);
            int position = std::clamp(y - trackTop - terminalScrollbarGrabOffset, 0, travel);
            size_t maximum = maxTerminalScroll();
            terminalScroll = maximum - size_t(std::lround(double(position) / travel * maximum));
        });
        partialRedrawPanel = PanelRedraw::ExtraTerminal;
        dirty = true;
    } else if (draggingTerminalScrollbar) {
        int trackTop = terminalOutputTop();
        int track = std::max(1, terminalOutputBottom() - trackTop);
        int thumb = terminalScrollbarThumbHeight(track);
        int travel = std::max(1, track - thumb);
        int position = std::clamp(y - trackTop - terminalScrollbarGrabOffset, 0, travel);
        size_t maxScroll = maxTerminalScroll();
        terminalScroll = maxScroll - size_t(std::lround(double(position) / travel * maxScroll));
        partialRedrawPanel = PanelRedraw::Terminal;
        dirty = true;
    } else if (draggingExtraTerminalSplitter) {
        extraTerminalWidth = std::max(1, ((width - std::clamp(x, editorContentLeft(), width)) * 100 +
                                        uiZoomPercent / 2) / uiZoomPercent);
        resizeTerminal();
        horizontalScroll = std::min(horizontalScroll, maxHorizontalScroll());
        dirty = true;
    } else if (draggingExplorerSplitter) {
        int requestedWidth = explorerOnRight ? width - x : x;
        int pixels = std::clamp(requestedWidth, scaleUi(140), maxExplorerWidthPx());
        explorerWidth = std::max(140, (pixels * 100 + uiZoomPercent / 2) / uiZoomPercent);
        resizeTerminal();
        dirty = true;
    } else if (draggingTerminalSplitter) {
        int pixels = std::clamp(explorerContentBottom() - y, scaleUi(80), maxTerminalHeightPx());
        terminalHeight = std::max(80, (pixels * 100 + uiZoomPercent / 2) / uiZoomPercent);
        resizeTerminal();
        dirty = true;
    } else if (draggingExplorerScrollbar) {
        int trackTop = menuBarHeight() + scaleUi(38);
        int trackHeight = std::max(1, explorerContentBottom() - trackTop);
        int thumbHeight = std::max(scaleUi(24), int(double(trackHeight) * explorerVisibleEntries() /
                                                      std::max<size_t>(1, explorerItems.size())));
        int travel = std::max(1, trackHeight - thumbHeight);
        int position = std::clamp(y - trackTop - explorerScrollbarGrabOffset, 0, travel);
        explorerScroll = size_t(std::lround(double(position) / travel * maxExplorerScroll()));
        partialRedrawPanel = PanelRedraw::Explorer;
        dirty = true;
    } else if (draggingExtraTerminalSelection) {
        withExtraTerminalSession([&] { updateTerminalSelection(x, y); });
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
            int count = menuOpen == 0 ? 6 : 10;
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
        int tabAreaRight = editorContentRight() - tabNavigationWidth();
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
        draggingTerminalSplitter || draggingExplorerScrollbar || draggingTerminalSelection || draggingTerminalScrollbar ||
        draggingExtraTerminalSelection || draggingExtraTerminalScrollbar || draggingExtraTerminalSplitter) dirty = true;
    if (draggingExtraTerminalSelection)
        withExtraTerminalSession([&] { draggingTerminalSelection = false; });
    draggingScrollbar = false;
    draggingHorizontalScrollbar = false;
    draggingSelection = false;
    draggingExplorerSplitter = false;
    draggingTerminalSplitter = false;
    draggingExtraTerminalSplitter = false;
    draggingExplorerScrollbar = false;
    draggingTerminalSelection = false;
    draggingTerminalScrollbar = false;
    draggingExtraTerminalSelection = false;
    draggingExtraTerminalScrollbar = false;
}
