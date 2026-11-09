#include "editor.h"

#ifndef _WIN32
#include <X11/keysym.h>
#else
#include <commdlg.h>
#include <windowsx.h>
#endif

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <numeric>
#include <sstream>
#ifndef _WIN32
#include <sys/select.h>
#include <sys/ipc.h>
#include <sys/shm.h>
#endif

using namespace std::chrono;

namespace {

std::filesystem::path preferencesFilePath() {
#ifdef _WIN32
    const char* base = std::getenv("APPDATA");
    if (!base || !*base) return {};
    return std::filesystem::path(base) / "citetext" / "settings.ini";
#else
    const char* configHome = std::getenv("XDG_CONFIG_HOME");
    if (configHome && *configHome) return std::filesystem::path(configHome) / "citetext" / "settings.ini";
    const char* home = std::getenv("HOME");
    if (!home || !*home) return {};
    return std::filesystem::path(home) / ".config" / "citetext" / "settings.ini";
#endif
}

}  // namespace

Editor::Editor(const char* path, bool softwareOnly, bool useFullscreen, bool backendExplicit, bool restoreLastFile)
    : filePath(path ? path : ""), x11Only(softwareOnly), fullscreen(useFullscreen) {
    start = Clock::now();
    loadPreferences(backendExplicit, restoreLastFile);
#if !EDITOR_ENABLE_OPENGL
    x11Only = true;
#endif
    if (!filePath.empty() && loadFile()) {
        title = "Lazy Text Editor - " + filePath;
        if (path) savePreferences();
    } else if (!path) {
        filePath.clear();
    }
    if (lines.empty()) lines.emplace_back();
    std::error_code explorerError;
    if (workspaceRoot.empty() || !std::filesystem::is_directory(workspaceRoot, explorerError))
        workspaceRoot = std::filesystem::current_path(explorerError);
    refreshExplorer();
    DocumentTab initialTab;
    initialTab.filePath = filePath;
    initialTab.lines = lines;
    tabs.push_back(std::move(initialTab));
}

void Editor::loadPreferences(bool backendExplicit, bool restoreLastFile) {
    std::ifstream input(preferencesFilePath());
    std::string lastFile;
    std::string savedWorkspace;
    std::string line;
    bool rendererConfigured = false;
    while (std::getline(input, line)) {
        const size_t separator = line.find('=');
        if (separator == std::string::npos) continue;
        const std::string key = line.substr(0, separator);
        const std::string value = line.substr(separator + 1);
        try {
            if (key == "font_size") fontSize = std::clamp(std::stoi(value), 8, 96);
            else if (key == "tab_width") tabWidth = std::clamp(std::stoi(value), 1, 8);
            else if (key == "blink_enabled") blinkEnabled = std::stoi(value) != 0;
            else if (key == "highlight_line") highlightLine = std::stoi(value) != 0;
            else if (key == "ui_zoom") uiZoomPercent = std::clamp(std::stoi(value), 50, 200);
            else if (key == "ui_font_size") uiFontSize = std::clamp(std::stoi(value), 8, 48);
            else if (key == "caret_width") caretWidth = std::clamp(std::stoi(value), 1, 12);
            else if (key == "scrollbar_width") scrollbarWidth = std::clamp(std::stoi(value), 16, 32);
            else if (key == "text_padding") textPadding = std::clamp(std::stoi(value), 0, 16);
            else if (key == "line_numbers") lineNumbers = std::stoi(value) != 0;
            else if (key == "internal_file_dialog") internalFileDialog = std::stoi(value) != 0;
            else if (key == "recent_location") {
                std::string location;
                std::istringstream parser(value);
                if (parser >> std::quoted(location) && !location.empty() && recentLocations.size() < 5)
                    recentLocations.push_back(std::move(location));
            }
            else if (key == "renderer") {
                preferredSoftware = value == "software";
                rendererConfigured = true;
            }
            else if (key == "last_file") {
                std::istringstream parser(value);
                parser >> std::quoted(lastFile);
            }
            else if (key == "workspace") {
                std::istringstream parser(value);
                parser >> std::quoted(savedWorkspace);
            }
        } catch (const std::exception&) {
        }
    }
    if (filePath.empty() && restoreLastFile) filePath = lastFile;
    if (!savedWorkspace.empty()) {
        std::error_code workspaceError;
        std::filesystem::path candidate = std::filesystem::u8path(savedWorkspace);
        if (std::filesystem::is_directory(candidate, workspaceError)) workspaceRoot = std::move(candidate);
    }
    if (!rendererConfigured) preferredSoftware = x11Only;
    if (!backendExplicit && rendererConfigured) x11Only = preferredSoftware;
#if !EDITOR_ENABLE_OPENGL
    preferredSoftware = true;
#endif
}

void Editor::savePreferences() const {
    const std::filesystem::path path = preferencesFilePath();
    if (path.empty()) return;
    std::error_code error;
    std::filesystem::create_directories(path.parent_path(), error);
    if (error) return;
    std::ofstream output(path, std::ios::trunc);
    if (!output) return;
    output << "font_size=" << fontSize << '\n'
           << "tab_width=" << tabWidth << '\n'
           << "blink_enabled=" << int(blinkEnabled) << '\n'
           << "highlight_line=" << int(highlightLine) << '\n'
           << "ui_zoom=" << uiZoomPercent << '\n'
           << "ui_font_size=" << uiFontSize << '\n'
           << "caret_width=" << caretWidth << '\n'
           << "scrollbar_width=" << scrollbarWidth << '\n'
           << "text_padding=" << textPadding << '\n'
           << "line_numbers=" << int(lineNumbers) << '\n'
           << "internal_file_dialog=" << int(internalFileDialog) << '\n'
           << "renderer=" << (preferredSoftware ? "software" : "opengl") << '\n'
           << "workspace=" << std::quoted(workspaceRoot.u8string()) << '\n'
           << "last_file=" << std::quoted(filePath) << '\n';
    for (const auto& location : recentLocations) output << "recent_location=" << std::quoted(location) << '\n';
}

