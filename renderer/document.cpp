#include "editor.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <thread>

void Editor::draw() {
    std::fprintf(stderr, "Repaint area: full window x=0 y=0 w=%d h=%d backend=%s\n",
        width, height, rendererBackend() == RendererBackend::Software ? "software" : "OpenGL");
    const bool measureSoftwareFrame = rendererBackend() == RendererBackend::Software && benchmarkTimings;
    const auto softwareDrawStart = measureSoftwareFrame ? Clock::now() : Clock::time_point{};
    if (!beginRendererFrame()) return;
    if (!terminalMode) {
        drawEditorContents();
        drawStatusBar();
    }
    drawDockedPanels();
    if (!terminalMode) {
        drawTabs();
        drawMenus();
        drawModal();
    }
    if (measureSoftwareFrame) {
        lastSoftwareDrawMs = elapsed(softwareDrawStart);
        auto presentStart = Clock::now();
        endRendererFrame();
        lastSoftwarePresentMs = elapsed(presentStart);
    } else {
        endRendererFrame();
    }
    if (!firstPaintLogged) {
        firstPaintLogged = true;
    #ifdef _WIN32
        const char* rendererName = rendererBackend() == RendererBackend::Software ? "software" : "GL";
    #else
        const char* rendererName = rendererBackend() == RendererBackend::Software ? "X11 software" : "GL";
    #endif
        std::printf("First frame presented: %.3f ms after window shown; %s/cache init %.3f ms\n",
                elapsed(windowShownAt), rendererName, rendererInitDuration);
    }
}

void Editor::drawEditorContents() {
    scroll = std::min(scroll, maxScroll());
    bool blockComment = false;
    if (!lineWrap) {
        for (size_t row = 0; row < scroll && row < lines.size(); ++row)
            syntaxColors(lines[row], blockComment);
        for (size_t row = scroll; row < lines.size() && row < scroll + size_t(visibleRows() + 2); ++row)
            drawLine(row, blockComment);
    } else if (!lines.empty()) {
        auto first = visualRowPosition(scroll);
        for (size_t row = 0; row < first.first; ++row) syntaxColors(lines[row], blockComment);
        size_t activeLine = first.first;
        bool lineStartBlockComment = blockComment;
        size_t visualEnd = std::min(totalVisualRows(), scroll + size_t(visibleRows() + 2));
        for (size_t visualRow = scroll; visualRow < visualEnd; ++visualRow) {
            auto position = visualRowPosition(visualRow);
            if (position.first != activeLine) {
                blockComment = lineStartBlockComment;
                syntaxColors(lines[activeLine], blockComment);
                for (size_t row = activeLine + 1; row < position.first; ++row)
                    syntaxColors(lines[row], blockComment);
                activeLine = position.first;
                lineStartBlockComment = blockComment;
            }
            size_t endColumn = wrappedSegmentEnd(position.first, position.second);
            bool segmentBlockComment = lineStartBlockComment;
            drawLine(position.first, segmentBlockComment, visualRow, position.second, endColumn,
                     position.second == 0);
            if (endColumn >= lines[position.first].size()) lineStartBlockComment = segmentBlockComment;
        }
    }

    drawScrollbar();
    if (menuOpen < 0) drawCaret();
}

