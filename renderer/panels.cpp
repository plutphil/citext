#include "editor.h"

#include <algorithm>
#include <cstdio>
#include <cstring>

void Editor::drawScrollbar() {
    int top = editorContentTop() + 4;
    int track = std::max(1, editorContentBottom() - top - scaleUi(8) - horizontalScrollbarHeight());
    bool showBars = pointerOverEditorArea || draggingScrollbar || draggingHorizontalScrollbar;
    if (showBars && maxScroll() > 0) {
        int thumb = scrollbarThumbHeight(track);
        int travel = std::max(0, track - thumb);
        int y = top + int(double(scroll) / maxScroll() * travel);
        int barWidth = scrollbarWidthPx();
        drawRect(float(editorContentRight() - barWidth), float(top), float(barWidth), float(track), 0.10f, 0.11f, 0.13f);
        drawRect(float(editorContentRight() - barWidth + scaleUi(3)), float(y), float(barWidth - scaleUi(6)), float(thumb),
                 draggingScrollbar ? 0.62f : 0.38f, draggingScrollbar ? 0.67f : 0.42f,
                 draggingScrollbar ? 0.74f : 0.49f);
    }

    if (showBars && maxHorizontalScroll() > 0) {
        int horizontalTop = horizontalScrollbarTop();
        int horizontalHeight = horizontalScrollbarHeight();
        int horizontalTrackLeft = horizontalScrollbarTrackLeft();
        int horizontalTrackWidth = horizontalScrollbarTrackWidth();
        int horizontalThumbWidth = horizontalScrollbarThumbWidth();
        int horizontalThumbLeft = horizontalScrollbarThumbLeft();
        drawRect(float(horizontalTrackLeft), float(horizontalTop + scaleUi(2)), float(horizontalTrackWidth),
                 float(std::max(1, horizontalHeight - scaleUi(4))), 0.10f, 0.11f, 0.13f);
        drawRect(float(horizontalThumbLeft), float(horizontalTop + scaleUi(2)), float(horizontalThumbWidth),
                 float(std::max(1, horizontalHeight - scaleUi(4))),
                 draggingHorizontalScrollbar ? 0.62f : 0.38f, draggingHorizontalScrollbar ? 0.67f : 0.42f,
                 draggingHorizontalScrollbar ? 0.74f : 0.49f);
    }
}

void Editor::drawStatusBar() {
    int barHeight = statusBarHeight();
    int top = height - barHeight;
    drawRect(0.f, float(top), float(width), float(barHeight), 0.08f, 0.09f, 0.11f);
    char status[128];
    std::snprintf(status, sizeof(status), "Frame: %.3f ms   |   %zu lines   |   %d px", lastFrameMs, lines.size(), fontSize);
    if (terminalVisible) {
        const size_t used = std::strlen(status);
        std::snprintf(status + used, sizeof(status) - used, "   |   Terminal: %d x %d chars",
            terminalColumns(), std::clamp(terminalVisibleRows(), 1, 200));
    }
    float baseline = float(top) + float(barHeight - uiLineHeight) / 2.f + uiAscent;
    drawText(status, float(scaleUi(12)), baseline, 0.72f, 0.76f, 0.81f);
}