Editor::~Editor() {
#ifdef _WIN32
#if EDITOR_ENABLE_OPENGL
    if (context) {
        wglMakeCurrent(deviceContext, context);
        if (atlas) glDeleteTextures(1, &atlas);
        if (uiAtlas) glDeleteTextures(1, &uiAtlas);
        wglMakeCurrent(nullptr, nullptr);
        wglDeleteContext(context);
    }
#endif
    if (deviceContext && window) ReleaseDC(window, deviceContext);
    if (window) DestroyWindow(window);
#else
    stopTerminalShell();
#if EDITOR_ENABLE_OPENGL
    if (display && context) {
        glXMakeCurrent(display, None, nullptr);
        if (atlas) glDeleteTextures(1, &atlas);
        if (uiAtlas) glDeleteTextures(1, &uiAtlas);
        glXDestroyContext(display, context);
    }
#endif
    if (image) {
        if (imageUsesShm && display) {
            XShmDetach(display, &shmInfo);
            XSync(display, False);
            image->data = nullptr;
            XDestroyImage(image);
            if (shmInfo.shmaddr && shmInfo.shmaddr != reinterpret_cast<char*>(-1)) shmdt(shmInfo.shmaddr);
        } else {
            if (image->data) std::free(image->data);
            image->data = nullptr;
            XDestroyImage(image);
        }
    }
    if (gc) XFreeGC(display, gc);
    if (arrowCursor != None) XFreeCursor(display, arrowCursor);
    if (textCursor != None) XFreeCursor(display, textCursor);
    if (handCursor != None) XFreeCursor(display, handCursor);
    if (resizeHorizontalCursor != None) XFreeCursor(display, resizeHorizontalCursor);
    if (resizeVerticalCursor != None) XFreeCursor(display, resizeVerticalCursor);
    if (display && window) XDestroyWindow(display, window);
    if (display && colormap) XFreeColormap(display, colormap);
    if (display) XCloseDisplay(display);
#endif
}

bool Editor::initializeWindow() {
    auto initStart = Clock::now();
    if (!initializeNativeWindow()) return false;
    windowInitDuration = elapsed(initStart);
    windowShownAt = Clock::now();
#ifndef _WIN32
    if (terminalVisible && !startTerminalShell()) terminalOutput.emplace_back("Unable to start Bash");
#endif
    return true;
}

int Editor::runBenchmark(int frames, const char* screenshotPath) {
    if (frames < 1) frames = 1;
    if (!initializeWindow()) return 1;
    benchmarkTimings = x11Only;

#ifdef _WIN32
    captureGlFrame = screenshotPath && !x11Only;
#endif
    auto firstFrameStart = Clock::now();
    if (!renderIfDirty()) return 1;
    double firstFrameDuration = elapsed(firstFrameStart);
    double startupDuration = elapsed(start);
    if (screenshotPath && !saveScreenshot(screenshotPath)) return 1;

    std::vector<double> frameTimes;
    std::vector<double> softwareDrawTimes, softwarePresentTimes, pixelConversionTimes, x11UploadTimes;
    frameTimes.reserve(size_t(frames));
    if (x11Only) {
        softwareDrawTimes.reserve(size_t(frames));
        softwarePresentTimes.reserve(size_t(frames));
        pixelConversionTimes.reserve(size_t(frames));
        x11UploadTimes.reserve(size_t(frames));
    }
    for (int frame = 0; frame < frames; ++frame) {
        dirty = true;
        auto frameStart = Clock::now();
        if (!renderIfDirty()) return 1;
        frameTimes.push_back(elapsed(frameStart));
        if (x11Only) {
            softwareDrawTimes.push_back(lastSoftwareDrawMs);
            softwarePresentTimes.push_back(lastSoftwarePresentMs);
            pixelConversionTimes.push_back(lastPixelConversionMs);
            x11UploadTimes.push_back(lastX11UploadMs);
        }
    }
    std::sort(frameTimes.begin(), frameTimes.end());
    double mean = std::accumulate(frameTimes.begin(), frameTimes.end(), 0.0) / frameTimes.size();
    double median = frameTimes[(frameTimes.size() - 1) / 2];
    size_t p95Index = (frameTimes.size() * 95 + 99) / 100 - 1;
#ifdef _WIN32
    constexpr const char* softwareBackendName = "software";
#else
    constexpr const char* softwareBackendName = "x11";
#endif
        printf("EDITOR_BENCH backend=%s size=%dx%d window_init_ms=%.3f renderer_init_ms=%.3f startup_ms=%.3f "
            "first_frame_ms=%.3f steady_mean_ms=%.3f steady_median_ms=%.3f steady_p95_ms=%.3f frames=%zu screenshot=%s\n",
            x11Only ? softwareBackendName : "gl", width, height, windowInitDuration, rendererInitDuration, startupDuration,
           firstFrameDuration, mean, median, frameTimes[p95Index], frameTimes.size(),
           screenshotPath ? screenshotPath : "none");
    if (x11Only) {
        double softwareDrawMean = std::accumulate(softwareDrawTimes.begin(), softwareDrawTimes.end(), 0.0) / softwareDrawTimes.size();
        double softwarePresentMean = std::accumulate(softwarePresentTimes.begin(), softwarePresentTimes.end(), 0.0) / softwarePresentTimes.size();
        double x11UploadMean = std::accumulate(x11UploadTimes.begin(), x11UploadTimes.end(), 0.0) / x11UploadTimes.size();
    #ifdef _WIN32
        printf("SOFTWARE_STAGES software_draw_mean_ms=%.3f software_present_mean_ms=%.3f measured_total_mean_ms=%.3f frames=%zu\n",
               softwareDrawMean, softwarePresentMean, mean, frameTimes.size());
        printf("GDI_PRESENT upload_mean_ms=%.3f direct_framebuffer=%s frames=%zu\n",
               x11UploadMean, lastDirectPixelPath ? "yes" : "no", frameTimes.size());
    #else
        double pixelConversionMean = std::accumulate(pixelConversionTimes.begin(), pixelConversionTimes.end(), 0.0) / pixelConversionTimes.size();
        printf("X11_STAGES software_draw_mean_ms=%.3f software_present_mean_ms=%.3f measured_total_mean_ms=%.3f frames=%zu\n",
               softwareDrawMean, softwarePresentMean, mean, frameTimes.size());
         printf("X11_PRESENT pixel_conversion_mean_ms=%.3f x11_upload_mean_ms=%.3f direct_framebuffer=%s frames=%zu\n",
             pixelConversionMean, x11UploadMean, lastDirectPixelPath ? "yes" : "no", frameTimes.size());
    #endif
        std::vector<double> caretLineTimes;
        caretLineTimes.reserve(size_t(frames));
        for (int frame = 0; frame < frames; ++frame) {
            caretVisible = !caretVisible;
            auto partialStart = Clock::now();
            if (!redrawSoftwareLine(cursorLine)) break;
            caretLineTimes.push_back(elapsed(partialStart));
        }
        if (!caretLineTimes.empty()) {
            double caretLineMean = std::accumulate(caretLineTimes.begin(), caretLineTimes.end(), 0.0) / caretLineTimes.size();
        #ifdef _WIN32
                 printf("SOFTWARE_PARTIAL caret_line_mean_ms=%.3f region=%dx%d frames=%zu\n",
                     caretLineMean, std::max(1, width - scrollbarWidthPx()), lineHeight, caretLineTimes.size());
        #else
                 printf("X11_PARTIAL caret_line_mean_ms=%.3f region=%dx%d frames=%zu\n",
                   caretLineMean, std::max(1, width - scrollbarWidthPx()), lineHeight, caretLineTimes.size());
        #endif
        }
    }
    return 0;
}

