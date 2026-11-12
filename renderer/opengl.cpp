#include "editor.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <thread>
#ifdef _WIN32
#include <cstring>
#endif

#if EDITOR_ENABLE_OPENGL
void Editor::drawGLRect(float x, float y, float w, float h, float r, float g, float b) {
    glDisable(GL_TEXTURE_2D);
    glColor3f(r, g, b);
    glBegin(GL_QUADS);
    glVertex2f(x, y); glVertex2f(x + w, y); glVertex2f(x + w, y + h); glVertex2f(x, y + h);
    glEnd();
    glEnable(GL_TEXTURE_2D);
}

void Editor::drawGLText(const std::string& text, float x, float baseline, float r, float g, float b) {
    glEnable(GL_TEXTURE_2D);
    glBindTexture(GL_TEXTURE_2D, uiAtlas);
    glColor3f(r, g, b);
    int penX = int(std::lround(x));
    int baselineY = int(std::lround(baseline));
    for (unsigned char ch : text) {
        if (ch < 32) continue;
        const Glyph& glyph = uiGlyphs[std::min<int>(ch, 127)];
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
}

bool Editor::beginGLFrame() {
#ifdef _WIN32
    if (!wglMakeCurrent(deviceContext, context)) return false;
#else
    if (!glXMakeCurrent(display, window, context)) return false;
#endif
    glViewport(0, 0, width, height);
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    glOrtho(0, width, height, 0, -1, 1);
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();
    if (debugRedraw) {
        glClearColor(1.f, 0.f, 0.65f, 1.f);
        glClear(GL_COLOR_BUFFER_BIT);
#ifdef _WIN32
        SwapBuffers(deviceContext);
#else
        glXSwapBuffers(display, window);
#endif
        glFinish();
        std::this_thread::sleep_for(std::chrono::milliseconds(40));
    }
    glClearColor(0.f, 0.f, 0.f, 1.f);
    glClear(GL_COLOR_BUFFER_BIT);
    glBindTexture(GL_TEXTURE_2D, atlas);
    return true;
}

void Editor::endGLFrame() {
#ifdef _WIN32
    if (captureGlFrame) {
        glReadBuffer(GL_BACK);
        glPixelStorei(GL_PACK_ALIGNMENT, 1);
        glScreenshotPixels.resize(size_t(width) * height * 3);
        glReadPixels(0, 0, width, height, GL_RGB, GL_UNSIGNED_BYTE, glScreenshotPixels.data());
        std::vector<unsigned char> row(size_t(width) * 3);
        for (int y = 0; y < height / 2; ++y) {
            unsigned char* top = glScreenshotPixels.data() + size_t(y) * width * 3;
            unsigned char* bottom = glScreenshotPixels.data() + size_t(height - 1 - y) * width * 3;
            std::memcpy(row.data(), top, row.size());
            std::memcpy(top, bottom, row.size());
            std::memcpy(bottom, row.data(), row.size());
        }
        captureGlFrame = false;
    }
    SwapBuffers(deviceContext);
#else
    glXSwapBuffers(display, window);
#endif
}

bool Editor::initializeGL() {
    auto initStart = Clock::now();
#ifdef _WIN32
    context = wglCreateContext(deviceContext);
    if (!context || !wglMakeCurrent(deviceContext, context)) {
        std::fprintf(stderr, "Could not initialize WGL context\n");
        return false;
    }
#else
    context = glXCreateContext(display, visual, nullptr, True);
    if (!context || !glXMakeCurrent(display, window, context)) {
        std::fprintf(stderr, "Could not initialize GLX context\n");
        return false;
    }
#endif
    if (!buildGlyphCache(fontSize, glyphs, false, &ascent, &lineHeight) ||
        !buildGlyphCache(uiFontSize, uiGlyphs, true, &uiAscent, &uiLineHeight)) return false;
    glDisable(GL_DEPTH_TEST);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glEnable(GL_TEXTURE_2D);
    glBindTexture(GL_TEXTURE_2D, atlas);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glReady = true;
    rendererInitDuration = elapsed(initStart);
    std::printf("Lazy GL context + glyph cache ready: %.3f ms after window shown (%.3f ms total)\n",
                elapsed(windowShownAt), elapsed(start));
    return true;
}
#endif