void Editor::drawCaretLine() {
    if (mode != Mode::Normal || menuOpen >= 0) return;
    if (dirty) {
        renderIfDirty();
        return;
    }
    if (rendererBackend() == RendererBackend::Software && redrawSoftwareCaret()) return;
    if (lineWrap) {
        dirty = true;
        renderIfDirty();
        return;
    }
    if (cursorLine < scroll || cursorLine >= scroll + size_t(visibleRows())) return;
    if (explorerVisible || terminalVisible) {
        dirty = true;
        renderIfDirty();
        return;
    }
#if EDITOR_ENABLE_OPENGL && !defined(_WIN32)
    // Front-buffer drawing is unreliable under Windows DWM; fall through to a full redraw there.
    if (rendererBackend() == RendererBackend::OpenGL && !debugRedraw) {
    if (!glReady) return;
    bool blockComment = false;
    for (size_t row = 0; row < cursorLine; ++row) syntaxColors(lines[row], blockComment);
    int top = editorContentTop() + textPaddingPx() + int(cursorLine - scroll) * lineHeight;
#ifdef _WIN32
    wglMakeCurrent(deviceContext, context);
#else
    glXMakeCurrent(display, window, context);
#endif
    // Repaint just this line in the visible buffer; no swap, no full redraw.
    glDrawBuffer(GL_FRONT);
    glEnable(GL_SCISSOR_TEST);
    glScissor(0, height - top - lineHeight, width - scrollbarWidthPx(), lineHeight);
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    glOrtho(0, width, height, 0, -1, 1);
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();
    glDisable(GL_TEXTURE_2D);
    drawRect(0.f, float(top), float(width - scrollbarWidthPx()), float(lineHeight), 0.f, 0.f, 0.f);
    drawLine(cursorLine, blockComment);
    if (caretVisible) drawCaret();
    glFlush();
    glDisable(GL_SCISSOR_TEST);
    glDrawBuffer(GL_BACK);
    return;
    }
#endif
    if (rendererBackend() == RendererBackend::Software && softwareReady && redrawSoftwareLine(cursorLine)) return;
    dirty = true;
    renderIfDirty();
}