bool Editor::saveScreenshot(const char* path) {
#ifdef _WIN32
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
#else
    XSync(display, False);
    XImage* capture = XGetImage(display, window, 0, 0, unsigned(width), unsigned(height), AllPlanes, ZPixmap);
    if (!capture) {
        std::fprintf(stderr, "Could not capture editor window\n");
        return false;
    }
    FILE* output = std::fopen(path, "wb");
    if (!output) {
        std::perror("screenshot");
        XDestroyImage(capture);
        return false;
    }
    std::fprintf(output, "P6\n%d %d\n255\n", width, height);
    auto channel = [](unsigned long pixel, unsigned long mask) {
        if (!mask) return static_cast<unsigned char>(0);
        unsigned int shift = 0;
        while (((mask >> shift) & 1ul) == 0) ++shift;
        unsigned long maxValue = mask >> shift;
        return static_cast<unsigned char>(((pixel & mask) >> shift) * 255ul / maxValue);
    };
    unsigned char rgb[3];
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            unsigned long pixel = XGetPixel(capture, x, y);
            rgb[0] = channel(pixel, capture->red_mask);
            rgb[1] = channel(pixel, capture->green_mask);
            rgb[2] = channel(pixel, capture->blue_mask);
            if (std::fwrite(rgb, sizeof(rgb), 1, output) != 1) {
                std::fclose(output);
                XDestroyImage(capture);
                std::fprintf(stderr, "Could not write screenshot\n");
                return false;
            }
        }
    }
    bool saved = std::fclose(output) == 0;
    XDestroyImage(capture);
    return saved;
#endif
}

#ifdef _WIN32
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
#endif

