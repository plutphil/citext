#include "editor.h"

#include <ft2build.h>
#include FT_FREETYPE_H
#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#ifndef _WIN32
#include <sys/ipc.h>
#include <sys/shm.h>
#endif
#include <unordered_set>

bool Editor::buildGlyphCache(int pixelSize, Glyph* glyphCache, bool uiFont, int* outAscent, int* outLineHeight) {
    FT_Library library = nullptr;
    FT_Face face = nullptr;
    if (FT_Init_FreeType(&library)) return false;
#ifdef _WIN32
    char fontPath[MAX_PATH]{};
    if (!GetWindowsDirectoryA(fontPath, MAX_PATH)) std::strcpy(fontPath, "C:\\Windows");
    std::string windowsFont = std::string(fontPath) + "\\Fonts\\consola.ttf";
    FILE* fontCheck = std::fopen(windowsFont.c_str(), "rb");
    if (fontCheck) std::fclose(fontCheck);
    else {
        windowsFont = std::string(fontPath) + "\\Fonts\\cour.ttf";
        fontCheck = std::fopen(windowsFont.c_str(), "rb");
        if (fontCheck) std::fclose(fontCheck);
        else windowsFont = std::string(fontPath) + "\\Fonts\\arial.ttf";
    }
    const char* font = windowsFont.c_str();
#else
    const char* font = "/usr/share/fonts/truetype/dejavu/DejaVuSansMono.ttf";
    FILE* check = std::fopen(font, "rb");
    if (!check) font = "/usr/share/fonts/TTF/DejaVuSansMono.ttf";
    else std::fclose(check);
#endif
    if (FT_New_Face(library, font, 0, &face) || FT_Set_Pixel_Sizes(face, 0, pixelSize)) {
        std::fprintf(stderr, "Cannot load monospace font: %s\n", font);
        if (face) FT_Done_Face(face);
        FT_Done_FreeType(library);
        return false;
    }

    if (outAscent) *outAscent = int(face->size->metrics.ascender >> 6);
#ifndef _WIN32
    if (uiFont) terminalGlyphs.clear();
#endif
    if (outLineHeight) *outLineHeight = std::max(pixelSize + 2, int(face->size->metrics.height >> 6));
    const int cellWidth = pixelSize + 4;
    const int cellHeight = pixelSize + 4;
    constexpr int columns = 16;
    constexpr int rows = 6;
    const int atlasWidth = columns * cellWidth;
    const int atlasHeight = rows * cellHeight;
    std::vector<unsigned char> pixels(size_t(atlasWidth) * atlasHeight, 0);

    for (int code = 32; code <= 127; ++code) {
        if (code != 127 && FT_Load_Char(face, code, FT_LOAD_RENDER)) continue;
        const FT_GlyphSlot slot = face->glyph;
        const int index = code - 32;
        const int cellX = (index % columns) * cellWidth;
        const int cellY = (index / columns) * cellHeight;
        Glyph& glyph = glyphCache[code];
        glyph.width = int(slot->bitmap.width);
        glyph.height = int(slot->bitmap.rows);
        glyph.left = slot->bitmap_left;
        glyph.top = slot->bitmap_top;
        glyph.advance = int(slot->advance.x >> 6);
        if (code == 127) {
            glyph.width = uiFont ? glyphCache['W'].advance : std::max(1, pixelSize / 2);
            glyph.height = pixelSize;
            glyph.left = 0;
            glyph.top = int(face->size->metrics.ascender >> 6);
            glyph.advance = glyph.width;
        }
        glyph.coverage.resize(size_t(glyph.width) * glyph.height);
        for (int y = 0; y < glyph.height; ++y) {
            unsigned char* coverage = &glyph.coverage[size_t(y) * glyph.width];
            if (code == 127) std::memset(coverage, 255, glyph.width);
            else std::memcpy(coverage, slot->bitmap.buffer + y * slot->bitmap.pitch, glyph.width);
            const unsigned char* src = coverage;
            std::memcpy(&pixels[size_t(cellY + y) * atlasWidth + cellX], src, glyph.width);
        }
        glyph.u0 = float(cellX) / atlasWidth;
        glyph.v0 = float(cellY) / atlasHeight;
        glyph.u1 = float(cellX + glyph.width) / atlasWidth;
        glyph.v1 = float(cellY + glyph.height) / atlasHeight;
    }

#if EDITOR_ENABLE_OPENGL
    if (rendererBackend() == RendererBackend::OpenGL) {
        GLuint& texture = uiFont ? uiAtlas : atlas;
        if (texture) glDeleteTextures(1, &texture);
        glGenTextures(1, &texture);
        glBindTexture(GL_TEXTURE_2D, texture);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_ALPHA, atlasWidth, atlasHeight, 0, GL_ALPHA,
                     GL_UNSIGNED_BYTE, pixels.data());
    }