void Editor::drawLine(size_t row, bool& blockComment, size_t visualRow, size_t segmentStartColumn,
                      size_t segmentEndColumn, bool firstVisualRow) {
    bool wrappedDraw = visualRow != static_cast<size_t>(-1);
    size_t displayRow = wrappedDraw ? visualRow : row;
    if (row == cursorLine && highlightLine && menuOpen < 0 &&
        (!wrappedDraw || visualRowForPosition(cursorLine, cursorColumn) == visualRow))
        drawRect(float(editorContentLeft()), float(editorContentTop() + textPaddingPx() + (displayRow - scroll) * lineHeight),
               float(editorContentRight() - scrollbarWidthPx() - editorContentLeft()), float(lineHeight), 0.13f, 0.13f, 0.13f);
    float baseline = float((displayRow - scroll) * lineHeight + editorContentTop() + ascent + textPaddingPx());
    int rowTop = editorContentTop() + textPaddingPx() + int(displayRow - scroll) * lineHeight;
#if EDITOR_ENABLE_OPENGL
    if (rendererBackend() == RendererBackend::OpenGL) {
        glEnable(GL_TEXTURE_2D);
        glBindTexture(GL_TEXTURE_2D, atlas);
    }
#endif
    std::vector<int> colors = syntaxColors(lines[row], blockComment);
    int textLeft = textContentLeft();
    int textRight = editorContentRight() - scrollbarWidthPx() - textPaddingPx();
    float x = float(textLeft - (wrappedDraw ? 0 : horizontalScroll));
    size_t startLine = selectionAnchorLine, startColumn = selectionAnchorColumn;
    size_t endLine = cursorLine, endColumn = cursorColumn;
    if (startLine > endLine || (startLine == endLine && startColumn > endColumn)) {
        std::swap(startLine, endLine);
        std::swap(startColumn, endColumn);
    }
    segmentEndColumn = std::min(segmentEndColumn, lines[row].size());
    for (size_t column = segmentStartColumn; column < segmentEndColumn; ++column) {
        unsigned char ch = static_cast<unsigned char>(lines[row][column]);
        float advance = ch >= 32 && ch <= 126 ? float(glyphs[ch].advance) : float(fontSize) / 2.f;
        bool selected = hasSelection() &&
                        (row > startLine || (row == startLine && column >= startColumn)) &&
                        (row < endLine || (row == endLine && column < endColumn));
        if (selected) {
            float selectionLeft = std::max(float(textLeft), x);
            float selectionRight = std::min(float(textRight), x + advance);
            if (rendererBackend() == RendererBackend::Software && selectionRight > selectionLeft)
                fillSoftwareRect(int(selectionLeft), rowTop, std::max(1, int(selectionRight - selectionLeft)), lineHeight - 2,
                                 0.20f, 0.43f, 0.68f);
#if EDITOR_ENABLE_OPENGL
            else if (selectionRight > selectionLeft)
                drawRect(selectionLeft, float(rowTop), selectionRight - selectionLeft, float(lineHeight - 2),
                         0.20f, 0.43f, 0.68f);
#endif
        }
        if (ch >= 32) {
            const Glyph& glyph = glyphs[std::min<int>(ch, 127)];
            const float x0 = x + glyph.left;
            const float y0 = baseline - glyph.top;
            const float clippedLeft = std::max(float(textLeft), x0);
            const float clippedRight = std::min(float(textRight), x0 + glyph.width);
#if EDITOR_ENABLE_OPENGL
            const float x1 = clippedRight;
            const float y1 = y0 + glyph.height;
#endif
            if (rendererBackend() == RendererBackend::Software && clippedRight > clippedLeft) {
                static const float syntaxRgb[][3] = {
                    {0.92f, 0.94f, 0.97f}, {0.38f, 0.72f, 1.00f}, {0.44f, 0.86f, 0.67f},
                    {1.00f, 0.77f, 0.40f}, {0.82f, 0.67f, 1.00f}, {0.48f, 0.55f, 0.63f},
                    {1.00f, 0.56f, 0.44f}
                };
                const float* color = syntaxRgb[std::clamp(selected ? 0 : colors[column], 0, 6)];
                drawSoftwareGlyph(glyph, int(x0), int(y0), color[0], color[1], color[2], textLeft, textRight);
            }
#if EDITOR_ENABLE_OPENGL
            else if (clippedRight > clippedLeft) {
                float clippedU0 = glyph.u0 + (clippedLeft - x0) / glyph.width * (glyph.u1 - glyph.u0);
                float clippedU1 = glyph.u0 + (clippedRight - x0) / glyph.width * (glyph.u1 - glyph.u0);
                setSyntaxColor(selected ? 0 : colors[column]);
                glBegin(GL_QUADS);
                glTexCoord2f(clippedU0, glyph.v0); glVertex2f(clippedLeft, y0);
                glTexCoord2f(clippedU1, glyph.v0); glVertex2f(x1, y0);
                glTexCoord2f(clippedU1, glyph.v1); glVertex2f(x1, y1);
                glTexCoord2f(clippedU0, glyph.v1); glVertex2f(clippedLeft, y1);
                glEnd();
            }
#endif
        }
        x += advance;
        if (x >= editorContentRight() - scrollbarWidthPx() - textPaddingPx()) break;
    }
    if (hasSelection() && row >= startLine && row < endLine && x < textRight &&
        (!wrappedDraw || segmentEndColumn == lines[row].size())) {
        float newlineWidth = float(fontSize) / 2.f;
        float selectionLeft = std::max(float(textLeft), x);
        float selectionRight = std::min(float(textRight), x + newlineWidth);
        if (rendererBackend() == RendererBackend::Software && selectionRight > selectionLeft)
            fillSoftwareRect(int(selectionLeft), rowTop, int(selectionRight - selectionLeft), lineHeight - 2,
                             0.20f, 0.43f, 0.68f);
#if EDITOR_ENABLE_OPENGL
        else if (selectionRight > selectionLeft)
            drawRect(selectionLeft, float(rowTop), selectionRight - selectionLeft, float(lineHeight - 2),
                     0.20f, 0.43f, 0.68f);
#endif
    }
    if (lineNumbers && firstVisualRow) {
        int gutterRight = editorContentLeft() + textPaddingPx() * 2 + lineNumberGutterWidth();
        drawRect(float(editorContentLeft()), float(rowTop),
             float(textPaddingPx() * 2 + lineNumberGutterWidth() + scaleUi(6)), float(lineHeight),
             0.07f, 0.08f, 0.10f);
        std::string number = std::to_string(row + 1);
        int numberWidth = 0;
        for (unsigned char ch : number) numberWidth += glyphs[ch].advance;
        int numberX = gutterRight - textPaddingPx() - numberWidth;
        for (unsigned char ch : number) {
            const Glyph& glyph = glyphs[ch];
            int glyphX = numberX + glyph.left;
            int glyphY = int(baseline) - glyph.top;
            if (rendererBackend() == RendererBackend::Software) {
                drawSoftwareGlyph(glyph, glyphX, glyphY, 0.48f, 0.55f, 0.63f);
            }
#if EDITOR_ENABLE_OPENGL
            else {
                glEnable(GL_TEXTURE_2D);
                glBindTexture(GL_TEXTURE_2D, atlas);
                glColor3f(0.48f, 0.55f, 0.63f);
                glBegin(GL_QUADS);
                glTexCoord2f(glyph.u0, glyph.v0); glVertex2i(glyphX, glyphY);
                glTexCoord2f(glyph.u1, glyph.v0); glVertex2i(glyphX + glyph.width, glyphY);
                glTexCoord2f(glyph.u1, glyph.v1); glVertex2i(glyphX + glyph.width, glyphY + glyph.height);
                glTexCoord2f(glyph.u0, glyph.v1); glVertex2i(glyphX, glyphY + glyph.height);
                glEnd();
            }
#endif
            numberX += glyph.advance;
        }
    }
}

