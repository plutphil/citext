#include "editor.h"

#include <cstdio>

bool Editor::rebuildFontCache(bool uiFont) {
    if (rendererBackend() == RendererBackend::Software) {
    if (!softwareReady) return true;
    } else {
#if EDITOR_ENABLE_OPENGL
    if (!glReady) return true;
#ifdef _WIN32
    if (!wglMakeCurrent(deviceContext, context)) return false;
#else
    if (!glXMakeCurrent(display, window, context)) return false;
#endif
#endif
    }
    return uiFont ? buildGlyphCache(uiFontSize, uiGlyphs, true, &uiAscent, &uiLineHeight)
          : buildGlyphCache(fontSize, glyphs, false, &ascent, &lineHeight);
}

bool Editor::ensureTerminalFontCache(int pixelSize) {
    if (pixelSize == uiFontSize) return true;
    TerminalFontCache& cache = terminalFontCaches[pixelSize];
    bool needsBuild = !cache.built;
#if EDITOR_ENABLE_OPENGL
    if (rendererBackend() == RendererBackend::OpenGL && context && !cache.atlas) needsBuild = true;
    if (rendererBackend() == RendererBackend::OpenGL && context) {
#ifdef _WIN32
        if (!wglMakeCurrent(deviceContext, context)) return false;
#else
        if (!glXMakeCurrent(display, window, context)) return false;
#endif
    }
#endif
    if (!needsBuild) return true;
#if EDITOR_ENABLE_OPENGL
    unsigned int* atlasTexture = &cache.atlas;
#else
    unsigned int* atlasTexture = nullptr;
#endif
    if (!buildGlyphCache(pixelSize, cache.glyphs, true, &cache.ascent, &cache.lineHeight, atlasTexture)) return false;
    cache.built = true;
    return true;
}

const Glyph* Editor::terminalGlyphCache(int pixelSize) const {
    if (pixelSize == uiFontSize) return uiGlyphs;
    auto found = terminalFontCaches.find(pixelSize);
    return found == terminalFontCaches.end() ? uiGlyphs : found->second.glyphs;
}

int Editor::terminalFontAscent(int pixelSize) const {
    if (pixelSize == uiFontSize) return uiAscent;
    auto found = terminalFontCaches.find(pixelSize);
    return found == terminalFontCaches.end() ? uiAscent : found->second.ascent;
}

int Editor::terminalFontLineHeight(int pixelSize) const {
    if (pixelSize == uiFontSize) return uiLineHeight;
    auto found = terminalFontCaches.find(pixelSize);
    return found == terminalFontCaches.end() ? uiLineHeight : found->second.lineHeight;
}

unsigned int Editor::terminalAtlasForSize(int pixelSize) const {
#if EDITOR_ENABLE_OPENGL
    if (pixelSize == uiFontSize) return uiAtlas;
    auto found = terminalFontCaches.find(pixelSize);
    return found == terminalFontCaches.end() ? uiAtlas : found->second.atlas;
#else
    (void)pixelSize;
    return 0;
#endif
}

int Editor::terminalFontSizeFor(int storedSize) const {
    return storedSize > 0 ? storedSize : uiFontSize;
}

int Editor::activeTerminalFontSize() const {
    return terminalFontSizeFor(terminalFontSize);
}

bool Editor::renderIfDirty() {
    if (!dirty) return true;
    if (rendererBackend() == RendererBackend::Software) {
        if (!softwareReady && !initializeSoftware()) return false;
    } else {
#if EDITOR_ENABLE_OPENGL
        if (!glReady && !initializeGL()) return false;
#else
        if (!softwareReady && !initializeSoftware()) return false;
#endif
    }
    auto frameStart = Clock::now();
    std::fprintf(stderr, "Repaint request: panel=%d caret=%d line=%d backend=%s\n",
        int(partialRedrawPanel), partialRedrawCaret ? 1 : 0, partialRedrawLine,
        rendererBackend() == RendererBackend::Software ? "software" : "OpenGL");
    if (rendererBackend() == RendererBackend::Software && partialRedrawPanel != PanelRedraw::NoPanel &&
        redrawSoftwarePanel(partialRedrawPanel)) {
        partialRedrawLine = -1;
        partialRedrawCaret = false;
    } else if (rendererBackend() == RendererBackend::Software && partialRedrawCaret && redrawSoftwareCaret()) {
        partialRedrawLine = -1;
    } else if (rendererBackend() == RendererBackend::Software && partialRedrawLine >= 0 &&
        redrawSoftwareLine(size_t(partialRedrawLine))) {
        partialRedrawLine = -1;
    } else if (rendererBackend() == RendererBackend::Software && partialRedrawEditor &&
        redrawSoftwareEditor()) {
#if EDITOR_ENABLE_OPENGL && !defined(_WIN32)
    } else if (rendererBackend() == RendererBackend::OpenGL && partialRedrawLine >= 0 &&
        redrawOpenGLLine(size_t(partialRedrawLine))) {
        partialRedrawLine = -1;
    } else if (rendererBackend() == RendererBackend::OpenGL && partialRedrawEditor &&
        redrawOpenGLEditor()) {
#endif
    } else {
        if (partialRedrawPanel != PanelRedraw::NoPanel || partialRedrawCaret || partialRedrawLine >= 0 ||
            partialRedrawEditor) {
            std::fprintf(stderr, "Repaint fallback: partial request rejected; drawing full window\n");
        }
        partialRedrawLine = -1;
        draw();
    }
    partialRedrawCaret = false;
    partialRedrawPanel = PanelRedraw::NoPanel;
    partialRedrawEditor = false;
    lastFrameMs = elapsed(frameStart);
    dirty = false;
    if (rendererBackend() == RendererBackend::Software) redrawSoftwareStatusBar();
    return true;
}

bool Editor::beginRendererFrame() {
    if (rendererBackend() == RendererBackend::OpenGL) {
#if EDITOR_ENABLE_OPENGL
        return beginGLFrame();
#endif
    }
    return beginSoftwareFrame();
}

void Editor::endRendererFrame() {
    if (rendererBackend() == RendererBackend::OpenGL) {
#if EDITOR_ENABLE_OPENGL
        endGLFrame();
#endif
    } else {
        endSoftwareFrame();
    }
}

RendererBackend Editor::rendererBackend() const {
#if EDITOR_ENABLE_OPENGL
    return x11Only ? RendererBackend::Software : RendererBackend::OpenGL;
#else
    return RendererBackend::Software;
#endif
}