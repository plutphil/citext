#include "editor.h"

#include <cstdio>
#include <algorithm>
#include <thread>

bool Editor::beginSoftwareFrame() {
    if (!ensureSoftwareImage() || !softwarePixels) return false;
    caretBackground.pixels.clear();
    std::fill_n(softwarePixels, size_t(width) * height, 0u);
    return true;
}

void Editor::endSoftwareFrame() {
    presentSoftware();
}

bool Editor::redrawSoftwarePanel(PanelRedraw panel) {
    if (!softwarePixels || mode != Mode::Normal || menuOpen >= 0 || terminalMode) return false;
    int left = 0, top = 0, panelWidth = 0, panelHeight = 0;
    switch (panel) {
        case PanelRedraw::Explorer:
            if (!explorerVisible) return false;
            left = explorerPanelLeftPx();
            top = menuBarHeight();
            panelWidth = explorerWidthPx();
            panelHeight = explorerContentBottom() - top;
            break;
        case PanelRedraw::Terminal:
            if (!terminalVisible) return false;
            left = editorContentLeft();
            top = editorContentBottom();
            panelWidth = editorContentRight() - left;
            panelHeight = explorerContentBottom() - top;
            break;
        case PanelRedraw::ExtraTerminal:
            if (!threeColumnLayout) return false;
            left = editorContentRight();
            top = menuBarHeight();
            panelWidth = extraTerminalWidthPx();
            panelHeight = explorerContentBottom() - top;
            break;
        default:
            return false;
    }
    if (panelWidth <= 0 || panelHeight <= 0) return false;
    drawDockedPanels(panel);
    presentSoftware(left, top, panelWidth, panelHeight);
    return true;
}

void Editor::redrawSoftwareStatusBar() {
    const int barHeight = statusBarHeight();
    if (!softwarePixels || barHeight <= 0 || mode != Mode::Normal) return;
    const int top = height - barHeight;
    drawStatusBar();
    presentSoftware(0, top, width, barHeight);
}

void Editor::presentSoftware(int x, int y, int w, int h) {
    if (!ensureSoftwareImage()) return;
    if (w <= 0 || h <= 0) {
        x = y = 0;
        w = width;
        h = height;
    }
    const int left = std::clamp(x, 0, width);
    const int top = std::clamp(y, 0, height);
    const int right = std::clamp(x + w, left, width);
    const int bottom = std::clamp(y + h, top, height);
    w = right - left;
    h = bottom - top;
    if (w == 0 || h == 0) return;
    std::fprintf(stderr, "Repaint area: software x=%d y=%d w=%d h=%d\n", left, top, w, h);
    if (debugRedraw) {
        std::vector<unsigned int> saved(size_t(w) * h);
        for (int row = 0; row < h; ++row)
            std::copy_n(softwarePixels + size_t(top + row) * width + left, w, saved.data() + size_t(row) * w);
        fillSoftwareRect(left, top, w, h, 1.f, 0.f, 0.65f);
        presentSoftwareRegion(left, top, w, h);
        std::this_thread::sleep_for(std::chrono::milliseconds(40));
        for (int row = 0; row < h; ++row)
            std::copy_n(saved.data() + size_t(row) * w, w, softwarePixels + size_t(top + row) * width + left);
    }
    presentSoftwareRegion(left, top, w, h);
}

bool Editor::redrawSoftwareCaret() {
    const auto& background = caretBackground;
    if (!softwarePixels || background.pixels.empty() || mode != Mode::Normal || menuOpen >= 0 ||
        terminalMode || background.line != cursorLine || background.scroll != scroll ||
        background.horizontalScroll != horizontalScroll ||
        (!partialRedrawCaret && background.column != cursorColumn))
        return false;
    const int x = background.x, y = background.y, w = background.width, h = background.height;
    for (int row = 0; row < h; ++row)
        std::copy_n(background.pixels.data() + size_t(row) * w, w,
                    softwarePixels + size_t(y + row) * width + x);
    if (partialRedrawCaret) drawCaret();
    else if (caretVisible) fillSoftwareRect(x, y, w, h, 1.f, 1.f, 1.f);
    presentSoftware(x, y, w, h);
    if (!caretBackground.pixels.empty() && (caretBackground.x != x || caretBackground.y != y))
        presentSoftware(caretBackground.x, caretBackground.y, caretBackground.width, caretBackground.height);
    return true;
}