void Editor::drawCaret() {
    if (rendererBackend() == RendererBackend::Software) caretBackground.pixels.clear();
    size_t cursorVisualRow = visualRowForPosition(cursorLine, cursorColumn);
    if (cursorVisualRow >= scroll && cursorVisualRow < scroll + size_t(visibleRows())) {
        auto visualPosition = visualRowPosition(cursorVisualRow);
        int segmentX = lineWrap ? textPixelWidth(cursorLine, cursorColumn) - textPixelWidth(cursorLine, visualPosition.second)
                                : textPixelWidth(cursorLine, cursorColumn) - horizontalScroll;
        float cursorX = float(textContentLeft() + segmentX);
        float cursorY = float((cursorVisualRow - scroll) * lineHeight + editorContentTop() + textPaddingPx());
        if (rendererBackend() == RendererBackend::Software) {
            const int left = std::max(int(cursorX), textContentLeft());
            const int top = std::max(int(cursorY), editorContentTop());
            const int right = std::min(int(cursorX) + caretWidth, editorContentRight() - scrollbarWidthPx());
            const int bottom = std::min(int(cursorY) + lineHeight - 2, editorContentBottom());
            if (left >= right || top >= bottom) return;
            caretBackground.x = left;
            caretBackground.y = top;
            caretBackground.width = right - left;
            caretBackground.height = bottom - top;
            caretBackground.line = cursorLine;
            caretBackground.column = cursorColumn;
            caretBackground.scroll = scroll;
            caretBackground.horizontalScroll = horizontalScroll;
            caretBackground.pixels.resize(size_t(right - left) * (bottom - top));
            for (int row = top; row < bottom; ++row)
                std::copy_n(softwarePixels + size_t(row) * width + left, right - left,
                            caretBackground.pixels.data() + size_t(row - top) * (right - left));
            if (caretVisible) fillSoftwareRect(left, top, right - left, bottom - top, 1.f, 1.f, 1.f);
        }
    #if EDITOR_ENABLE_OPENGL
        else if (caretVisible) {
            glDisable(GL_TEXTURE_2D);
            glColor3f(1.f, 1.f, 1.f);
            glBegin(GL_QUADS);
            glVertex2f(cursorX, cursorY);
            glVertex2f(cursorX + float(caretWidth), cursorY);
            glVertex2f(cursorX + float(caretWidth), cursorY + lineHeight - 2);
            glVertex2f(cursorX, cursorY + lineHeight - 2);
            glEnd();
            glEnable(GL_TEXTURE_2D);
        }
    #endif
    }
}

void Editor::setSyntaxColor(int code) {
#if EDITOR_ENABLE_OPENGL
    static const float colors[][3] = {
        {0.92f, 0.94f, 0.97f}, {0.38f, 0.72f, 1.00f}, {0.44f, 0.86f, 0.67f},
        {1.00f, 0.77f, 0.40f}, {0.82f, 0.67f, 1.00f}, {0.48f, 0.55f, 0.63f},
        {1.00f, 0.56f, 0.44f}
    };
    const float* color = colors[std::clamp(code, 0, 6)];
    glColor3f(color[0], color[1], color[2]);
#else
    (void)code;
#endif
}

void Editor::drawRect(float x, float y, float w, float h, float r, float g, float b) {
#if EDITOR_ENABLE_OPENGL
    if (rendererBackend() == RendererBackend::OpenGL) {
        drawGLRect(x, y, w, h, r, g, b);
    } else
#endif
    {
        fillSoftwareRect(int(x), int(y), int(w), int(h), r, g, b);
    }
}