void Editor::drawModal() {
    if (mode == Mode::Normal) return;
#if EDITOR_ENABLE_OPENGL
    if (rendererBackend() == RendererBackend::OpenGL) {
    glDisable(GL_TEXTURE_2D);
    glColor4f(0.f, 0.f, 0.f, 0.55f);
    glBegin(GL_QUADS);
    glVertex2f(0, 0); glVertex2f(float(width), 0); glVertex2f(float(width), float(height)); glVertex2f(0, float(height));
    glEnd();
    } else
#endif
    {
        fillSoftwareRect(0, 0, width, height, 0.f, 0.f, 0.f, 0.55f);
    }
    const float fg[3] = {0.92f, 0.94f, 0.97f};
    auto textWidth = [&](const std::string& s) {
        float w = 0;
        for (unsigned char ch : s) if (ch >= 32) w += float(uiGlyphs[std::min<int>(ch, 127)].advance);
        return w;
    };
    auto baselineIn = [&](int top, int h) { return float(top) + float(h - uiLineHeight) / 2.f + uiAscent; };
    if (mode == Mode::CommandPalette || mode == Mode::RestartConfirm) {
        auto layout = commandPaletteLayout();
        int left = layout.left, top = layout.top, panelWidth = layout.width;
        int panelHeight = mode == Mode::RestartConfirm ? scaleUi(144) :
                          scaleUi(92) + layout.rows * layout.rowHeight;
        auto clipped = [&](std::string value) {
            while (!value.empty() && textWidth(value) > float(panelWidth - scaleUi(32))) value.pop_back();
            return value;
        };
        drawRect(float(left), float(top), float(panelWidth), float(panelHeight), 0.12f, 0.13f, 0.16f);
        if (mode == Mode::RestartConfirm) {
            drawText("Restart program?", float(left + scaleUi(16)), baselineIn(top, scaleUi(40)), fg[0], fg[1], fg[2]);
            drawText(clipped("Unsaved changes will be lost. Terminal sessions will close."),
                     float(left + scaleUi(16)), baselineIn(top + scaleUi(40), scaleUi(28)), 1.f, 0.65f, 0.5f);
            drawText("Enter to restart, Esc to cancel", float(left + scaleUi(16)),
                     baselineIn(top + scaleUi(68), scaleUi(28)), fg[0], fg[1], fg[2]);
            for (int i = 0; i < 2; ++i) {
                int buttonLeft = left + panelWidth - scaleUi(i == 0 ? 220 : 110);
                drawRect(float(buttonLeft), float(top + scaleUi(100)), float(scaleUi(100)), float(scaleUi(32)),
                         0.24f, 0.29f, 0.35f);
                drawText(i == 0 ? "Cancel" : "Restart", float(buttonLeft + scaleUi(12)),
                         baselineIn(top + scaleUi(100), scaleUi(32)), fg[0], fg[1], fg[2]);
            }
            return;
        }
        drawText("Commands (F3 / Ctrl+Shift+P)", float(left + scaleUi(16)),
                 baselineIn(top, scaleUi(36)), fg[0], fg[1], fg[2]);
        drawRect(float(left + scaleUi(12)), float(top + scaleUi(40)), float(panelWidth - scaleUi(24)),
                 float(scaleUi(32)), 0.05f, 0.06f, 0.08f);
        std::string shown = commandQuery;
        while (!shown.empty() && textWidth(shown) > float(panelWidth - scaleUi(40))) shown.erase(0, 1);
        drawText(shown.empty() ? "Type to filter commands..." : shown, float(left + scaleUi(16)),
                 baselineIn(top + scaleUi(40), scaleUi(32)), 0.72f, 0.76f, 0.81f);
        auto matches = matchingCommands();
        int listTop = top + scaleUi(80);
        if (matches.empty())
            drawText("No matching commands", float(left + scaleUi(16)),
                     baselineIn(listTop, layout.rowHeight), 0.72f, 0.76f, 0.81f);
        for (size_t index = commandScroll; index < matches.size() && index < commandScroll + size_t(layout.rows); ++index) {
            int rowTop = listTop + int(index - commandScroll) * layout.rowHeight;
            if (index == commandSelected)
                drawRect(float(left + scaleUi(4)), float(rowTop), float(panelWidth - scaleUi(8)),
                         float(layout.rowHeight), 0.24f, 0.29f, 0.35f);
            drawText(clipped(commands[matches[index]].label), float(left + scaleUi(16)),
                     baselineIn(rowTop, layout.rowHeight), fg[0], fg[1], fg[2]);
        }
        return;
    }
    if (mode == Mode::FileDialog) {
        int left = fileDialogLeft(), top = fileDialogTop(), dialogWidth = fileDialogWidth(), dialogHeight = fileDialogHeight();
        int sidebar = std::min(scaleUi(170), dialogWidth / 3), rowHeight = scaleUi(28);
        int listTop = top + scaleUi(84);
        int listBottom = top + dialogHeight - scaleUi(fileDialogSave ? 92 : 52);
        auto clipped = [&](std::string value, int available) {
            while (!value.empty() && textWidth(value) > float(available)) value.pop_back();
            return value;
        };
        drawRect(float(left), float(top), float(dialogWidth), float(dialogHeight), 0.12f, 0.13f, 0.16f);
        drawText(fileDialogSave ? "Save file" : fileDialogFolder ? "Open folder" : "Open file", float(left + scaleUi(14)),
                 baselineIn(top, scaleUi(40)), fg[0], fg[1], fg[2]);
        drawRect(float(left + scaleUi(10)), float(top + scaleUi(44)), float(scaleUi(32)), float(scaleUi(30)), 0.24f, 0.29f, 0.35f);
        drawText("..", float(left + scaleUi(17)), baselineIn(top + scaleUi(44), scaleUi(30)), fg[0], fg[1], fg[2]);
        drawRect(float(left + scaleUi(48)), float(top + scaleUi(44)), float(std::max(1, dialogWidth - scaleUi(58))), float(scaleUi(30)), 0.05f, 0.06f, 0.08f);
        drawText(clipped(fileDialogPath.u8string(), dialogWidth - scaleUi(72)), float(left + scaleUi(54)),
                 baselineIn(top + scaleUi(44), scaleUi(30)), fg[0], fg[1], fg[2]);
        drawRect(float(left + sidebar), float(listTop), float(scaleUi(1)), float(std::max(1, listBottom - listTop)), 0.3f, 0.32f, 0.36f);
        for (size_t index = 0; index < fileDialogPlaces.size(); ++index) {
            int rowTop = listTop + int(index) * rowHeight;
            if (rowTop + rowHeight > listBottom) break;
            drawText(clipped(fileDialogPlaces[index].first, sidebar - scaleUi(16)), float(left + scaleUi(8)),
                     baselineIn(rowTop, rowHeight), fg[0], fg[1], fg[2]);
        }
        for (size_t index = fileDialogScroll; index < fileDialogEntries.size(); ++index) {
            int rowTop = listTop + int(index - fileDialogScroll) * rowHeight;
            if (rowTop + rowHeight > listBottom) break;
            if (index == fileDialogSelected)
                drawRect(float(left + sidebar + scaleUi(4)), float(rowTop), float(dialogWidth - sidebar - scaleUi(8)), float(rowHeight), 0.24f, 0.29f, 0.35f);
            std::string label = (fileDialogEntries[index].directory ? "[+] " : "    ") + fileDialogEntries[index].path.filename().u8string();
            drawText(clipped(label, dialogWidth - sidebar - scaleUi(20)), float(left + sidebar + scaleUi(10)),
                     baselineIn(rowTop, rowHeight), fg[0], fg[1], fg[2]);
        }
        if (fileDialogTask.valid() || !fileDialogError.empty()) {
            std::string status = fileDialogTask.valid() ? "Loading..." : fileDialogError;
            drawText(clipped(status, dialogWidth - sidebar - scaleUi(20)), float(left + sidebar + scaleUi(10)),
                     baselineIn(listTop, rowHeight), 1.f, 0.65f, 0.5f);
        }
        if (fileDialogSave) {
            int nameTop = top + dialogHeight - scaleUi(80);
            drawRect(float(left + sidebar + scaleUi(8)), float(nameTop), float(dialogWidth - sidebar - scaleUi(16)),
                     float(scaleUi(30)), 0.05f, 0.06f, 0.08f);
            std::string shownName = clipped(fileDialogName, dialogWidth - sidebar - scaleUi(28));
            int nameX = left + sidebar + scaleUi(14);
            drawText(shownName, float(nameX), baselineIn(nameTop, scaleUi(30)), fg[0], fg[1], fg[2]);
            drawRect(float(nameX) + textWidth(shownName), float(nameTop + scaleUi(6)),
                     float(scaleUi(2)), float(scaleUi(18)), 0.72f, 0.86f, 1.f);
        }
        int buttonTop = top + dialogHeight - scaleUi(40);
        drawRect(float(left + dialogWidth - scaleUi(196)), float(buttonTop), float(scaleUi(88)), float(scaleUi(30)), 0.24f, 0.26f, 0.30f);
        drawText("Cancel", float(left + dialogWidth - scaleUi(180)), baselineIn(buttonTop, scaleUi(30)), fg[0], fg[1], fg[2]);
        drawRect(float(left + dialogWidth - scaleUi(100)), float(buttonTop), float(scaleUi(90)), float(scaleUi(30)), 0.20f, 0.40f, 0.36f);
        drawText(fileDialogFolder ? "Select" : fileDialogSave ? "Save" : "Open",
                 float(left + dialogWidth - scaleUi(82)), baselineIn(buttonTop, scaleUi(30)), fg[0], fg[1], fg[2]);
        return;
    }
    if (mode == Mode::Open || mode == Mode::OpenFolder) {
        int w = std::min(scaleUi(600), width - scaleUi(40)), px = (width - w) / 2, py = menuBarHeight() + scaleUi(40);
        drawRect(float(px), float(py), float(w), float(scaleUi(96)), 0.12f, 0.13f, 0.16f);
        drawText(mode == Mode::Open ? "Open file (Enter to open, Esc to cancel)"
                                    : "Open folder (Enter to open, Esc to cancel)",
                 float(px + scaleUi(12)), baselineIn(py + scaleUi(4), scaleUi(28)), fg[0], fg[1], fg[2]);
        drawRect(float(px + scaleUi(12)), float(py + scaleUi(38)), float(w - scaleUi(24)), float(scaleUi(30)), 0.05f, 0.06f, 0.08f);
        std::string shown = promptText;
        drawText(shown, float(px + scaleUi(20)), baselineIn(py + scaleUi(38), scaleUi(30)), fg[0], fg[1], fg[2]);
        drawRect(float(px + scaleUi(22)) + textWidth(shown), float(py + scaleUi(44)), float(scaleUi(2)), float(scaleUi(18)), 0.72f, 0.86f, 1.f);
        if (!promptError.empty()) drawText(promptError, float(px + scaleUi(12)), baselineIn(py + scaleUi(70), scaleUi(24)), 1.f, 0.56f, 0.44f);
        return;
    }
    int panelWidth = scaleUi(kPanelWidth), panelHeight = scaleUi(kPanelHeight);
    int rowHeight = scaleUi(kSettingsRowHeight);
    int px = (width - panelWidth) / 2, py = (height - panelHeight) / 2;
    drawRect(float(px), float(py), float(panelWidth), float(panelHeight), 0.12f, 0.13f, 0.16f);
    drawText("Settings", float(px + scaleUi(16)), baselineIn(py + scaleUi(8), scaleUi(32)), fg[0], fg[1], fg[2]);
    int closeSize = scaleUi(28);
    int closeX = px + panelWidth - scaleUi(36);
    drawRect(float(closeX), float(py + scaleUi(4)), float(closeSize), float(closeSize), 0.20f, 0.22f, 0.26f);
    drawText("X", float(closeX + scaleUi(9)), baselineIn(py + scaleUi(4), closeSize), fg[0], fg[1], fg[2]);
    const char* names[] = {"Font size", "Tab width", "Blinking caret", "Highlight current line", "UI zoom", "UI font size", "Caret width", "Scrollbar width", "Text padding", "Line numbers", "Active renderer", "Renderer next launch", "File dialog", "Layout"};
    std::string values[] = {std::to_string(fontSize), std::to_string(tabWidth), blinkEnabled ? "On" : "Off",
                            highlightLine ? "On" : "Off", std::to_string(uiZoomPercent) + "%",
                            std::to_string(uiFontSize) + " px", std::to_string(caretWidth) + " px",
                            std::to_string(scrollbarWidth) + " px", std::to_string(textPadding) + " px",
                            lineNumbers ? "On" : "Off",
                            rendererBackend() == RendererBackend::Software ? "Software" : "OpenGL",
                            preferredSoftware ? "Software" : "OpenGL", internalFileDialog ? "Internal" : "Native",
                            threeColumnLayout ? "Three columns" : "Current"};
    for (int i = 0; i < kSettingsRows; ++i) {
        int top = py + scaleUi(48) + i * rowHeight;
        if (i == settingsRow)
            drawRect(float(px + scaleUi(4)), float(top), float(panelWidth - scaleUi(8)), float(rowHeight - scaleUi(2)), 0.24f, 0.29f, 0.35f);
        float baseline = baselineIn(top, rowHeight);
        drawText(names[i], float(px + scaleUi(16)), baseline, fg[0], fg[1], fg[2]);
        int boxX = px + panelWidth - scaleUi(130);
        if (i == 9) {
            int checkSize = scaleUi(18);
            int checkX = boxX + (scaleUi(120) - checkSize) / 2;
            drawRect(float(checkX), float(top) + float(rowHeight - checkSize) / 2.f, float(checkSize), float(checkSize),
                     0.05f, 0.06f, 0.08f);
            if (lineNumbers)
                drawText("x", float(checkX + scaleUi(5)), baseline, fg[0], fg[1], fg[2]);
        } else if (i == 10) {
            drawText(values[i], float(boxX + scaleUi(60)) - textWidth(values[i]) / 2.f, baseline, fg[0], fg[1], fg[2]);
        } else {
            drawRect(float(boxX), float(top + scaleUi(4)), float(scaleUi(120)), float(rowHeight - scaleUi(10)), 0.05f, 0.06f, 0.08f);
            drawText("<", float(boxX + scaleUi(8)), baseline, fg[0], fg[1], fg[2]);
            drawText(">", float(boxX + scaleUi(104)), baseline, fg[0], fg[1], fg[2]);
            drawText(values[i], float(boxX + scaleUi(60)) - textWidth(values[i]) / 2.f, baseline, fg[0], fg[1], fg[2]);
        }
    }
}