int Editor::run() {
#ifdef _WIN32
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
#else
    bool open = true;
    auto updatePointerArea = [&](int x, int y) {
        updatePointerCursor(x, y);
        updateTabCloseHover(x, y);
        bool overEditor = x >= editorContentLeft() && x < width && y >= editorContentTop() && y < editorContentBottom();
        if (pointerOverEditorArea != overEditor) {
            pointerOverEditorArea = overEditor;
            dirty = true;
        }
    };
    nextBlink = Clock::now() + milliseconds(500);
    while (open) {
        pollFileDialog();
        pollTerminalOutput();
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
        // Events already buffered by Xlib are invisible to select(), so check the queue first.
        if (!XPending(display)) {
            if (dirty && !renderIfDirty()) return 1;
            auto remainingUs = std::max<long long>(0, duration_cast<microseconds>(remaining).count());
            if (fileDialogTask.valid()) remainingUs = std::min<long long>(remainingUs, 30000);
            timeval timeout{long(remainingUs / 1000000), long(remainingUs % 1000000)};
            fd_set input;
            FD_ZERO(&input);
            int xfd = ConnectionNumber(display);
            FD_SET(xfd, &input);
            int maxFd = xfd;
            if (terminalMasterFd >= 0) {
                FD_SET(terminalMasterFd, &input);
                maxFd = std::max(maxFd, terminalMasterFd);
            }
            int ready = select(maxFd + 1, &input, nullptr, nullptr, &timeout);
            if (ready <= 0) continue;
            pollTerminalOutput();
            if (!XPending(display)) continue;
        }
        XEvent event;
        XNextEvent(display, &event);
        if (event.type == MotionNotify) {
            XEvent latest;
            while (XCheckTypedWindowEvent(display, window, MotionNotify, &latest)) event = latest;
            updatePointerArea(event.xmotion.x, event.xmotion.y);
        }
        partialRedrawLine = -1;
        switch (event.type) {
            case Expose:
                if (event.xexpose.count == 0) dirty = true;
                break;
            case ConfigureNotify: {
                XEvent latest;
                while (XCheckTypedWindowEvent(display, window, ConfigureNotify, &latest)) event = latest;
                int nextWidth = std::max(1, event.xconfigure.width);
                int nextHeight = std::max(1, event.xconfigure.height);
                if (width != nextWidth || height != nextHeight) {
                    width = nextWidth;
                    height = nextHeight;
                    horizontalScroll = std::min(horizontalScroll, maxHorizontalScroll());
#ifndef _WIN32
                    resizeTerminal();
#endif
                    dirty = true;
                }
                break;
            }
            case ButtonPress:
                updatePointerArea(event.xbutton.x, event.xbutton.y);
                handleButtonPress({event.xbutton.x, event.xbutton.y, int(event.xbutton.button),
                                   (event.xbutton.state & ControlMask) != 0,
                                   (event.xbutton.state & ShiftMask) != 0});
                break;
            case ButtonRelease:
                if (event.xbutton.button == Button1) {
                    if (draggingScrollbar || draggingHorizontalScrollbar || draggingSelection || draggingExplorerSplitter ||
                        draggingTerminalSplitter || draggingExplorerScrollbar || draggingTerminalScrollbar) dirty = true;
                    draggingScrollbar = false;
                    draggingHorizontalScrollbar = false;
                    draggingSelection = false;
                    draggingTerminalSelection = false;
                    draggingExplorerSplitter = false;
                    draggingTerminalSplitter = false;
                    draggingExplorerScrollbar = false;
                    draggingTerminalScrollbar = false;
                }
                break;
            case EnterNotify:
                updatePointerArea(event.xcrossing.x, event.xcrossing.y);
                break;
            case LeaveNotify:
                updatePointerArea(-1, -1);
                break;
            case MotionNotify:
                if (draggingHorizontalScrollbar) {
                    int trackWidth = horizontalScrollbarTrackWidth();
                    int thumbWidth = horizontalScrollbarThumbWidth();
                    int travel = std::max(1, trackWidth - thumbWidth);
                    int position = std::clamp(event.xmotion.x - horizontalScrollbarTrackLeft() -
                                               horizontalScrollbarGrabOffset, 0, travel);
                    horizontalScroll = maxHorizontalScroll()
                        ? int(std::lround(double(position) / travel * maxHorizontalScroll())) : 0;
                    dirty = true;
                } else if (draggingScrollbar) {
                    int top = editorContentTop() + 4;
                    int track = std::max(1, editorContentBottom() - top - scaleUi(8) - horizontalScrollbarHeight());
                    int thumb = scrollbarThumbHeight(track);
                    int travel = std::max(1, track - thumb);
                    int position = std::clamp(event.xmotion.y - top - scrollbarGrabOffset, 0, travel);
                    scroll = size_t(std::lround(double(position) / travel * maxScroll()));
                    dirty = true;
                } else if (draggingTerminalScrollbar) {
                    int trackTop = terminalOutputTop();
                    int track = std::max(1, terminalOutputBottom() - trackTop);
                    int thumb = terminalScrollbarThumbHeight(track);
                    int travel = std::max(1, track - thumb);
                    int position = std::clamp(event.xmotion.y - trackTop - terminalScrollbarGrabOffset, 0, travel);
                    terminalScroll = size_t(std::lround(double(position) / travel * maxTerminalScroll()));
                    dirty = true;
                } else if (draggingTerminalSelection) {
                    updateTerminalSelection(event.xmotion.x, event.xmotion.y);
                } else if (draggingSelection) {
                    placeCaret(event.xmotion.x, event.xmotion.y);
                    updateSelection();
                    dirty = true;
                } else if (draggingExplorerSplitter) {
                    int pixels = std::clamp(event.xmotion.x, scaleUi(140), maxExplorerWidthPx());
                    explorerWidth = std::max(140, (pixels * 100 + uiZoomPercent / 2) / uiZoomPercent);
#ifndef _WIN32
                    resizeTerminal();
#endif
                    dirty = true;
                } else if (draggingTerminalSplitter) {
                    int pixels = std::clamp(explorerContentBottom() - event.xmotion.y,
                                            scaleUi(80), maxTerminalHeightPx());
                    terminalHeight = std::max(80, (pixels * 100 + uiZoomPercent / 2) / uiZoomPercent);
#ifndef _WIN32
                    resizeTerminal();
#endif
                    dirty = true;
                } else if (draggingExplorerScrollbar) {
                    int trackTop = menuBarHeight() + scaleUi(38);
                    int trackHeight = std::max(1, explorerContentBottom() - trackTop);
                    int thumbHeight = std::max(scaleUi(24), int(double(trackHeight) * explorerVisibleEntries() /
                                                                  std::max<size_t>(1, explorerItems.size())));
                    int travel = std::max(1, trackHeight - thumbHeight);
                    int position = std::clamp(event.xmotion.y - trackTop - explorerScrollbarGrabOffset, 0, travel);
                    explorerScroll = size_t(std::lround(double(position) / travel * maxExplorerScroll()));
                    dirty = true;
                } else {
                    int nextMenu = -1;
                    if (event.xmotion.y < menuBarHeight()) {
                        if (event.xmotion.x < scaleUi(76)) nextMenu = 0;
                        else if (event.xmotion.x < scaleUi(160)) nextMenu = 1;
                    }
                    int nextItem = -1;
                    if (menuOpen >= 0 && event.xmotion.y >= menuBarHeight()) {
                        int menuX = scaleUi(menuOpen == 0 ? 8 : 72);
                        int count = menuOpen == 0 ? 5 : 10;
                        int row = (event.xmotion.y - menuBarHeight()) / menuItemHeightPx();
                        if (event.xmotion.x >= menuX && event.xmotion.x < menuX + menuWidthPx() && row >= 0 && row < count)
                            nextItem = row;
                    }
                    if (menuOpen >= 0 && nextMenu >= 0 && nextMenu != menuOpen) {
                        menuOpen = nextMenu;
                        nextItem = -1;
                    }
                    if (hoveredMenu != nextMenu || hoveredMenuItem != nextItem) {
                        hoveredMenu = nextMenu;
                        hoveredMenuItem = nextItem;
                        dirty = true;
                    }
                }
                break;
            case KeyPress:
            {
                char text[16]{};
                KeySym symbol = NoSymbol;
                int textLength = XLookupString(&event.xkey, text, sizeof(text), &symbol, nullptr);
                EditorKeyEvent keyEvent;
                keyEvent.key = editorKeyFromNative(static_cast<unsigned long>(symbol));
                keyEvent.control = (event.xkey.state & ControlMask) != 0;
                keyEvent.shift = (event.xkey.state & ShiftMask) != 0;
                keyEvent.alt = (event.xkey.state & Mod1Mask) != 0;
                keyEvent.text.assign(text, size_t(std::max(0, textLength)));
                open = handleKey(keyEvent);
                break;
            }
            case ClientMessage:
                if (Atom(event.xclient.data.l[0]) == wmDelete) open = false;
                break;
            case SelectionRequest:
            case SelectionNotify:
                handleSelectionEvent(event);
                break;
        }
        if (!running) open = false;
        // Render once per event batch so resizes use only the latest size.
        if (open && !XPending(display) && !renderIfDirty()) return 1;
    }
    return 0;
#endif
}