void Editor::drawText(const std::string& text, float x, float baseline, float r, float g, float b) {
#if EDITOR_ENABLE_OPENGL
    if (rendererBackend() == RendererBackend::OpenGL) {
        drawGLText(text, x, baseline, r, g, b);
        return;
    }
#endif
    int penX = int(std::lround(x));
    int baselineY = int(std::lround(baseline));
    for (unsigned char ch : text) {
        if (ch >= 32) {
            const Glyph& glyph = uiGlyphs[std::min<int>(ch, 127)];
            int x0 = penX + glyph.left, y0 = baselineY - glyph.top;
            drawSoftwareGlyph(glyph, x0, y0, r, g, b);
            penX += glyph.advance;
        }
    }
}

void Editor::drawTerminalText(const std::string& text, float x, float baseline, float r, float g, float b) {
    const int pixelSize = activeTerminalFontSize();
    if (!ensureTerminalFontCache(pixelSize)) return;
    const Glyph* glyphs = terminalGlyphCache(pixelSize);
    const int panelLeft = drawingExtraTerminalPanel ? editorContentRight() : editorContentLeft();
    const int panelWidth = drawingExtraTerminalPanel ? extraTerminalWidthPx()
        : std::max(1, editorContentRight() - panelLeft);
    const int clipLeft = panelLeft;
    const int clipRight = std::max(clipLeft, panelLeft + panelWidth - scrollbarWidthPx());
#if EDITOR_ENABLE_OPENGL
    if (rendererBackend() == RendererBackend::OpenGL) {
        glEnable(GL_SCISSOR_TEST);
        glScissor(clipLeft, height - terminalOutputBottom(), clipRight - clipLeft,
                  terminalOutputBottom() - terminalOutputTop());
        glBindTexture(GL_TEXTURE_2D, terminalAtlasForSize(pixelSize));
        glColor3f(r, g, b);
        int penX = int(std::lround(x));
        int baselineY = int(std::lround(baseline));
        for (unsigned char ch : text) {
            if (ch < 32) continue;
            const Glyph& glyph = glyphs[std::min<int>(ch, 127)];
            int x0 = penX + glyph.left, y0 = baselineY - glyph.top;
            int x1 = x0 + glyph.width, y1 = y0 + glyph.height;
            glBegin(GL_QUADS);
            glTexCoord2f(glyph.u0, glyph.v0); glVertex2i(x0, y0);
            glTexCoord2f(glyph.u1, glyph.v0); glVertex2i(x1, y0);
            glTexCoord2f(glyph.u1, glyph.v1); glVertex2i(x1, y1);
            glTexCoord2f(glyph.u0, glyph.v1); glVertex2i(x0, y1);
            glEnd();
            penX += glyph.advance;
        }
        glDisable(GL_SCISSOR_TEST);
        return;
    }
#endif
    int penX = int(std::lround(x));
    int baselineY = int(std::lround(baseline));
    for (unsigned char ch : text) {
        if (ch < 32) continue;
        const Glyph& glyph = glyphs[std::min<int>(ch, 127)];
        drawSoftwareGlyph(glyph, penX + glyph.left, baselineY - glyph.top, r, g, b, clipLeft, clipRight);
        penX += glyph.advance;
    }
}

bool Editor::redrawSoftwareLine(size_t row) {
    if (!softwarePixels || lineWrap || row >= lines.size() || row < scroll ||
        row >= scroll + size_t(visibleRows()) || mode != Mode::Normal || menuOpen >= 0)
        return false;
    int top = editorContentTop() + textPaddingPx() + int(row - scroll) * lineHeight;
    int contentLeft = editorContentLeft();
    int contentWidth = std::max(1, editorContentRight() - scrollbarWidthPx() - contentLeft);
    if (top + lineHeight > editorContentBottom()) return false;
    caretBackground.pixels.clear();
    fillSoftwareRect(contentLeft, top, contentWidth, lineHeight, 0.f, 0.f, 0.f);
    bool blockComment = false;
    for (size_t preceding = 0; preceding < row; ++preceding)
        syntaxColors(lines[preceding], blockComment);
    drawLine(row, blockComment);
    if (cursorLine == row) drawCaret();
    presentSoftware(contentLeft, top, contentWidth, lineHeight);
    return true;
}

