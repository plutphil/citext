#include "editor.h"

#include <ft2build.h>
#include FT_FREETYPE_H
#include <algorithm>
#include <cstdio>
#include <cstring>

namespace {

void buildVisibleGlyphData(Glyph& glyph) {
    glyph.visibleRuns.clear();
    for (int y = 0; y < glyph.height; ++y) {
        int x = 0;
        while (x < glyph.width) {
            while (x < glyph.width && glyph.coverage[size_t(y) * glyph.width + x] == 0) ++x;
            const int start = x;
            while (x < glyph.width && glyph.coverage[size_t(y) * glyph.width + x] != 0) ++x;
            if (start < x) glyph.visibleRuns.push_back({uint16_t(y), uint16_t(start), uint16_t(x)});
        }
    }
}

}

bool Editor::buildGlyphCache(int pixelSize, Glyph* glyphCache, bool uiFont, int* outAscent, int* outLineHeight,
                             unsigned int* atlasTexture) {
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
        buildVisibleGlyphData(glyph);
        glyph.u0 = float(cellX) / atlasWidth;
        glyph.v0 = float(cellY) / atlasHeight;
        glyph.u1 = float(cellX + glyph.width) / atlasWidth;
        glyph.v1 = float(cellY + glyph.height) / atlasHeight;
    }

#if EDITOR_ENABLE_OPENGL
    if (rendererBackend() == RendererBackend::OpenGL && context) {
        GLuint& texture = atlasTexture ? *atlasTexture : (uiFont ? uiAtlas : atlas);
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
    const int pixelSize = activeTerminalFontSize();
    if (!ensureTerminalFontCache(pixelSize)) return;
    const Glyph* baseGlyphs = terminalGlyphCache(pixelSize);
    const Glyph* glyph = nullptr;
    if (character < 128) glyph = &baseGlyphs[character];
    else {
        auto found = terminalGlyphs.find(character);
        if (found == terminalGlyphs.end()) {
            Glyph loaded = baseGlyphs[127];
            FT_Library library = nullptr;
            FT_Face face = nullptr;
            if (FT_Init_FreeType(&library) == 0) {
                if (FT_New_Face(library, "/usr/share/fonts/truetype/dejavu/DejaVuSansMono.ttf", 0, &face) != 0)
                    FT_New_Face(library, "/usr/share/fonts/TTF/DejaVuSansMono.ttf", 0, &face);
                if (face && FT_Set_Pixel_Sizes(face, 0, pixelSize) == 0 && FT_Get_Char_Index(face, character) &&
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
                    buildVisibleGlyphData(loaded);
                }
                if (face) FT_Done_Face(face);
                FT_Done_FreeType(library);
            }
            found = terminalGlyphs.emplace(character, std::move(loaded)).first;
        }
        glyph = &found->second;
    }
    if (rendererBackend() == RendererBackend::Software) {
        const int panelLeft = drawingExtraTerminalPanel ? editorContentRight() : editorContentLeft();
        const int panelWidth = drawingExtraTerminalPanel ? extraTerminalWidthPx()
            : std::max(1, editorContentRight() - panelLeft);
        drawSoftwareGlyph(*glyph, x + glyph->left, baseline - glyph->top, red, green, blue,
                          panelLeft, panelLeft + panelWidth - scrollbarWidthPx());
    }
#if EDITOR_ENABLE_OPENGL
    else {
        const int panelLeft = drawingExtraTerminalPanel ? editorContentRight() : editorContentLeft();
        const int panelWidth = drawingExtraTerminalPanel ? extraTerminalWidthPx()
            : std::max(1, editorContentRight() - panelLeft);
        glEnable(GL_SCISSOR_TEST);
        glScissor(panelLeft, height - terminalOutputBottom(),
                  std::max(0, panelWidth - scrollbarWidthPx()), terminalOutputBottom() - terminalOutputTop());
        glBindTexture(GL_TEXTURE_2D, terminalAtlasForSize(pixelSize));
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
        glDisable(GL_SCISSOR_TEST);
    }
#endif
}
#endif