double Editor::elapsed(Clock::time_point from) {
    return duration<double, std::milli>(Clock::now() - from).count();
}

int Editor::scaleUi(int value) const { return std::max(1, (value * uiZoomPercent + 50) / 100); }
int Editor::textPaddingPx() const { return (textPadding * uiZoomPercent + 50) / 100; }
int Editor::menuBarHeight() const { return scaleUi(kMenuBarHeight); }
int Editor::statusBarHeight() const { return scaleUi(kStatusBarHeight); }
int Editor::scrollbarWidthPx() const { return scaleUi(scrollbarWidth); }
int Editor::menuItemHeightPx() const { return scaleUi(menuItemHeight); }
int Editor::menuWidthPx() const { return scaleUi(menuWidth); }
int Editor::tabBarHeight() const { return scaleUi(kTabBarHeight); }
int Editor::tabNavigationWidth() const {
    int available = std::max(scaleUi(1), width - editorContentLeft());
    int tabWidth = std::max(scaleUi(80), std::min(scaleUi(180), available / 3));
    size_t slots = std::max<size_t>(1, size_t(available / tabWidth));
    return tabs.size() > slots ? scaleUi(36) : 0;
}
int Editor::tabWidthPx() const {
    int available = std::max(scaleUi(1), width - editorContentLeft() - tabNavigationWidth());
    return std::max(scaleUi(80), std::min(scaleUi(180), available / 3));
}
size_t Editor::visibleTabCount() const {
    int available = std::max(scaleUi(1), width - editorContentLeft() - tabNavigationWidth());
    return std::max<size_t>(1, size_t(available / tabWidthPx()));
}
int Editor::editorContentTop() const { return menuBarHeight() + tabBarHeight(); }
int Editor::maxExplorerWidthPx() const { return std::max(scaleUi(140), width - scaleUi(220)); }
int Editor::maxTerminalHeightPx() const {
    return std::max(scaleUi(80), height - statusBarHeight() - editorContentTop() - scaleUi(80));
}
int Editor::explorerWidthPx() const { return explorerVisible ? std::clamp(scaleUi(explorerWidth), scaleUi(140), maxExplorerWidthPx()) : 0; }
int Editor::terminalHeightPx() const { return terminalVisible ? std::clamp(scaleUi(terminalHeight), scaleUi(80), maxTerminalHeightPx()) : 0; }
int Editor::editorContentLeft() const { return explorerWidthPx(); }
int Editor::textContentLeft() const {
    return editorContentLeft() + textPaddingPx() * 2 + lineNumberGutterWidth() +
           (lineNumbers ? scaleUi(6) : 0);
}
int Editor::textViewportWidth() const {
    return std::max(1, width - scrollbarWidthPx() - textPaddingPx() - textContentLeft());
}
int Editor::editorContentBottom() const { return height - statusBarHeight() - terminalHeightPx(); }
int Editor::explorerContentBottom() const { return height - statusBarHeight(); }
size_t Editor::explorerVisibleEntries() const {
    return size_t(std::max(1, (explorerContentBottom() - menuBarHeight() - scaleUi(38)) / scaleUi(24)));
}
size_t Editor::maxExplorerScroll() const {
    size_t visible = explorerVisibleEntries();
    return explorerItems.size() > visible ? explorerItems.size() - visible : 0;
}
int Editor::visibleRows() const {
    int reservedScrollbarHeight = maxHorizontalScroll() > 0 ? horizontalScrollbarHeight() : 0;
    return std::max(1, (editorContentBottom() - editorContentTop() - textPaddingPx() - scaleUi(6) - reservedScrollbarHeight) / lineHeight);
}
size_t Editor::maxScroll() const {
    size_t rows = totalVisualRows();
    return rows > size_t(visibleRows()) ? rows - size_t(visibleRows()) : 0;
}
size_t Editor::terminalLineCount() const {
#ifndef _WIN32
    if (terminalScreenMode) return terminalScreen.size();
#endif
    size_t count = terminalOutput.size();
#ifndef _WIN32
    if (terminalFocused || !terminalCurrentLine.empty()) ++count;
#endif
    return count;
}
int Editor::terminalOutputTop() const { return editorContentBottom() + scaleUi(32); }
int Editor::terminalOutputBottom() const { return explorerContentBottom() - scaleUi(6); }
int Editor::terminalColumns() const {
    return std::clamp((width - editorContentLeft() - scrollbarWidthPx() - scaleUi(24)) /
        std::max(1, uiGlyphs['W'].advance), 1, 500);
}

