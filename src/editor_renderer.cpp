#include "editor.h"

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
    if (rendererBackend() == RendererBackend::Software && partialRedrawLine >= 0 &&
        redrawSoftwareLine(size_t(partialRedrawLine))) {
        partialRedrawLine = -1;
    } else {
        partialRedrawLine = -1;
        draw();
    }
    lastFrameMs = elapsed(frameStart);
    dirty = false;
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