bool Editor::redrawSoftwareEditor() {
    if (!softwarePixels || mode != Mode::Normal || menuOpen >= 0 || terminalMode) return false;
    const int left = editorContentLeft();
    const int top = editorContentTop();
    const int right = editorContentRight();
    const int bottom = editorContentBottom();
    if (right <= left || bottom <= top) return false;

    fillSoftwareRect(left, top, right - left, bottom - top, 0.f, 0.f, 0.f);
    const int horizontalTop = horizontalScrollbarTop();
    const int horizontalHeight = horizontalScrollbarHeight();
    if (horizontalHeight > 0)
        fillSoftwareRect(left, horizontalTop, right - left, horizontalHeight, 0.f, 0.f, 0.f);
    drawEditorContents();
    presentSoftware(left, top, right - left, bottom - top);
    if (horizontalHeight > 0)
        presentSoftware(left, horizontalTop, right - left, horizontalHeight);
    return true;
}

bool Editor::redrawOpenGLEditor() {
#if EDITOR_ENABLE_OPENGL && !defined(_WIN32)
    if (!glReady || mode != Mode::Normal || menuOpen >= 0 || terminalMode) return false;
    if (!glXMakeCurrent(display, window, context)) return false;
    const int left = editorContentLeft();
    const int top = editorContentTop();
    const int right = editorContentRight();
    const int bottom = editorContentBottom();
    if (right <= left || bottom <= top) return false;
    std::fprintf(stderr, "Repaint area: editor viewport x=%d y=%d w=%d h=%d backend=OpenGL\n",
        left, top, right - left, bottom - top);

    glDrawBuffer(GL_FRONT);
    glEnable(GL_SCISSOR_TEST);
    glScissor(left, height - bottom, right - left, bottom - top);
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    glOrtho(0, width, height, 0, -1, 1);
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();

    if (debugRedraw) {
        glDisable(GL_TEXTURE_2D);
        drawRect(float(left), float(top), float(right - left), float(bottom - top), 1.f, 0.f, 0.65f);
        glFlush();
        std::this_thread::sleep_for(std::chrono::milliseconds(40));
    }

    glDisable(GL_TEXTURE_2D);
    drawRect(float(left), float(top), float(right - left), float(bottom - top), 0.f, 0.f, 0.f);
    drawEditorContents();
    glFlush();
    glDisable(GL_SCISSOR_TEST);
    glDrawBuffer(GL_BACK);
    return true;
#else
    return false;
#endif
}

bool Editor::redrawOpenGLLine(size_t row) {
#if EDITOR_ENABLE_OPENGL && !defined(_WIN32)
    if (!glReady || lineWrap || row >= lines.size() || row < scroll ||
        row >= scroll + size_t(visibleRows()) || mode != Mode::Normal || menuOpen >= 0) return false;
    if (!glXMakeCurrent(display, window, context)) return false;
    const int top = editorContentTop() + textPaddingPx() + int(row - scroll) * lineHeight;
    const int contentLeft = editorContentLeft();
    const int contentWidth = std::max(1, editorContentRight() - scrollbarWidthPx() - contentLeft);
    if (top + lineHeight > editorContentBottom()) return false;
    std::fprintf(stderr, "Repaint area: editor line x=%d y=%d w=%d h=%d backend=OpenGL\n",
        contentLeft, top, contentWidth, lineHeight);

    glDrawBuffer(GL_FRONT);
    glEnable(GL_SCISSOR_TEST);
    glScissor(contentLeft, height - top - lineHeight, contentWidth, lineHeight);
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    glOrtho(0, width, height, 0, -1, 1);
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();

    if (debugRedraw) {
        glDisable(GL_TEXTURE_2D);
        drawRect(float(contentLeft), float(top), float(contentWidth), float(lineHeight), 1.f, 0.f, 0.65f);
        glFlush();
        std::this_thread::sleep_for(std::chrono::milliseconds(40));
    }

    glDisable(GL_TEXTURE_2D);
    drawRect(float(contentLeft), float(top), float(contentWidth), float(lineHeight), 0.f, 0.f, 0.f);
    bool blockComment = false;
    for (size_t preceding = 0; preceding < row; ++preceding)
        syntaxColors(lines[preceding], blockComment);
    drawLine(row, blockComment);
    if (cursorLine == row) drawCaret();
    glFlush();
    glDisable(GL_SCISSOR_TEST);
    glDrawBuffer(GL_BACK);
    return true;
#else
    (void)row;
    return false;
#endif
}