int Editor::terminalVisibleRows() const {
    int rowHeight = std::max(1, uiLineHeight + scaleUi(3));
    return std::max(0, (terminalOutputBottom() - terminalOutputTop()) / rowHeight);
}
size_t Editor::maxTerminalScroll() const {
    size_t visible = size_t(terminalVisibleRows());
    size_t count = terminalLineCount();
    return count > visible ? count - visible : 0;
}
int Editor::terminalScrollbarThumbHeight(int track) const {
    size_t count = terminalLineCount();
    size_t visible = size_t(terminalVisibleRows());
    if (count <= visible || count == 0) return track;
    return std::min(track, std::max(scaleUi(28), int(double(track) * visible / count)));
}
int Editor::horizontalScrollbarHeight() const { return scrollbarWidthPx(); }
int Editor::horizontalScrollbarTop() const { return editorContentBottom() - horizontalScrollbarHeight(); }
int Editor::horizontalScrollbarTrackLeft() const { return textContentLeft(); }
int Editor::horizontalScrollbarTrackWidth() const {
    return textViewportWidth();
}
int Editor::horizontalScrollbarThumbWidth() const {
    int trackWidth = horizontalScrollbarTrackWidth();
    int viewportWidth = textViewportWidth();
    int totalWidth = viewportWidth + maxHorizontalScroll();
    if (totalWidth <= viewportWidth) return trackWidth;
    return std::min(trackWidth, std::max(scaleUi(28), int(double(trackWidth) * viewportWidth / totalWidth)));
}
int Editor::horizontalScrollbarThumbLeft() const {
    int travel = std::max(0, horizontalScrollbarTrackWidth() - horizontalScrollbarThumbWidth());
    int range = maxHorizontalScroll();
    return horizontalScrollbarTrackLeft() + (range ? int(double(horizontalScroll) / range * travel) : 0);
}
int Editor::lineNumberGutterWidth() const {
    if (!lineNumbers) return 0;
    if (lineWrap) {
        int numberWidth = 0;
        for (unsigned char digit : std::to_string(lines.size())) numberWidth += glyphs[digit].advance;
        return textPaddingPx() * 3 + numberWidth;
    }
    if (horizontalExtentDirty) {
        maxLinePixelWidthCache = 0;
        for (size_t line = 0; line < lines.size(); ++line)
            maxLinePixelWidthCache = std::max(maxLinePixelWidthCache, textPixelWidth(line, lines[line].size()));
        horizontalExtentDirty = false;
    }
    auto numberPixelWidth = [&](size_t number) {
        int pixels = 0;
        for (unsigned char digit : std::to_string(number)) pixels += glyphs[digit].advance;
        return pixels;
    };
    int gutterWidth = textPaddingPx() * 3 + numberPixelWidth(scroll + 1);
    int availableHeight = std::max(1, editorContentBottom() - editorContentTop() - textPaddingPx() - scaleUi(6));
    for (int attempt = 0; attempt < 3; ++attempt) {
        int viewportWidth = std::max(1, width - scrollbarWidthPx() - editorContentLeft() -
                         textPaddingPx() * 3 - gutterWidth - (lineNumbers ? scaleUi(6) : 0));
        int reservedHeight = maxLinePixelWidthCache > viewportWidth ? horizontalScrollbarHeight() : 0;
        int rows = std::max(1, (availableHeight - reservedHeight) / lineHeight);
        size_t visibleEnd = std::min(lines.size(), scroll + size_t(rows));
        int widestVisibleNumber = 0;
        for (size_t line = scroll; line < visibleEnd; ++line)
            widestVisibleNumber = std::max(widestVisibleNumber, numberPixelWidth(line + 1));
        int nextWidth = textPaddingPx() * 3 + widestVisibleNumber;
        if (nextWidth == gutterWidth) break;
        gutterWidth = nextWidth;
    }
    return gutterWidth;
}
int Editor::textPixelWidth(size_t line, size_t column) const {
    int pixelWidth = 0;
    const std::string& text = lines[line];
    for (size_t index = 0; index < std::min(column, text.size()); ++index) {
        unsigned char ch = static_cast<unsigned char>(text[index]);
        pixelWidth += ch >= 32 && ch <= 126 ? glyphs[ch].advance : fontSize / 2;
    }
    return pixelWidth;
}

size_t Editor::wrappedSegmentEnd(size_t line, size_t startColumn) const {
    if (!lineWrap) return lines[line].size();
    const std::string& text = lines[line];
    int available = textViewportWidth();
    int used = 0;
    size_t column = startColumn;
    while (column < text.size()) {
        unsigned char ch = static_cast<unsigned char>(text[column]);
        int advance = ch >= 32 && ch <= 126 ? glyphs[ch].advance : fontSize / 2;
        if (column > startColumn && used + advance > available) break;
        used += advance;
        ++column;
    }
    return column;
}

size_t Editor::visualRowCount(size_t line) const {
    if (!lineWrap) return 1;
    size_t count = 0, column = 0;
    do {
        size_t next = wrappedSegmentEnd(line, column);
        if (next == column && column < lines[line].size()) ++next;
        column = next;
        ++count;
    } while (column < lines[line].size());
    return count;
}

size_t Editor::totalVisualRows() const {
    size_t rows = 0;
    for (size_t line = 0; line < lines.size(); ++line) rows += visualRowCount(line);
    return rows;
}

std::pair<size_t, size_t> Editor::visualRowPosition(size_t visualRow) const {
    for (size_t line = 0; line < lines.size(); ++line) {
        size_t count = visualRowCount(line);
        if (visualRow < count) {
            size_t column = 0;
            for (size_t segment = 0; segment < visualRow; ++segment)
                column = wrappedSegmentEnd(line, column);
            return {line, column};
        }
        visualRow -= count;
    }
    return {lines.empty() ? 0 : lines.size() - 1, lines.empty() ? 0 : lines.back().size()};
}

size_t Editor::visualRowForPosition(size_t line, size_t column) const {
    size_t visualRow = 0;
    for (size_t current = 0; current < std::min(line, lines.size()); ++current)
        visualRow += visualRowCount(current);
    if (!lineWrap || line >= lines.size()) return visualRow;
    size_t start = 0;
    while (start < lines[line].size()) {
        size_t end = wrappedSegmentEnd(line, start);
        if (column < end || end >= lines[line].size()) return visualRow;
        start = end;
        ++visualRow;
    }
    return visualRow;
}

int Editor::maxHorizontalScroll() const {
    if (lineWrap) return 0;
    if (horizontalExtentDirty) {
        maxLinePixelWidthCache = 0;
        for (size_t line = 0; line < lines.size(); ++line)
            maxLinePixelWidthCache = std::max(maxLinePixelWidthCache, textPixelWidth(line, lines[line].size()));
        horizontalExtentDirty = false;
    }
    int viewportWidth = textViewportWidth();
    return std::max(0, maxLinePixelWidthCache - viewportWidth);
}

void Editor::ensureCaretHorizontallyVisible() {
    if (lineWrap) {
        horizontalScroll = 0;
        return;
    }
    int viewportWidth = textViewportWidth();
    int caretX = textPixelWidth(cursorLine, cursorColumn);
    if (caretX < horizontalScroll) horizontalScroll = caretX;
    else if (caretX + caretWidth > horizontalScroll + viewportWidth)
        horizontalScroll = caretX + caretWidth - viewportWidth;
    horizontalScroll = std::clamp(horizontalScroll, 0, maxHorizontalScroll());
}

