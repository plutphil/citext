#ifdef _WIN32

#include "editor.h"

#include <windowsx.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>

using namespace std::chrono;

Editor::~Editor() {
#if EDITOR_ENABLE_OPENGL
    if (context) {
        wglMakeCurrent(deviceContext, context);
        if (atlas) glDeleteTextures(1, &atlas);
        if (uiAtlas) glDeleteTextures(1, &uiAtlas);
        for (auto& entry : terminalFontCaches)
            if (entry.second.atlas) glDeleteTextures(1, &entry.second.atlas);
        wglMakeCurrent(nullptr, nullptr);
        wglDeleteContext(context);
    }
#endif
    if (deviceContext && window) ReleaseDC(window, deviceContext);
    if (window) DestroyWindow(window);
}

bool Editor::saveScreenshot(const char* path) {
    std::vector<unsigned char> pixels(size_t(width) * height * 3);
    if (x11Only) {
        if (!ensureSoftwareImage()) return false;
        for (int y = 0; y < height; ++y) {
            for (int x = 0; x < width; ++x) {
                unsigned int pixel = softwarePixels[size_t(y) * width + x];
                size_t offset = (size_t(y) * width + x) * 3;
                pixels[offset] = static_cast<unsigned char>((pixel >> 16) & 0xffu);
                pixels[offset + 1] = static_cast<unsigned char>((pixel >> 8) & 0xffu);
                pixels[offset + 2] = static_cast<unsigned char>(pixel & 0xffu);
            }
        }
    } else {
#if EDITOR_ENABLE_OPENGL
        if (glScreenshotPixels.size() == pixels.size()) {
            pixels = glScreenshotPixels;
        } else {
            if (!context || !wglMakeCurrent(deviceContext, context)) return false;
            glReadBuffer(GL_FRONT);
            glPixelStorei(GL_PACK_ALIGNMENT, 1);
            glReadPixels(0, 0, width, height, GL_RGB, GL_UNSIGNED_BYTE, pixels.data());
            std::vector<unsigned char> row(size_t(width) * 3);
            for (int y = 0; y < height / 2; ++y) {
                unsigned char* top = pixels.data() + size_t(y) * width * 3;
                unsigned char* bottom = pixels.data() + size_t(height - 1 - y) * width * 3;
                std::memcpy(row.data(), top, row.size());
                std::memcpy(top, bottom, row.size());
                std::memcpy(bottom, row.data(), row.size());
            }
        }
#else
        return false;
#endif
    }
    FILE* output = std::fopen(path, "wb");
    if (!output) {
        std::perror("screenshot");
        return false;
    }
    std::fprintf(output, "P6\n%d %d\n255\n", width, height);
    bool saved = std::fwrite(pixels.data(), pixels.size(), 1, output) == 1;
    return std::fclose(output) == 0 && saved;
}

bool Editor::dispatchWin32InputMessage(const MSG& message, bool control, bool shift, bool alt, bool& open) {
    int x = int(short(LOWORD(message.lParam)));
    int y = int(short(HIWORD(message.lParam)));
    if (message.message == WM_MOUSEMOVE) {
        handlePointerMove(x, y);
        return true;
    }
    if (message.message == WM_LBUTTONDOWN) {
        if (window) {
            SetCapture(window);
            SetFocus(window);
        }
        handleButtonPress({x, y, 1, control, shift});
        return true;
    }
    if (message.message == WM_LBUTTONUP) {
        if (window && GetCapture() == window) ReleaseCapture();
        cancelPointerDrag();
        return true;
    }
    if (message.message == WM_MOUSEWHEEL) {
        POINT point{x, y};
        if (window) ScreenToClient(window, &point);
        int button = GET_WHEEL_DELTA_WPARAM(message.wParam) > 0 ? 4 : 5;
        handleButtonPress({point.x, point.y, button,
                           (GET_KEYSTATE_WPARAM(message.wParam) & MK_CONTROL) != 0,
                           (GET_KEYSTATE_WPARAM(message.wParam) & MK_SHIFT) != 0});
        return true;
    }
    if (message.message == WM_CAPTURECHANGED) {
        cancelPointerDrag();
        return true;
    }

    if (message.message == WM_KEYDOWN || message.message == WM_SYSKEYDOWN) {
        EditorKeyEvent event{};
        if (!editorKeyEventFromNativeMessage(message.message, message.wParam, control, shift, alt, event))
            return false;
        open = handleKey(event);
        return true;
    }

    if (message.message == WM_CHAR || message.message == WM_SYSCHAR) {
        EditorKeyEvent event{};
        if (!editorTextEventFromNativeMessage(message.message, message.wParam, control, shift, alt, event))
            return false;
        open = handleKey(event);
        return true;
    }
    return false;
}

int Editor::run() {
    bool open = true;
    nextBlink = Clock::now() + milliseconds(500);
    while (open) {
        pollFileDialog();
        MSG message{};
        while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
            if (message.message == WM_QUIT) {
                open = false;
                break;
            }
            partialRedrawLine = -1;
            partialRedrawCaret = false;
            partialRedrawPanel = PanelRedraw::NoPanel;
            bool control = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
            bool shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
            bool alt = (GetKeyState(VK_MENU) & 0x8000) != 0;
            if (!dispatchWin32InputMessage(message, control, shift, alt, open)) switch (message.message) {
                case WM_SIZE:
                    width = std::max(1, int(LOWORD(message.lParam)));
                    height = std::max(1, int(HIWORD(message.lParam)));
                    horizontalScroll = std::min(horizontalScroll, maxHorizontalScroll());
                    dirty = true;
                    break;
                case WM_PAINT: {
                    PAINTSTRUCT paint{};
                    BeginPaint(window, &paint);
                    EndPaint(window, &paint);
                    dirty = true;
                    break;
                }
                default:
                    TranslateMessage(&message);
                    DispatchMessageW(&message);
                    break;
            }
            if (!open || !running) {
                open = false;
                break;
            }
        }
        if (!open) break;
        auto remaining = nextBlink - Clock::now();
        if (remaining <= Clock::duration::zero()) {
            nextBlink = Clock::now() + milliseconds(500);
            bool toggle = blinkEnabled && mode == Mode::Normal;
            if (toggle) caretVisible = !caretVisible;
            if (toggle && terminalFocused) dirty = true;
            if (dirty) { if (!renderIfDirty()) return 1; }
            else if (toggle) drawCaretLine();
            remaining = nextBlink - Clock::now();
        }
        if (dirty && !renderIfDirty()) return 1;
        DWORD waitMs = DWORD(std::max<long long>(0, duration_cast<milliseconds>(remaining).count()));
        if (fileDialogTask.valid()) waitMs = std::min<DWORD>(waitMs, 30);
        MsgWaitForMultipleObjectsEx(0, nullptr, waitMs, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
    }
    return 0;
}

#endif
