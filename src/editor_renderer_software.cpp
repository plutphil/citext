#include "editor.h"

#include <cstdio>
#include <algorithm>

bool Editor::beginSoftwareFrame() {
    if (!ensureSoftwareImage() || !softwarePixels) return false;
    std::fill_n(softwarePixels, size_t(width) * height, 0u);
    return true;
}

void Editor::endSoftwareFrame() {
    presentSoftware();
}

void Editor::drawSoftwareGlyph(const Glyph& glyph, int x, int y, float r, float g, float b,
                               int clipLeft, int clipRight) {
    if (clipRight < 0) clipRight = width;
    for (int glyphY = 0; glyphY < glyph.height; ++glyphY) {
        int targetY = y + glyphY;
        if (targetY < 0 || targetY >= height) continue;
        for (int glyphX = 0; glyphX < glyph.width; ++glyphX) {
            int targetX = x + glyphX;
            if (targetX < std::max(0, clipLeft) || targetX >= std::min(width, clipRight)) continue;
            unsigned char alpha = glyph.coverage[size_t(glyphY) * glyph.width + glyphX];
            if (!alpha) continue;
            size_t index = size_t(targetY) * width + targetX;
            unsigned int background = softwarePixels[index];
            float opacity = float(alpha) / 255.f;
            int red = int((background >> 16 & 0xffu) * (1.f - opacity) + r * 255.f * opacity);
            int green = int((background >> 8 & 0xffu) * (1.f - opacity) + g * 255.f * opacity);
            int blue = int((background & 0xffu) * (1.f - opacity) + b * 255.f * opacity);
            softwarePixels[index] = (unsigned(red) << 16) | (unsigned(green) << 8) | unsigned(blue);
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
    for (int row = top; row < bottom; ++row) {
        for (int column = left; column < right; ++column) {
            size_t index = size_t(row) * width + column;
            if (alpha >= 1.f) softwarePixels[index] = foreground;
            else {
                unsigned int background = softwarePixels[index];
                float opacity = std::clamp(alpha, 0.f, 1.f);
                int outRed = int((background >> 16 & 0xffu) * (1.f - opacity) + red * opacity);
                int outGreen = int((background >> 8 & 0xffu) * (1.f - opacity) + green * opacity);
                int outBlue = int((background & 0xffu) * (1.f - opacity) + blue * opacity);
                softwarePixels[index] = (unsigned(outRed) << 16) | (unsigned(outGreen) << 8) | unsigned(outBlue);
            }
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