#endif
    FT_Done_Face(face);
    FT_Done_FreeType(library);
#if EDITOR_ENABLE_OPENGL
    return rendererBackend() == RendererBackend::Software || glGetError() == GL_NO_ERROR;
#else
    return true;
#endif
}

#ifndef _WIN32
void Editor::drawTerminalGlyph(char32_t character, int x, int baseline, float red, float green, float blue) {
    const Glyph* glyph = nullptr;
    if (character < 128) glyph = &uiGlyphs[character];
    else {
        auto found = terminalGlyphs.find(character);
        if (found == terminalGlyphs.end()) {
            Glyph loaded = uiGlyphs[127];
            FT_Library library = nullptr;
            FT_Face face = nullptr;
            if (FT_Init_FreeType(&library) == 0) {
                if (FT_New_Face(library, "/usr/share/fonts/truetype/dejavu/DejaVuSansMono.ttf", 0, &face) != 0)
                    FT_New_Face(library, "/usr/share/fonts/TTF/DejaVuSansMono.ttf", 0, &face);
                if (face && FT_Set_Pixel_Sizes(face, 0, uiFontSize) == 0 && FT_Get_Char_Index(face, character) &&
                    FT_Load_Char(face, character, FT_LOAD_RENDER) == 0) {
                    const auto slot = face->glyph;
                    loaded.width = int(slot->bitmap.width);
                    loaded.height = int(slot->bitmap.rows);
                    loaded.left = slot->bitmap_left;
                    loaded.top = slot->bitmap_top;
                    loaded.coverage.resize(size_t(loaded.width) * loaded.height);
                    for (int row = 0; row < loaded.height; ++row)
                        std::memcpy(loaded.coverage.data() + size_t(row) * loaded.width,
                            slot->bitmap.buffer + row * slot->bitmap.pitch, loaded.width);
                }
                if (face) FT_Done_Face(face);
                FT_Done_FreeType(library);
            }
            found = terminalGlyphs.emplace(character, std::move(loaded)).first;
        }
        glyph = &found->second;
    }
    if (rendererBackend() == RendererBackend::Software) {
        drawSoftwareGlyph(*glyph, x + glyph->left, baseline - glyph->top, red, green, blue);
    }
#if EDITOR_ENABLE_OPENGL
    else {
        glDisable(GL_TEXTURE_2D);
        glBegin(GL_QUADS);
        for (int row = 0; row < glyph->height; ++row) {
            for (int column = 0; column < glyph->width; ++column) {
                const unsigned char alpha = glyph->coverage[size_t(row) * glyph->width + column];
                if (!alpha) continue;
                glColor4f(red, green, blue, alpha / 255.f);
                const int pixelX = x + glyph->left + column;
                const int pixelY = baseline - glyph->top + row;
                glVertex2i(pixelX, pixelY);
                glVertex2i(pixelX + 1, pixelY);
                glVertex2i(pixelX + 1, pixelY + 1);
                glVertex2i(pixelX, pixelY + 1);
            }
        }
        glEnd();
        glEnable(GL_TEXTURE_2D);
    }
#endif
}
#endif