void Editor::ensureCaretVerticallyVisible() {
    size_t caretRow = visualRowForPosition(cursorLine, cursorColumn);
    if (caretRow < scroll) scroll = caretRow;
    else if (caretRow >= scroll + size_t(visibleRows()))
        scroll = caretRow - size_t(visibleRows()) + 1;
    scroll = std::min(scroll, maxScroll());
}

int Editor::scrollbarThumbHeight(int track) const {
    size_t rows = totalVisualRows();
    if (rows <= size_t(visibleRows())) return track;
    return std::min(track, std::max(scaleUi(28), int(double(track) * visibleRows() / rows)));
}

void Editor::handleButtonPress(const EditorPointerEvent& event) {
    if (mode != Mode::Normal) {
        handleModalClick(event);
        return;
    }
    if (event.button == 4 || event.button == 5) {
        if (explorerVisible && event.x < explorerWidthPx() && event.y >= menuBarHeight() && event.y < explorerContentBottom()) {
            size_t step = 3;
            if (event.button == 4) explorerScroll = explorerScroll > step ? explorerScroll - step : 0;
            else explorerScroll = std::min(maxExplorerScroll(), explorerScroll + step);
            dirty = true;
            return;
        }
        if (terminalVisible && event.x >= editorContentLeft() && event.y >= editorContentBottom() &&
            event.y < explorerContentBottom()) {
            if (event.control) {
                changeUiFontSize(uiFontSize + (event.button == 4 ? 2 : -2));
                return;
            }
            size_t maxScroll = maxTerminalScroll();
            if (event.button == 4) terminalScroll = std::min(maxScroll, terminalScroll + 3);
            else terminalScroll = terminalScroll > 3 ? terminalScroll - 3 : 0;
            dirty = true;
            return;
        }
        if (event.control) {
            changeFontSize(fontSize + (event.button == 4 ? 2 : -2));
        } else if (event.shift) {
            int delta = std::max(1, fontSize * 3 / 2);
            horizontalScroll = std::clamp(horizontalScroll + (event.button == 4 ? -delta : delta),
                                           0, maxHorizontalScroll());
            dirty = true;
        } else {
            size_t delta = 3;
            scroll = event.button == 4 ? (scroll > delta ? scroll - delta : 0)
                                             : std::min(maxScroll(), scroll + delta);
            dirty = true;
        }
        return;
    }
    if (event.button != 1) return;

    int barHeight = menuBarHeight();
    if (event.y < barHeight) {
        if (event.x < scaleUi(76)) menuOpen = menuOpen == 0 ? -1 : 0;
        else if (event.x < scaleUi(160)) menuOpen = menuOpen == 1 ? -1 : 1;
        else menuOpen = -1;
        dirty = true;
        return;
    }
    if (menuOpen < 0 && explorerVisible && std::abs(event.x - editorContentLeft()) <= scaleUi(5) &&
        event.y >= barHeight && event.y < explorerContentBottom()) {
        draggingExplorerSplitter = true;
        terminalFocused = false;
        return;
    }
    if (menuOpen < 0 && terminalVisible && std::abs(event.y - editorContentBottom()) <= scaleUi(5) &&
        event.x >= editorContentLeft() && event.x < width - scrollbarWidthPx()) {
        draggingTerminalSplitter = true;
        terminalFocused = false;
        return;
    }
    if (menuOpen < 0 && event.y >= barHeight && event.y < editorContentTop() && event.x >= editorContentLeft()) {
        int tabAreaRight = width - tabNavigationWidth();
        int tabWidth = tabWidthPx();
        if (event.x >= tabAreaRight) {
            if (event.x < width - scaleUi(18) && tabScroll > 0) --tabScroll;
            else if (tabScroll + visibleTabCount() < tabs.size()) ++tabScroll;
        } else {
            size_t index = tabScroll + size_t((event.x - editorContentLeft()) / tabWidth);
            if (index < tabs.size()) {
                int tabLeft = editorContentLeft() + int(index - tabScroll) * tabWidth;
                if (event.x >= tabLeft + tabWidth - scaleUi(30)) closeTab(index);
                else restoreTab(index);
            }
        }
        dirty = true;
        return;
    }
    int terminalTrackTop = terminalOutputTop();
    int terminalTrackBottom = terminalOutputBottom();
    if (terminalVisible && maxTerminalScroll() > 0 && event.x >= width - scrollbarWidthPx() &&
        event.y >= terminalTrackTop && event.y < terminalTrackBottom) {
        terminalFocused = true;
        int track = std::max(1, terminalTrackBottom - terminalTrackTop);
        int thumb = terminalScrollbarThumbHeight(track);
        int travel = std::max(1, track - thumb);
        int thumbTop = terminalTrackTop + int(double(terminalScroll) / maxTerminalScroll() * travel);
        if (event.y >= thumbTop && event.y < thumbTop + thumb) {
            draggingTerminalScrollbar = true;
            terminalScrollbarGrabOffset = event.y - thumbTop;
        } else {
            int position = std::clamp(event.y - terminalTrackTop - thumb / 2, 0, travel);
            terminalScroll = size_t(std::lround(double(position) / travel * maxTerminalScroll()));
        }
        dirty = true;
        return;
    }
    if (terminalVisible && event.x >= editorContentLeft() && event.y >= editorContentBottom() &&
        event.y < explorerContentBottom()) {
        terminalFocused = true;
        menuOpen = -1;
        draggingTerminalSelection = true;
        terminalSelectionActive = false;
        updateTerminalSelection(event.x, event.y);
        terminalSelectionAnchorLine = terminalSelectionEndLine;
        terminalSelectionAnchorColumn = terminalSelectionEndColumn;
        dirty = true;
        return;
    }
    if (menuOpen < 0 && explorerVisible && event.x < explorerWidthPx() && event.y >= barHeight && event.y < explorerContentBottom()) {
        terminalFocused = false;
        int trackTop = barHeight + scaleUi(38);
        if (event.x >= explorerWidthPx() - scaleUi(10) && event.y >= trackTop && event.y < explorerContentBottom() &&
            maxExplorerScroll() > 0) {
            int trackHeight = std::max(1, explorerContentBottom() - trackTop);
            int thumbHeight = std::max(scaleUi(24), int(double(trackHeight) * explorerVisibleEntries() /
                                                          std::max<size_t>(1, explorerItems.size())));
            int thumbTop = trackTop + int(double(explorerScroll) / maxExplorerScroll() * (trackHeight - thumbHeight));
            if (event.y >= thumbTop && event.y < thumbTop + thumbHeight) {
                draggingExplorerScrollbar = true;
                explorerScrollbarGrabOffset = event.y - thumbTop;
            } else {
                int position = std::clamp(event.y - trackTop - thumbHeight / 2, 0, std::max(1, trackHeight - thumbHeight));
                explorerScroll = size_t(std::lround(double(position) / std::max(1, trackHeight - thumbHeight) * maxExplorerScroll()));
            }
            dirty = true;
        } else if (event.y >= trackTop) {
            int row = (event.y - trackTop) / scaleUi(24);
            activateExplorerEntry(row);
        }
        dirty = true;
        return;
    }
    if (menuOpen >= 0) {
        int menuX = scaleUi(menuOpen == 0 ? 8 : 72);
        int row = (event.y - barHeight) / menuItemHeightPx();
        if (event.x >= menuX && event.x < menuX + menuWidthPx() && row >= 0) {
            if (menuOpen == 0) {
                if (row == 0) openFile();
                if (row == 1) saveFile();
                if (row == 2) openFolder();
                if (row == 3) mode = Mode::Settings;
                if (row == 4) running = false;
            } else {
                if (row == 0) changeFontSize(fontSize + 2);
                if (row == 1) changeFontSize(fontSize - 2);
                if (row == 2) changeFontSize(kDefaultFontSize);
                if (row == 3) changeUiZoom(uiZoomPercent + 10);
                if (row == 4) changeUiZoom(uiZoomPercent - 10);
                if (row == 5) changeUiZoom(100);
                if (row == 6) {
                    lineNumbers = !lineNumbers;
                    horizontalScroll = std::min(horizontalScroll, maxHorizontalScroll());
                    ensureCaretHorizontallyVisible();
                }
                if (row == 7) {
                    lineWrap = !lineWrap;
                    scroll = visualRowForPosition(cursorLine, cursorColumn);
                    ensureCaretVerticallyVisible();
                    ensureCaretHorizontallyVisible();
                }
                if (row == 8) explorerVisible = !explorerVisible;
                if (row == 9) terminalVisible = !terminalVisible;
            }
        }
        menuOpen = -1;
        dirty = true;
        return;
    }

    terminalFocused = false;
    if (event.x < editorContentLeft() || event.y >= editorContentBottom()) return;
    int horizontalTop = horizontalScrollbarTop();
    int horizontalTrackLeft = horizontalScrollbarTrackLeft();
    int horizontalTrackWidth = horizontalScrollbarTrackWidth();
    if (event.y >= horizontalTop && event.y < height - statusBarHeight()) {
        if (maxHorizontalScroll() > 0 && event.x >= horizontalTrackLeft &&
            event.x < horizontalTrackLeft + horizontalTrackWidth) {
            int thumbWidth = horizontalScrollbarThumbWidth();
            int thumbLeft = horizontalScrollbarThumbLeft();
            int travel = std::max(1, horizontalTrackWidth - thumbWidth);
            if (event.x >= thumbLeft && event.x < thumbLeft + thumbWidth) {
                draggingHorizontalScrollbar = true;
                horizontalScrollbarGrabOffset = event.x - thumbLeft;
            } else {
                int position = std::clamp(event.x - horizontalTrackLeft - thumbWidth / 2, 0, travel);
                horizontalScroll = int(std::lround(double(position) / travel * maxHorizontalScroll()));
            }
            dirty = true;
        }
        return;
    }
    int trackX = width - scrollbarWidthPx();
    int top = editorContentTop() + 4;
    int track = std::max(1, editorContentBottom() - top - scaleUi(8) - horizontalScrollbarHeight());
    if (event.x >= trackX && event.y >= top && event.y < top + track) {
        if (maxScroll() > 0) {
            int thumb = scrollbarThumbHeight(track);
            int travel = std::max(1, track - thumb);
            int thumbTop = top + int(double(scroll) / maxScroll() * travel);
            if (event.y >= thumbTop && event.y < thumbTop + thumb) {
                draggingScrollbar = true;
                scrollbarGrabOffset = event.y - thumbTop;
            } else {
                int position = std::clamp(event.y - top - thumb / 2, 0, travel);
                scroll = size_t(std::lround(double(position) / travel * maxScroll()));
            }
            dirty = true;
        }
        return;
    }
    if (event.y >= editorContentTop() && event.y < editorContentBottom()) {
        size_t oldLine = cursorLine, oldColumn = cursorColumn;
        placeCaret(event.x, event.y);
        if (!event.shift || !selectionActive) {
            selectionAnchorLine = event.shift ? oldLine : cursorLine;
            selectionAnchorColumn = event.shift ? oldColumn : cursorColumn;
        }
        updateSelection();
        draggingSelection = true;
        menuOpen = -1;
        hoveredMenu = -1;
        dirty = true;
        return;
    }
    menuOpen = -1;
    dirty = true;
}

void Editor::placeCaret(int x, int y) {
    int textTop = editorContentTop() + textPaddingPx();
    int localRow = std::max(0, y - textTop) / lineHeight;
    auto position = visualRowPosition(scroll + size_t(localRow));
    cursorLine = position.first;
    const std::string& line = lines[cursorLine];
    float targetX = float(std::max(0, x - textContentLeft()) + (lineWrap ? 0 : horizontalScroll));
    float advanceX = 0;
    cursorColumn = position.second;
    size_t endColumn = wrappedSegmentEnd(cursorLine, cursorColumn);
    while (cursorColumn < endColumn) {
        unsigned char ch = static_cast<unsigned char>(line[cursorColumn]);
        float advance = ch >= 32 && ch <= 126 ? float(glyphs[ch].advance) : float(fontSize) / 2.f;
        if (targetX < advanceX + advance / 2.f) break;
        advanceX += advance;
        ++cursorColumn;
    }
    ensureCaretHorizontallyVisible();
    caretVisible = true;
    nextBlink = Clock::now() + milliseconds(500);
}