void Editor::drawMenus() {
    int bar = menuBarHeight();
    int menuItemHeight = menuItemHeightPx();
    int menuWidth = menuWidthPx();
    int fileX = scaleUi(8), viewX = scaleUi(72);
    drawRect(0, 0, float(width), float(bar), 0.08f, 0.09f, 0.11f);
    if (menuOpen == 0 || hoveredMenu == 0) drawRect(float(fileX), float(scaleUi(3)), float(scaleUi(60)), float(bar - scaleUi(6)), 0.20f, 0.22f, 0.26f);
    if (menuOpen == 1 || hoveredMenu == 1) drawRect(float(viewX), float(scaleUi(3)), float(scaleUi(76)), float(bar - scaleUi(6)), 0.20f, 0.22f, 0.26f);
    float baseline = float(bar - uiLineHeight) / 2.f + uiAscent;
    drawText("File", float(scaleUi(18)), baseline, 0.92f, 0.94f, 0.97f);
    drawText("View", float(scaleUi(84)), baseline, 0.92f, 0.94f, 0.97f);
    if (menuOpen < 0) return;
    const char* fileItems[] = {"Open    Ctrl+O", "Save    Ctrl+S", "Save As...", "Open Folder...", "Settings", "Quit"};
    const char* viewItems[] = {"Zoom in", "Zoom out", "Reset zoom", "UI zoom in", "UI zoom out", "Reset UI zoom", "Line numbers", "Line wrap", "File explorer", "Terminal", "Explorer on right"};
    int count = menuOpen == 0 ? 6 : 11;
    int x = menuOpen == 0 ? fileX : viewX;
    int y = bar;
    drawRect(float(x), float(y), float(menuWidth), float(count * menuItemHeight), 0.12f, 0.13f, 0.16f);
    if (hoveredMenuItem >= 0)
        drawRect(float(x + scaleUi(2)), float(y + hoveredMenuItem * menuItemHeight + scaleUi(1)), float(menuWidth - scaleUi(4)),
                 float(menuItemHeight - scaleUi(2)), 0.24f, 0.29f, 0.35f);
    for (int i = 0; i < count; ++i) {
        float itemBaseline = float(y + i * menuItemHeight) + float(menuItemHeight - uiLineHeight) / 2.f + uiAscent;
        if (menuOpen == 0) drawText(fileItems[i], float(x + scaleUi(10)), itemBaseline, 0.92f, 0.94f, 0.97f);
        else if (i >= 6) {
            drawText(viewItems[i], float(x + scaleUi(10)), itemBaseline, 0.92f, 0.94f, 0.97f);
            int checkSize = scaleUi(16);
            int checkX = x + menuWidth - scaleUi(26);
            int checkY = y + i * menuItemHeight + (menuItemHeight - checkSize) / 2;
            drawRect(float(checkX), float(checkY), float(checkSize), float(checkSize), 0.05f, 0.06f, 0.08f);
            if ((i == 6 && lineNumbers) || (i == 7 && lineWrap) ||
                (i == 8 && explorerVisible) || (i == 9 && terminalVisible) ||
                (i == 10 && explorerOnRight))
                drawText("x", float(checkX + scaleUi(4)), itemBaseline, 0.92f, 0.94f, 0.97f);
        } else drawText(viewItems[i], float(x + scaleUi(10)), itemBaseline, 0.92f, 0.94f, 0.97f);
    }
}