void Editor::draw() {
    const bool measureSoftwareFrame = rendererBackend() == RendererBackend::Software && benchmarkTimings;
    const auto softwareDrawStart = measureSoftwareFrame ? Clock::now() : Clock::time_point{};
    if (!beginRendererFrame()) return;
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
    drawStatusBar();
    if (caretVisible && menuOpen < 0) drawCaret();
    drawDockedPanels();
    drawTabs();
    drawMenus();
    drawModal();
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

void Editor::drawCaretLine() {
    if (mode != Mode::Normal || menuOpen >= 0) return;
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
    if (rendererBackend() == RendererBackend::OpenGL) {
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
               float(width - scrollbarWidthPx() - editorContentLeft()), float(lineHeight), 0.13f, 0.13f, 0.13f);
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
    int textRight = width - scrollbarWidthPx() - textPaddingPx();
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
        if (x >= width - scrollbarWidthPx() - textPaddingPx()) break;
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
    size_t cursorVisualRow = visualRowForPosition(cursorLine, cursorColumn);
    if (cursorVisualRow >= scroll && cursorVisualRow < scroll + size_t(visibleRows())) {
        auto visualPosition = visualRowPosition(cursorVisualRow);
        int segmentX = lineWrap ? textPixelWidth(cursorLine, cursorColumn) - textPixelWidth(cursorLine, visualPosition.second)
                                : textPixelWidth(cursorLine, cursorColumn) - horizontalScroll;
        float cursorX = float(textContentLeft() + segmentX);
        float cursorY = float((cursorVisualRow - scroll) * lineHeight + editorContentTop() + textPaddingPx());
        if (rendererBackend() == RendererBackend::Software) fillSoftwareRect(int(cursorX), int(cursorY), caretWidth, lineHeight - 2, 1.f, 1.f, 1.f);
    #if EDITOR_ENABLE_OPENGL
        else {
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

std::vector<int> Editor::syntaxColors(const std::string& line, bool& blockComment) const {
    std::vector<int> colors(line.size(), 0);
    size_t first = line.find_first_not_of(" \t");
    if (first != std::string::npos && line[first] == '#') {
        std::fill(colors.begin(), colors.end(), 6);
        return colors;
    }
    static const std::unordered_set<std::string> keywords = {
        "alignas", "auto", "bool", "break", "case", "catch", "char", "class", "const", "constexpr",
        "continue", "default", "delete", "do", "double", "else", "enum", "explicit", "extern", "false",
        "float", "for", "friend", "if", "inline", "int", "long", "namespace", "new", "noexcept",
        "nullptr", "operator", "private", "protected", "public", "return", "short", "signed", "sizeof",
        "static", "struct", "switch", "template", "this", "throw", "true", "try", "typedef", "typename",
        "union", "unsigned", "using", "virtual", "void", "volatile", "while"
    };
    static const std::unordered_set<std::string> types = {
        "size_t", "string", "vector", "unique_ptr", "shared_ptr", "std", "FILE", "GLuint", "Window",
        "Display", "Editor", "Glyph", "XEvent", "XKeyEvent"
    };
    for (size_t i = 0; i < line.size();) {
        if (blockComment) {
            size_t end = line.find("*/", i);
            size_t stop = end == std::string::npos ? line.size() : end + 2;
            std::fill(colors.begin() + i, colors.begin() + stop, 5);
            i = stop;
            if (end != std::string::npos) blockComment = false;
        } else if (i + 1 < line.size() && line[i] == '/' && line[i + 1] == '/') {
            std::fill(colors.begin() + i, colors.end(), 5);
            break;
        } else if (i + 1 < line.size() && line[i] == '/' && line[i + 1] == '*') {
            blockComment = true;
            colors[i++] = 5;
            colors[i++] = 5;
        } else if (line[i] == '"' || line[i] == '\'') {
            char quote = line[i];
            colors[i++] = 3;
            while (i < line.size()) {
                colors[i] = 3;
                if (line[i] == '\\' && i + 1 < line.size()) {
                    colors[++i] = 3;
                } else if (line[i] == quote) {
                    ++i;
                    break;
                }
                ++i;
            }
        } else if (std::isalpha(static_cast<unsigned char>(line[i])) || line[i] == '_') {
            size_t begin = i++;
            while (i < line.size() && (std::isalnum(static_cast<unsigned char>(line[i])) || line[i] == '_')) ++i;
            std::string word = line.substr(begin, i - begin);
            int color = keywords.count(word) ? 1 : (types.count(word) ? 2 : 0);
            std::fill(colors.begin() + begin, colors.begin() + i, color);
        } else if (std::isdigit(static_cast<unsigned char>(line[i]))) {
            size_t begin = i++;
            while (i < line.size() && (std::isalnum(static_cast<unsigned char>(line[i])) || line[i] == '.' || line[i] == '_')) ++i;
            std::fill(colors.begin() + begin, colors.begin() + i, 4);
        } else {
            ++i;
        }
    }
    return colors;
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

void Editor::drawScrollbar() {
    int top = editorContentTop() + 4;
    int track = std::max(1, editorContentBottom() - top - scaleUi(8) - horizontalScrollbarHeight());
    bool showBars = pointerOverEditorArea || draggingScrollbar || draggingHorizontalScrollbar;
    if (showBars && maxScroll() > 0) {
        int thumb = scrollbarThumbHeight(track);
        int travel = std::max(0, track - thumb);
        int y = top + int(double(scroll) / maxScroll() * travel);
        int barWidth = scrollbarWidthPx();
        drawRect(float(width - barWidth), float(top), float(barWidth), float(track), 0.10f, 0.11f, 0.13f);
        drawRect(float(width - barWidth + scaleUi(3)), float(y), float(barWidth - scaleUi(6)), float(thumb),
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
    if (mode == Mode::FileDialog) {
        int left = fileDialogLeft(), top = fileDialogTop(), dialogWidth = fileDialogWidth(), dialogHeight = fileDialogHeight();
        int sidebar = std::min(scaleUi(170), dialogWidth / 3), rowHeight = scaleUi(28);
        int listTop = top + scaleUi(84), listBottom = top + dialogHeight - scaleUi(52);
        auto clipped = [&](std::string value, int available) {
            while (!value.empty() && textWidth(value) > float(available)) value.pop_back();
            return value;
        };
        drawRect(float(left), float(top), float(dialogWidth), float(dialogHeight), 0.12f, 0.13f, 0.16f);
        drawText(fileDialogFolder ? "Open folder" : "Open file", float(left + scaleUi(14)),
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
        int buttonTop = top + dialogHeight - scaleUi(40);
        drawRect(float(left + dialogWidth - scaleUi(196)), float(buttonTop), float(scaleUi(88)), float(scaleUi(30)), 0.24f, 0.26f, 0.30f);
        drawText("Cancel", float(left + dialogWidth - scaleUi(180)), baselineIn(buttonTop, scaleUi(30)), fg[0], fg[1], fg[2]);
        drawRect(float(left + dialogWidth - scaleUi(100)), float(buttonTop), float(scaleUi(90)), float(scaleUi(30)), 0.20f, 0.40f, 0.36f);
        drawText(fileDialogFolder ? "Select" : "Open", float(left + dialogWidth - scaleUi(82)), baselineIn(buttonTop, scaleUi(30)), fg[0], fg[1], fg[2]);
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
    const char* names[] = {"Font size", "Tab width", "Blinking caret", "Highlight current line", "UI zoom", "UI font size", "Caret width", "Scrollbar width", "Text padding", "Line numbers", "Active renderer", "Renderer next launch", "File dialog"};
    std::string values[] = {std::to_string(fontSize), std::to_string(tabWidth), blinkEnabled ? "On" : "Off",
                            highlightLine ? "On" : "Off", std::to_string(uiZoomPercent) + "%",
                            std::to_string(uiFontSize) + " px", std::to_string(caretWidth) + " px",
                            std::to_string(scrollbarWidth) + " px", std::to_string(textPadding) + " px",
                            lineNumbers ? "On" : "Off",
                            rendererBackend() == RendererBackend::Software ? "Software" : "OpenGL",
                            preferredSoftware ? "Software" : "OpenGL", internalFileDialog ? "Internal" : "Native"};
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

bool Editor::ensureSoftwareImage() {
#ifdef _WIN32
    if (softwarePixels && softwarePixelStorage.size() == size_t(width) * height) return true;
    if (width <= 0 || height <= 0) return false;
    softwarePixelStorage.assign(size_t(width) * height, 0u);
    softwarePixels = softwarePixelStorage.data();
    return true;
#else
    if (image && image->width == width && image->height == height && softwarePixels) return true;
    if (!image || image->width != width || image->height != height) {
        if (image) {
            if (imageUsesShm) {
                XShmDetach(display, &shmInfo);
                XSync(display, False);
                image->data = nullptr;
                XDestroyImage(image);
                image = nullptr;
                if (shmInfo.shmaddr && shmInfo.shmaddr != reinterpret_cast<char*>(-1)) shmdt(shmInfo.shmaddr);
                imageUsesShm = false;
            } else {
                std::free(image->data);
                image->data = nullptr;
                XDestroyImage(image);
                image = nullptr;
            }
        }
        imagePixelLayoutMatches = false;
        shmInfo = {};
        shmInfo.shmid = -1;
        shmInfo.shmaddr = reinterpret_cast<char*>(-1);
        if (XShmQueryExtension(display)) {
            image = XShmCreateImage(display, DefaultVisual(display, DefaultScreen(display)),
                                    unsigned(DefaultDepth(display, DefaultScreen(display))), ZPixmap,
                                    nullptr, &shmInfo, unsigned(width), unsigned(height));
            if (image) {
                size_t imageBytes = size_t(image->bytes_per_line) * height;
                shmInfo.shmid = shmget(IPC_PRIVATE, imageBytes, IPC_CREAT | 0600);
                if (shmInfo.shmid >= 0) {
                    shmInfo.shmaddr = static_cast<char*>(shmat(shmInfo.shmid, nullptr, 0));
                    if (shmInfo.shmaddr != reinterpret_cast<char*>(-1)) {
                        image->data = shmInfo.shmaddr;
                        shmInfo.readOnly = False;
                        if (XShmAttach(display, &shmInfo)) {
                            XSync(display, False);
                            shmctl(shmInfo.shmid, IPC_RMID, nullptr);
                            imageUsesShm = true;
                        }
                    }
                }
                if (!imageUsesShm) {
                    if (shmInfo.shmaddr != reinterpret_cast<char*>(-1)) shmdt(shmInfo.shmaddr);
                    if (shmInfo.shmid >= 0) shmctl(shmInfo.shmid, IPC_RMID, nullptr);
                    image->data = nullptr;
                    XDestroyImage(image);
                    image = nullptr;
                }
            }
        }
        if (!image) {
            image = XCreateImage(display, DefaultVisual(display, DefaultScreen(display)),
                                 unsigned(DefaultDepth(display, DefaultScreen(display))), ZPixmap, 0,
                                 nullptr, unsigned(width), unsigned(height), 32, 0);
            if (!image) return false;
            image->data = static_cast<char*>(std::calloc(size_t(image->bytes_per_line), size_t(height)));
            if (!image->data) {
                XDestroyImage(image);
                image = nullptr;
                return false;
            }
        }
    }
    Visual* targetVisual = DefaultVisual(display, DefaultScreen(display));
    unsigned int endianProbe = 1;
    bool hostLeastSignificantByteFirst = *reinterpret_cast<unsigned char*>(&endianProbe) == 1;
    imagePixelLayoutMatches = sizeof(unsigned int) == 4 && image->bits_per_pixel == 32 &&
                              image->bytes_per_line == width * int(sizeof(unsigned int)) &&
                              image->byte_order == (hostLeastSignificantByteFirst ? LSBFirst : MSBFirst) &&
                              targetVisual->red_mask == 0x00ff0000ul &&
                              targetVisual->green_mask == 0x0000ff00ul &&
                              targetVisual->blue_mask == 0x000000fful;
    if (imageUsesShm && imagePixelLayoutMatches) {
        softwarePixelStorage.clear();
        softwarePixels = reinterpret_cast<unsigned int*>(image->data);
    } else {
        softwarePixelStorage.assign(size_t(width) * height, 0u);
        softwarePixels = softwarePixelStorage.data();
    }
    if (!image) {
        softwarePixelStorage.assign(size_t(width) * height, 0u);
        softwarePixels = softwarePixelStorage.data();
        return false;
    }
    return true;
#endif
}

void Editor::presentSoftware(int x, int y, int w, int h) {
#ifdef _WIN32
    if (!ensureSoftwareImage()) return;
    if (w <= 0 || h <= 0) {
        x = 0;
        y = 0;
        w = width;
        h = height;
    }
    x = std::clamp(x, 0, width);
    y = std::clamp(y, 0, height);
    w = std::clamp(w, 0, width - x);
    h = std::clamp(h, 0, height - y);
    if (w <= 0 || h <= 0) return;
    BITMAPINFO bitmap{};
    bitmap.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bitmap.bmiHeader.biWidth = width;
    bitmap.bmiHeader.biHeight = -height;
    bitmap.bmiHeader.biPlanes = 1;
    bitmap.bmiHeader.biBitCount = 32;
    bitmap.bmiHeader.biCompression = BI_RGB;
    if (benchmarkTimings) lastX11UploadMs = 0;
    StretchDIBits(deviceContext, x, y, w, h, x, y, w, h, softwarePixels,
                  &bitmap, DIB_RGB_COLORS, SRCCOPY);
    GdiFlush();
#else
    if (!ensureSoftwareImage()) return;
    if (w <= 0 || h <= 0) {
        x = 0;
        y = 0;
        w = width;
        h = height;
    }
    x = std::clamp(x, 0, width);
    y = std::clamp(y, 0, height);
    w = std::clamp(w, 0, width - x);
    h = std::clamp(h, 0, height - y);
    if (w == 0 || h == 0) return;
    const auto conversionStart = benchmarkTimings ? Clock::now() : Clock::time_point{};
    Visual* targetVisual = DefaultVisual(display, DefaultScreen(display));
    lastDirectPixelPath = imagePixelLayoutMatches;
    char* allocatedImageData = image->data;
    if (lastDirectPixelPath) {
        if (!imageUsesShm) {
            image->data = reinterpret_cast<char*>(softwarePixels);
        }
    } else {
        auto makeChannelTable = [](unsigned long mask) {
            std::array<unsigned long, 256> table{};
            if (!mask) return table;
            unsigned int shift = 0;
            while (((mask >> shift) & 1ul) == 0) ++shift;
            unsigned long maxValue = mask >> shift;
            for (size_t value = 0; value < table.size(); ++value)
                table[value] = (static_cast<unsigned long>(value) * maxValue / 255ul << shift) & mask;
            return table;
        };
        const auto redTable = makeChannelTable(targetVisual->red_mask);
        const auto greenTable = makeChannelTable(targetVisual->green_mask);
        const auto blueTable = makeChannelTable(targetVisual->blue_mask);
        if (image->bits_per_pixel % 8 == 0 && image->bits_per_pixel <= int(sizeof(unsigned long) * 8)) {
            int bytesPerPixel = image->bits_per_pixel / 8;
            bool leastSignificantByteFirst = image->byte_order == LSBFirst;
            for (int y = 0; y < height; ++y) {
                unsigned char* row = reinterpret_cast<unsigned char*>(image->data) + size_t(y) * image->bytes_per_line;
                const unsigned int* source = softwarePixels + size_t(y) * width;
                for (int x = 0; x < width; ++x) {
                    unsigned int rgb = source[x];
                    unsigned long pixel = redTable[(rgb >> 16) & 0xffu] |
                                          greenTable[(rgb >> 8) & 0xffu] |
                                          blueTable[rgb & 0xffu];
                    unsigned char* destination = row + size_t(x) * bytesPerPixel;
                    for (int byte = 0; byte < bytesPerPixel; ++byte) {
                        int shift = (leastSignificantByteFirst ? byte : bytesPerPixel - 1 - byte) * 8;
                        destination[byte] = static_cast<unsigned char>(pixel >> shift);
                    }
                }
            }
        } else {
            for (int y = 0; y < height; ++y) {
                const unsigned int* source = softwarePixels + size_t(y) * width;
                for (int x = 0; x < width; ++x) {
                    unsigned int rgb = source[x];
                    unsigned long pixel = redTable[(rgb >> 16) & 0xffu] |
                                          greenTable[(rgb >> 8) & 0xffu] |
                                          blueTable[rgb & 0xffu];
                    XPutPixel(image, x, y, pixel);
                }
            }
        }
    }
    if (benchmarkTimings) lastPixelConversionMs = elapsed(conversionStart);
    const auto uploadStart = benchmarkTimings ? Clock::now() : Clock::time_point{};
    if (imageUsesShm) {
        if (XShmPutImage(display, window, gc, image, x, y, x, y, unsigned(w), unsigned(h), True)) {
            XEvent event{};
            XIfEvent(display, &event, [](Display*, XEvent* candidate, XPointer expectedSegment) -> Bool {
                auto* completion = reinterpret_cast<XShmCompletionEvent*>(candidate);
                auto* segment = reinterpret_cast<ShmSeg*>(expectedSegment);
                return candidate->type == XShmGetEventBase(candidate->xany.display) + ShmCompletion &&
                       completion->shmseg == *segment;
            }, reinterpret_cast<XPointer>(&shmInfo.shmseg));
        } else {
            XPutImage(display, window, gc, image, x, y, x, y, unsigned(w), unsigned(h));
            XFlush(display);
        }
    } else {
        XPutImage(display, window, gc, image, x, y, x, y, unsigned(w), unsigned(h));
        if (lastDirectPixelPath) image->data = allocatedImageData;
        XFlush(display);
    }
    if (benchmarkTimings) lastX11UploadMs = elapsed(uploadStart);
#endif
}

bool Editor::redrawSoftwareLine(size_t row) {
    if (!softwarePixels || row < scroll || row >= scroll + size_t(visibleRows()) || mode != Mode::Normal || menuOpen >= 0)
        return false;
    int top = editorContentTop() + textPaddingPx() + int(row - scroll) * lineHeight;
    int contentLeft = editorContentLeft();
    int contentWidth = std::max(1, width - scrollbarWidthPx() - contentLeft);
    fillSoftwareRect(contentLeft, top, contentWidth, lineHeight, 0.f, 0.f, 0.f);
    bool blockComment = false;
    for (size_t preceding = 0; preceding < row; ++preceding)
        syntaxColors(lines[preceding], blockComment);
    drawLine(row, blockComment);
    if (caretVisible && cursorLine == row) drawCaret();
    drawStatusBar();
    presentSoftware(contentLeft, top, contentWidth, lineHeight);
    int statusTop = height - statusBarHeight();
    presentSoftware(0, statusTop, width, statusBarHeight());
    return true;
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
    const char* fileItems[] = {"Open    Ctrl+O", "Save    Ctrl+S", "Open Folder...", "Settings", "Quit"};
    const char* viewItems[] = {"Zoom in", "Zoom out", "Reset zoom", "UI zoom in", "UI zoom out", "Reset UI zoom", "Line numbers", "Line wrap", "File explorer", "Terminal"};
    int count = menuOpen == 0 ? 5 : 10;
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
                (i == 8 && explorerVisible) || (i == 9 && terminalVisible))
                drawText("x", float(checkX + scaleUi(4)), itemBaseline, 0.92f, 0.94f, 0.97f);
        } else drawText(viewItems[i], float(x + scaleUi(10)), itemBaseline, 0.92f, 0.94f, 0.97f);
    }
}

void Editor::drawDockedPanels() {
    const float fg[3] = {0.88f, 0.91f, 0.94f};
    if (explorerVisible) {
        int panelWidth = explorerWidthPx();
        int top = menuBarHeight();
        int bottom = explorerContentBottom();
        drawRect(0.f, float(top), float(panelWidth), float(bottom - top), 0.09f, 0.10f, 0.12f);
        drawRect(float(panelWidth - scaleUi(2)), float(top), float(scaleUi(2)), float(bottom - top), 0.24f, 0.27f, 0.30f);
        drawText("EXPLORER", float(scaleUi(10)), float(top + uiAscent + scaleUi(2)), fg[0], fg[1], fg[2]);
        std::string location = workspaceRoot.filename().u8string();
        if (location.empty()) location = workspaceRoot.u8string();
        int maxPathChars = std::max(4, (panelWidth - scaleUi(26)) / std::max(1, uiGlyphs['W'].advance));
        if (int(location.size()) > maxPathChars) location = "..." + location.substr(location.size() - size_t(maxPathChars - 3));
        drawText(location, float(scaleUi(10)), float(top + scaleUi(30)), 0.56f, 0.62f, 0.69f);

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
                drawRect(float(scaleUi(3)), float(y), float(panelWidth - scaleUi(12)), float(rowHeight),
                         0.18f, 0.22f, 0.25f);
            drawText(label, float(scaleUi(10) + indent), float(y + (rowHeight - uiLineHeight) / 2 + uiAscent),
                     item.directory ? 0.59f : fg[0], item.directory ? 0.76f : fg[1], item.directory ? 0.66f : fg[2]);
        }
        if (maxExplorerScroll() > 0) {
            int trackTop = listTop;
            int trackHeight = std::max(1, bottom - trackTop);
            int thumbHeight = std::max(scaleUi(24), int(double(trackHeight) * explorerVisibleEntries() /
                                                          std::max<size_t>(1, explorerItems.size())));
            int travel = std::max(0, trackHeight - thumbHeight);
            int thumbTop = trackTop + int(double(explorerScroll) / maxExplorerScroll() * travel);
            drawRect(float(panelWidth - scaleUi(8)), float(trackTop), float(scaleUi(6)), float(trackHeight), 0.07f, 0.08f, 0.10f);
            drawRect(float(panelWidth - scaleUi(8)), float(thumbTop), float(scaleUi(6)), float(thumbHeight),
                     draggingExplorerScrollbar ? 0.62f : 0.38f, 0.67f, 0.74f);
        }
    }

    if (terminalVisible) {
        int left = editorContentLeft();
        int top = editorContentBottom();
        int panelHeight = terminalHeightPx();
        int panelWidth = std::max(1, width - left);
        drawRect(float(left), float(top), float(panelWidth), float(panelHeight), 0.07f, 0.08f, 0.10f);
        drawRect(float(left), float(top), float(panelWidth), float(scaleUi(2)), 0.24f, 0.27f, 0.30f);
        drawText("TERMINAL", float(left + scaleUi(10)), float(top + uiAscent + scaleUi(8)), fg[0], fg[1], fg[2]);
        int outputTop = terminalOutputTop();
        int outputBottom = terminalOutputBottom();
        int rowHeight = std::max(1, uiLineHeight + scaleUi(3));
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
                        if (character >= 32) selectionX += uiGlyphs[std::min<int>(character, 127)].advance;
                    }
                    int selectionWidth = 0;
                    for (size_t column = firstColumn; column < lastColumn; ++column) {
                        unsigned char character = static_cast<unsigned char>(line[column]);
                        if (character >= 32) selectionWidth += uiGlyphs[std::min<int>(character, 127)].advance;
                    }
                    if (selectionWidth > 0)
                        drawRect(float(selectionX), float(outputTop + row * rowHeight), float(selectionWidth),
                                 float(uiLineHeight), 0.22f, 0.36f, 0.43f);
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
                    drawTerminalGlyph(screenLine[column], textX + int(column) * std::max(1, uiGlyphs['W'].advance),
                        outputTop + row * rowHeight + uiAscent, rgb[0], rgb[1], rgb[2]);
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
                drawText(run, float(textX), float(outputTop + row * rowHeight + uiAscent), rgb[0], rgb[1], rgb[2]);
                for (size_t column = textColumn; column < runEnd; ++column) {
                    unsigned char character = static_cast<unsigned char>(line[column]);
                    if (character >= 32) textX += uiGlyphs[std::min<int>(character, 127)].advance;
                }
                textColumn = runEnd;
            }
#ifndef _WIN32
            if (terminalFocused && caretVisible && terminalCursorVisible && !terminalScreenMode &&
                lineIndex == terminalOutput.size()) {
                int cursorX = left + scaleUi(12);
                for (unsigned char character : terminalCurrentLine)
                    if (character >= 32) cursorX += uiGlyphs[std::min<int>(character, 127)].advance;
                cursorX = std::min(cursorX, left + panelWidth - scaleUi(4));
                int cursorY = outputTop + row * rowHeight + (rowHeight - uiLineHeight) / 2;
                drawRect(float(cursorX), float(cursorY), float(scaleUi(2)), float(uiLineHeight),
                         0.76f, 0.83f, 0.88f);
            }
#endif
        }
#ifndef _WIN32
    if (terminalScreenMode && terminalFocused) {
        int cursorX = left + scaleUi(12) + int(terminalCursorColumn) * std::max(1, uiGlyphs['W'].advance);
        cursorX = std::min(cursorX, left + panelWidth - scaleUi(4));
        int cursorY = outputTop + int(terminalCursorRow) * rowHeight + (rowHeight - uiLineHeight) / 2;
        if (terminalCursorVisible && caretVisible)
        drawRect(float(cursorX), float(cursorY), float(scaleUi(2)), float(uiLineHeight),
             0.76f, 0.83f, 0.88f);
    }
    if (!terminalScreenMode && maxTerminalScroll() > 0) {
#else
    if (maxTerminalScroll() > 0) {
#endif
            int trackLeft = width - scrollbarWidthPx();
            int trackHeight = std::max(1, outputBottom - outputTop);
            int thumbHeight = terminalScrollbarThumbHeight(trackHeight);
            int travel = std::max(0, trackHeight - thumbHeight);
            int thumbTop = outputTop + int(double(terminalScroll) / maxTerminalScroll() * travel);
            drawRect(float(trackLeft), float(outputTop), float(scrollbarWidthPx()), float(trackHeight),
                     0.07f, 0.08f, 0.10f);
            drawRect(float(trackLeft + scaleUi(6)), float(thumbTop), float(scaleUi(6)), float(thumbHeight),
                     draggingTerminalScrollbar ? 0.62f : 0.38f,
                     draggingTerminalScrollbar ? 0.67f : 0.42f,
                     draggingTerminalScrollbar ? 0.74f : 0.49f);
        }
    }
}

void Editor::drawTabs() {
    int left = editorContentLeft();
    int top = menuBarHeight();
    int right = width;
    int navWidth = tabNavigationWidth();
    int tabAreaRight = std::max(left + scaleUi(1), right - navWidth);
    size_t firstTab = std::min(tabScroll, tabs.empty() ? size_t(0) : tabs.size() - 1);
    int tabWidth = tabWidthPx();
    drawRect(float(left), float(top), float(width - left), float(tabBarHeight()), 0.08f, 0.09f, 0.11f);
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
