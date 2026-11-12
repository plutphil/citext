#include "editor.h"

#include <algorithm>
#include <array>

void Editor::drawDockedPanels(PanelRedraw panel) {
    const float fg[3] = {0.88f, 0.91f, 0.94f};
    if ((panel == PanelRedraw::All || panel == PanelRedraw::ExtraTerminal) &&
        threeColumnLayout && !drawingExtraTerminalPanel) drawExtraTerminalPanel();
    if ((panel == PanelRedraw::All || panel == PanelRedraw::Explorer) &&
        explorerVisible && !drawingExtraTerminalPanel) {
        int panelWidth = explorerWidthPx();
        int panelLeft = explorerPanelLeftPx();
        int top = menuBarHeight();
        int bottom = explorerContentBottom();
        drawRect(float(panelLeft), float(top), float(panelWidth), float(bottom - top), 0.09f, 0.10f, 0.12f);
        int dividerX = explorerOnRight ? panelLeft : panelLeft + panelWidth - scaleUi(2);
        drawRect(float(dividerX), float(top), float(scaleUi(2)), float(bottom - top), 0.24f, 0.27f, 0.30f);
        drawText("EXPLORER", float(panelLeft + scaleUi(10)), float(top + uiAscent + scaleUi(2)), fg[0], fg[1], fg[2]);
        std::string location = workspaceRoot.filename().u8string();
        if (location.empty()) location = workspaceRoot.u8string();
        int maxPathChars = std::max(4, (panelWidth - scaleUi(26)) / std::max(1, uiGlyphs['W'].advance));
        if (int(location.size()) > maxPathChars) location = "..." + location.substr(location.size() - size_t(maxPathChars - 3));
        drawText(location, float(panelLeft + scaleUi(10)), float(top + scaleUi(30)), 0.56f, 0.62f, 0.69f);

        int rowHeight = scaleUi(24);
        int listTop = top + scaleUi(38);
        int visible = int(explorerVisibleEntries()) + 1;
        for (int row = 0; row < visible; ++row) {
            int y = listTop + row * rowHeight;
            size_t index = explorerScroll + size_t(row);
            if (index >= explorerItems.size()) break;
            const ExplorerItem& item = explorerItems[index];
            std::string label;
            if (item.directory) {
                std::string key = item.path.lexically_normal().u8string();
                label = expandedExplorerFolders.count(key) ? "[-] " : "[+] ";
            } else label = "[F] ";
            label += item.path.filename().u8string();
            int indent = scaleUi(item.depth * 12);
            size_t maxChars = size_t(std::max(4, (panelWidth - indent - scaleUi(26)) /
                                                std::max(1, uiGlyphs['W'].advance)));
            if (label.size() > maxChars) label = label.substr(0, maxChars - 3) + "...";
            if (!filePath.empty() && item.path == std::filesystem::u8path(filePath))
                drawRect(float(panelLeft + scaleUi(3)), float(y), float(panelWidth - scaleUi(12)), float(rowHeight),
                         0.18f, 0.22f, 0.25f);
            drawText(label, float(panelLeft + scaleUi(10) + indent), float(y + (rowHeight - uiLineHeight) / 2 + uiAscent),
                     item.directory ? 0.59f : fg[0], item.directory ? 0.76f : fg[1], item.directory ? 0.66f : fg[2]);
        }
        if (maxExplorerScroll() > 0) {
            int trackTop = listTop;
            int trackHeight = std::max(1, bottom - trackTop);
            int thumbHeight = std::max(scaleUi(24), int(double(trackHeight) * explorerVisibleEntries() /
                                                          std::max<size_t>(1, explorerItems.size())));
            int travel = std::max(0, trackHeight - thumbHeight);
            int thumbTop = trackTop + int(double(explorerScroll) / maxExplorerScroll() * travel);
            drawRect(float(panelLeft + panelWidth - scaleUi(8)), float(trackTop), float(scaleUi(6)), float(trackHeight), 0.07f, 0.08f, 0.10f);
            drawRect(float(panelLeft + panelWidth - scaleUi(8)), float(thumbTop), float(scaleUi(6)), float(thumbHeight),
                     draggingExplorerScrollbar ? 0.62f : 0.38f, 0.67f, 0.74f);
        }
    }

    if ((panel == PanelRedraw::All || panel == PanelRedraw::Terminal ||
         (panel == PanelRedraw::ExtraTerminal && drawingExtraTerminalPanel)) &&
        (terminalVisible || drawingExtraTerminalPanel)) {
        int left = drawingExtraTerminalPanel ? editorContentRight() : editorContentLeft();
        int top = drawingExtraTerminalPanel ? menuBarHeight() : (terminalMode ? 0 : editorContentBottom());
        int panelHeight = drawingExtraTerminalPanel ? explorerContentBottom() - top
            : (terminalMode ? height : terminalHeightPx());
        int panelWidth = drawingExtraTerminalPanel ? extraTerminalWidthPx()
            : std::max(1, editorContentRight() - left);
           drawRect(float(left), float(top), float(panelWidth), float(panelHeight), 0.07f, 0.08f, 0.10f);
           if (!terminalMode) {
              if (drawingExtraTerminalPanel)
                 drawRect(float(left), float(top), float(scaleUi(2)), float(panelHeight), 0.24f, 0.27f, 0.30f);
              drawRect(float(left), float(top), float(panelWidth), float(scaleUi(2)),
                  drawingExtraTerminalPanel && extraTerminalFocused ? 0.38f : 0.24f,
                  drawingExtraTerminalPanel && extraTerminalFocused ? 0.67f : 0.27f,
                  drawingExtraTerminalPanel && extraTerminalFocused ? 0.74f : 0.30f);
              drawText(drawingExtraTerminalPanel ? "TERMINAL 2" : "TERMINAL",
                  float(left + scaleUi(10)), float(top + uiAscent + scaleUi(8)), fg[0], fg[1], fg[2]);
           }
          const int terminalSize = activeTerminalFontSize();
          if (!ensureTerminalFontCache(terminalSize)) return;
          const Glyph* terminalGlyphs = terminalGlyphCache(terminalSize);
          const int terminalAscent = terminalFontAscent(terminalSize);
          const int terminalLineHeight = terminalFontLineHeight(terminalSize);
        int outputTop = terminalOutputTop();
        int outputBottom = terminalOutputBottom();
          int rowHeight = std::max(1, terminalLineHeight + scaleUi(3));
        int visible = std::max(0, (outputBottom - outputTop) / rowHeight);
        size_t outputSize = terminalLineCount();
        size_t end = outputSize - std::min(terminalScroll, outputSize);
        size_t first = end > size_t(visible) ? end - size_t(visible) : 0;
        for (int row = 0; row < visible && first + size_t(row) < end; ++row) {
            size_t lineIndex = first + size_t(row);
#ifdef _WIN32
            const std::string& line = terminalOutput[lineIndex];
            const std::vector<unsigned short>* colors = lineIndex < terminalOutputColors.size()
                ? &terminalOutputColors[lineIndex] : nullptr;
#else
            const std::string& line = terminalScreenMode ? terminalCurrentLine
                : (lineIndex == terminalOutput.size() ? terminalCurrentLine : terminalOutput[lineIndex]);
            const std::vector<unsigned short>* colors = terminalScreenMode ? &terminalScreenColors[lineIndex]
                : (lineIndex < terminalOutputColors.size() ? &terminalOutputColors[lineIndex]
                   : (lineIndex == terminalOutput.size() ? &terminalCurrentColors : nullptr));
#endif
            if (terminalSelectionActive
#ifndef _WIN32
                && !terminalScreenMode
#endif
            ) {
                size_t startLine = terminalSelectionAnchorLine;
                size_t startColumn = terminalSelectionAnchorColumn;
                size_t endLine = terminalSelectionEndLine;
                size_t endColumn = terminalSelectionEndColumn;
                if (startLine > endLine || (startLine == endLine && startColumn > endColumn)) {
                    std::swap(startLine, endLine);
                    std::swap(startColumn, endColumn);
                }
                if (lineIndex >= startLine && lineIndex <= endLine) {
                    size_t firstColumn = lineIndex == startLine ? std::min(startColumn, line.size()) : 0;
                    size_t lastColumn = lineIndex == endLine ? std::min(endColumn, line.size()) : line.size();
                    int selectionX = left + scaleUi(12);
                    for (size_t column = 0; column < firstColumn; ++column) {
                        unsigned char character = static_cast<unsigned char>(line[column]);
                        if (character >= 32) selectionX += terminalGlyphs[std::min<int>(character, 127)].advance;
                    }
                    int selectionWidth = 0;
                    for (size_t column = firstColumn; column < lastColumn; ++column) {
                        unsigned char character = static_cast<unsigned char>(line[column]);
                        if (character >= 32) selectionWidth += terminalGlyphs[std::min<int>(character, 127)].advance;
                    }
                    selectionWidth = std::min(selectionWidth,
                        std::max(0, left + panelWidth - scrollbarWidthPx() - selectionX));
                    if (selectionWidth > 0)
                        drawRect(float(selectionX), float(outputTop + row * rowHeight), float(selectionWidth),
                                 float(terminalLineHeight), 0.22f, 0.36f, 0.43f);
                }
            }
            static constexpr unsigned char basicColors[16][3] = {
                {0, 0, 0}, {205, 49, 49}, {13, 188, 121}, {229, 229, 16},
                {36, 114, 200}, {188, 63, 188}, {17, 168, 205}, {229, 229, 229},
                {102, 102, 102}, {241, 76, 76}, {35, 209, 139}, {245, 245, 67},
                {59, 142, 234}, {214, 112, 214}, {41, 184, 219}, {255, 255, 255}
            };
            auto colorFor = [&](unsigned short color) {
                if (color == 256) return std::array<float, 3>{0.69f, 0.73f, 0.77f};
                int red = 0, green = 0, blue = 0;
                if (color < 16) {
                    red = basicColors[color][0];
                    green = basicColors[color][1];
                    blue = basicColors[color][2];
                } else if (color < 232) {
                    static constexpr int levels[] = {0, 95, 135, 175, 215, 255};
                    int cube = int(color) - 16;
                    red = levels[cube / 36];
                    green = levels[(cube / 6) % 6];
                    blue = levels[cube % 6];
                } else {
                    red = green = blue = 8 + (int(color) - 232) * 10;
                }
                return std::array<float, 3>{red / 255.f, green / 255.f, blue / 255.f};
            };
            int textX = left + scaleUi(12);
#ifndef _WIN32
            if (terminalScreenMode) {
                const auto& screenLine = terminalScreen[lineIndex];
                for (size_t column = 0; column < screenLine.size(); ++column) {
                    if (screenLine[column] <= 32) continue;
                    const auto rgb = colorFor((*colors)[column]);
                    drawTerminalGlyph(screenLine[column], textX + int(column) * std::max(1, terminalGlyphs['W'].advance),
                        outputTop + row * rowHeight + terminalAscent, rgb[0], rgb[1], rgb[2]);
                }
                continue;
            }
#endif
            size_t textColumn = 0;
            while (textColumn < line.size()) {
                unsigned short color = colors && textColumn < colors->size() ? (*colors)[textColumn] : 256;
                size_t runEnd = textColumn + 1;
                while (runEnd < line.size() &&
                       (!colors || runEnd >= colors->size() || (*colors)[runEnd] == color)) ++runEnd;
                std::string run = line.substr(textColumn, runEnd - textColumn);
                const auto rgb = colorFor(color);
                drawTerminalText(run, float(textX), float(outputTop + row * rowHeight + terminalAscent), rgb[0], rgb[1], rgb[2]);
                for (size_t column = textColumn; column < runEnd; ++column) {
                    unsigned char character = static_cast<unsigned char>(line[column]);
                    if (character >= 32) textX += terminalGlyphs[std::min<int>(character, 127)].advance;
                }
                textColumn = runEnd;
            }
#ifndef _WIN32
            if (terminalFocused && caretVisible && terminalCursorVisible && !terminalScreenMode &&
                lineIndex == terminalOutput.size()) {
                int cursorX = left + scaleUi(12);
                for (unsigned char character : terminalCurrentLine)
                    if (character >= 32) cursorX += terminalGlyphs[std::min<int>(character, 127)].advance;
                cursorX = std::min(cursorX, left + panelWidth - scaleUi(4));
                int cursorY = outputTop + row * rowHeight + (rowHeight - terminalLineHeight) / 2;
                drawRect(float(cursorX), float(cursorY), float(scaleUi(2)), float(terminalLineHeight),
                         0.76f, 0.83f, 0.88f);
            }
#endif
        }
#ifndef _WIN32
    if (terminalScreenMode && terminalFocused) {
        int cursorX = left + scaleUi(12) + int(terminalCursorColumn) * std::max(1, terminalGlyphs['W'].advance);
        cursorX = std::min(cursorX, left + panelWidth - scaleUi(4));
        int cursorY = outputTop + int(terminalCursorRow) * rowHeight + (rowHeight - terminalLineHeight) / 2;
        if (terminalCursorVisible && caretVisible)
        drawRect(float(cursorX), float(cursorY), float(scaleUi(2)), float(terminalLineHeight),
             0.76f, 0.83f, 0.88f);
    }
    if (!terminalScreenMode && maxTerminalScroll() > 0) {
#else
    if (maxTerminalScroll() > 0) {
#endif
            int trackLeft = left + panelWidth - scrollbarWidthPx();
            int trackHeight = std::max(1, outputBottom - outputTop);
            int thumbHeight = terminalScrollbarThumbHeight(trackHeight);
            int travel = std::max(0, trackHeight - thumbHeight);
            size_t maxScroll = maxTerminalScroll();
            size_t scrollFromTop = maxScroll - std::min(terminalScroll, maxScroll);
            int thumbTop = outputTop + int(double(scrollFromTop) / maxScroll * travel);
            drawRect(float(trackLeft), float(outputTop), float(scrollbarWidthPx()), float(trackHeight),
                     0.10f, 0.11f, 0.13f);
            drawRect(float(trackLeft + scaleUi(3)), float(thumbTop),
                     float(scrollbarWidthPx() - scaleUi(6)), float(thumbHeight),
                     draggingTerminalScrollbar ? 0.62f : 0.38f,
                     draggingTerminalScrollbar ? 0.67f : 0.42f,
                     draggingTerminalScrollbar ? 0.74f : 0.49f);
        }
    }
}

void Editor::drawExtraTerminalPanel() {
    withExtraTerminalSession([&] {
        bool previous = drawingExtraTerminalPanel;
        drawingExtraTerminalPanel = true;
        terminalFocused = extraTerminalFocused;
        drawDockedPanels(PanelRedraw::ExtraTerminal);
        drawingExtraTerminalPanel = previous;
    });
}

void Editor::drawTabs() {
    int left = editorContentLeft();
    int top = menuBarHeight();
    int right = editorContentRight();
    int navWidth = tabNavigationWidth();
    int tabAreaRight = std::max(left + scaleUi(1), right - navWidth);
    size_t firstTab = std::min(tabScroll, tabs.empty() ? size_t(0) : tabs.size() - 1);
    int tabWidth = tabWidthPx();
    drawRect(float(left), float(top), float(editorContentRight() - left), float(tabBarHeight()), 0.08f, 0.09f, 0.11f);
    int x = left;
    for (size_t index = firstTab; index < tabs.size() && x + tabWidth <= tabAreaRight; ++index) {
        bool active = index == activeTab;
        drawRect(float(x), float(top + scaleUi(3)), float(tabWidth - scaleUi(2)), float(tabBarHeight() - scaleUi(3)),
                 active ? 0.15f : 0.10f, active ? 0.17f : 0.11f, active ? 0.20f : 0.13f);
        std::string label = tabs[index].filePath.empty()
            ? "Untitled" : std::filesystem::u8path(tabs[index].filePath).filename().u8string();
        size_t maxChars = size_t(std::max(4, (tabWidth - scaleUi(48)) / std::max(1, uiGlyphs['W'].advance)));
        if (label.size() > maxChars) label = label.substr(0, maxChars - 3) + "...";
        drawText(label, float(x + scaleUi(10)), float(top + (tabBarHeight() - uiLineHeight) / 2 + uiAscent),
                 active ? 0.92f : 0.66f, active ? 0.94f : 0.70f, active ? 0.97f : 0.74f);
        drawTabCloseControl(index, x, top);
        x += tabWidth;
    }
    if (navWidth > 0) {
        drawRect(float(tabAreaRight), float(top), float(navWidth), float(tabBarHeight()), 0.08f, 0.09f, 0.11f);
        drawText("<", float(tabAreaRight + scaleUi(2)), float(top + (tabBarHeight() - uiLineHeight) / 2 + uiAscent),
                 0.70f, 0.74f, 0.78f);
        drawText(">", float(tabAreaRight + scaleUi(19)), float(top + (tabBarHeight() - uiLineHeight) / 2 + uiAscent),
                 0.70f, 0.74f, 0.78f);
    }
}

void Editor::drawTabCloseControl(size_t index, int tabLeft, int top) {
    if (index >= tabs.size()) return;
    bool closeHovered = hoveredTabClose == int(index);
    int buttonSize = scaleUi(22);
    int buttonX = tabLeft + tabWidthPx() - scaleUi(28);
    int buttonY = top + (tabBarHeight() - buttonSize) / 2;
    drawRect(float(buttonX), float(buttonY), float(buttonSize), float(buttonSize),
             closeHovered ? 0.88f : 0.42f, closeHovered ? 0.18f : 0.48f,
             closeHovered ? 0.24f : 0.58f);
    drawText("X", float(tabLeft + tabWidthPx() - scaleUi(22)),
             float(top + (tabBarHeight() - uiLineHeight) / 2 + uiAscent),
             1.f, 1.f, 1.f);
}

void Editor::redrawSoftwareTabClose(size_t index) {
    if (!softwarePixels || index < tabScroll || index >= tabs.size()) return;
    int tabWidth = tabWidthPx();
    int tabLeft = editorContentLeft() + int(index - tabScroll) * tabWidth;
    int tabAreaRight = width - tabNavigationWidth();
    if (tabLeft + tabWidth > tabAreaRight) return;

    int buttonSize = scaleUi(22);
    int buttonX = tabLeft + tabWidth - scaleUi(28);
    int top = menuBarHeight();
    int buttonY = top + (tabBarHeight() - buttonSize) / 2;
    bool active = index == activeTab;
    fillSoftwareRect(buttonX, buttonY, buttonSize, buttonSize,
                     active ? 0.15f : 0.10f, active ? 0.17f : 0.11f, active ? 0.20f : 0.13f);
    drawTabCloseControl(index, tabLeft, top);
    presentSoftware(buttonX, buttonY, buttonSize, buttonSize);
}