void Editor::drawSoftwareGlyph(const Glyph& glyph, int x, int y, float r, float g, float b,
                               int clipLeft, int clipRight) {
    if (clipRight < 0) clipRight = width;
    const int startX = std::max(0, clipLeft - x);
    const int endX = std::min({glyph.width, width - x, clipRight - x});
    const int startY = std::max(0, -y);
    const int endY = std::min(glyph.height, height - y);
    if (startX >= endX || startY >= endY) return;
    for (const GlyphRun& run : glyph.visibleRuns) {
        if (run.y < startY || run.y >= endY) continue;
        const int runStart = std::max<int>(run.xStart, startX);
        const int runEnd = std::min<int>(run.xEnd, endX);
        if (runStart >= runEnd) continue;
        const int targetY = y + run.y;
        unsigned int* destination = softwarePixels + size_t(targetY) * width + x + runStart;
        const unsigned char* coverage = glyph.coverage.data() + size_t(run.y) * glyph.width;
        for (int glyphX = runStart; glyphX < runEnd; ++glyphX) {
            const unsigned char alpha = coverage[glyphX];
            unsigned int background = destination[glyphX - runStart];
            float opacity = float(alpha) / 255.f;
            int red = int((background >> 16 & 0xffu) * (1.f - opacity) + r * 255.f * opacity);
            int green = int((background >> 8 & 0xffu) * (1.f - opacity) + g * 255.f * opacity);
            int blue = int((background & 0xffu) * (1.f - opacity) + b * 255.f * opacity);
            destination[glyphX - runStart] = (unsigned(red) << 16) | (unsigned(green) << 8) | unsigned(blue);
        }
    }
}

void Editor::fillSoftwareRect(int x, int y, int w, int h, float r, float g, float b, float alpha) {
    int left = std::clamp(x, 0, width), top = std::clamp(y, 0, height);
    int right = std::clamp(x + w, 0, width), bottom = std::clamp(y + h, 0, height);
    unsigned int red = unsigned(std::clamp(r, 0.f, 1.f) * 255.f);
    unsigned int green = unsigned(std::clamp(g, 0.f, 1.f) * 255.f);
    unsigned int blue = unsigned(std::clamp(b, 0.f, 1.f) * 255.f);
    unsigned int foreground = (red << 16) | (green << 8) | blue;
    if (left >= right || top >= bottom) return;
    if (alpha >= 1.f) {
        for (int row = top; row < bottom; ++row)
            std::fill_n(softwarePixels + size_t(row) * width + left, right - left, foreground);
        return;
    }
    float opacity = std::clamp(alpha, 0.f, 1.f);
    float inverseOpacity = 1.f - opacity;
    for (int row = top; row < bottom; ++row) {
        for (int column = left; column < right; ++column) {
            size_t index = size_t(row) * width + column;
            unsigned int background = softwarePixels[index];
            int outRed = int((background >> 16 & 0xffu) * inverseOpacity + red * opacity);
            int outGreen = int((background >> 8 & 0xffu) * inverseOpacity + green * opacity);
            int outBlue = int((background & 0xffu) * inverseOpacity + blue * opacity);
            softwarePixels[index] = (unsigned(outRed) << 16) | (unsigned(outGreen) << 8) | unsigned(outBlue);
        }
    }
}

bool Editor::initializeSoftware() {
    auto initStart = Clock::now();
#ifndef _WIN32
    if (!gc) gc = XCreateGC(display, window, 0, nullptr);
#endif
    if (
#ifndef _WIN32
        !gc ||
#endif
        !buildGlyphCache(fontSize, glyphs, false, &ascent, &lineHeight) ||
        !buildGlyphCache(uiFontSize, uiGlyphs, true, &uiAscent, &uiLineHeight)) return false;
    softwareReady = true;
    rendererInitDuration = elapsed(initStart);
    std::printf("Software renderer + glyph cache ready: %.3f ms after window shown (%.3f ms total)\n",
                elapsed(windowShownAt), elapsed(start));
    return true;
}