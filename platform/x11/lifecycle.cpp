#ifndef _WIN32

#include "editor.h"

#include <X11/keysym.h>
#include <sys/select.h>
#include <sys/ipc.h>
#include <sys/shm.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>

using namespace std::chrono;

Editor::~Editor() {
    stopTerminalShell();
    stopExtraTerminalShell();
#if EDITOR_ENABLE_OPENGL
    if (display && context) {
        glXMakeCurrent(display, None, nullptr);
        if (atlas) glDeleteTextures(1, &atlas);
        if (uiAtlas) glDeleteTextures(1, &uiAtlas);
            for (auto& entry : terminalFontCaches)
                if (entry.second.atlas) glDeleteTextures(1, &entry.second.atlas);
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
}

bool Editor::saveScreenshot(const char* path) {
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
}


int Editor::run() {
    bool open = true;
    auto updatePointerArea = [&](int x, int y) {
        updatePointerCursor(x, y);
        updateTabCloseHover(x, y);
        bool overEditor = x >= editorContentLeft() && x < editorContentRight() &&
                          y >= editorContentTop() && y < editorContentBottom();
        if (pointerOverEditorArea != overEditor) {
            pointerOverEditorArea = overEditor;
            if (!dirty) partialRedrawEditor = true;
            dirty = true;
        }
    };
    nextBlink = Clock::now() + milliseconds(500);
    while (open) {
        pollFileDialog();
        pollTerminalOutput();
        pollExtraTerminalOutput();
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
            if (extraTerminalSession.masterFd >= 0) {
                FD_SET(extraTerminalSession.masterFd, &input);
                maxFd = std::max(maxFd, extraTerminalSession.masterFd);
            }
            int ready = select(maxFd + 1, &input, nullptr, nullptr, &timeout);
            if (ready <= 0) continue;
            pollTerminalOutput();
            pollExtraTerminalOutput();
            if (!XPending(display)) continue;
        }
        XEvent event;
        XNextEvent(display, &event);
        partialRedrawPanel = PanelRedraw::NoPanel;
        if (event.type == MotionNotify) {
            XEvent latest;
            while (XCheckTypedWindowEvent(display, window, MotionNotify, &latest)) event = latest;
            updatePointerArea(event.xmotion.x, event.xmotion.y);
        }
        partialRedrawLine = -1;
        partialRedrawCaret = false;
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
                    resizeTerminal();
                    dirty = true;
                }
                break;
            }
            case ButtonPress:
                updatePointerArea(event.xbutton.x, event.xbutton.y);
                handleButtonPress({event.xbutton.x, event.xbutton.y, int(event.xbutton.button),
                                   (event.xbutton.state & ControlMask) != 0,
                                   (event.xbutton.state & ShiftMask) != 0,
                                   (event.xbutton.state & Mod1Mask) != 0});
                break;
            case ButtonRelease:
                if (handleTerminalPointer({event.xbutton.x, event.xbutton.y, int(event.xbutton.button),
                    (event.xbutton.state & ControlMask) != 0, (event.xbutton.state & ShiftMask) != 0,
                    (event.xbutton.state & Mod1Mask) != 0}, TerminalPointerAction::Release)) break;
                if (event.xbutton.button == Button1) {
                    if (draggingScrollbar || draggingHorizontalScrollbar || draggingSelection || draggingExplorerSplitter ||
                        draggingTerminalSplitter || draggingExtraTerminalSplitter ||
                        draggingExplorerScrollbar || draggingTerminalScrollbar) dirty = true;
                    draggingScrollbar = false;
                    draggingHorizontalScrollbar = false;
                    draggingSelection = false;
                    draggingTerminalSelection = false;
                    if (draggingExtraTerminalSelection)
                        withExtraTerminalSession([&] { draggingTerminalSelection = false; });
                    draggingExtraTerminalSelection = false;
                    draggingExtraTerminalScrollbar = false;
                    draggingExplorerSplitter = false;
                    draggingTerminalSplitter = false;
                    draggingExtraTerminalSplitter = false;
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
                if (handleTerminalPointer({event.xmotion.x, event.xmotion.y, 0,
                    (event.xmotion.state & ControlMask) != 0, (event.xmotion.state & ShiftMask) != 0,
                    (event.xmotion.state & Mod1Mask) != 0}, TerminalPointerAction::Move)) break;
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
                } else if (draggingTerminalScrollbar && draggingExtraTerminalScrollbar) {
                    withExtraTerminalSession([&] {
                        int trackTop = terminalOutputTop();
                        int track = std::max(1, terminalOutputBottom() - trackTop);
                        int thumb = terminalScrollbarThumbHeight(track);
                        int travel = std::max(1, track - thumb);
                        int position = std::clamp(event.xmotion.y - trackTop - terminalScrollbarGrabOffset, 0, travel);
                        size_t maximum = maxTerminalScroll();
                        terminalScroll = maximum - size_t(std::lround(double(position) / travel * maximum));
                    });
                    dirty = true;
                } else if (draggingTerminalScrollbar) {
                    int trackTop = terminalOutputTop();
                    int track = std::max(1, terminalOutputBottom() - trackTop);
                    int thumb = terminalScrollbarThumbHeight(track);
                    int travel = std::max(1, track - thumb);
                    int position = std::clamp(event.xmotion.y - trackTop - terminalScrollbarGrabOffset, 0, travel);
                    size_t maxScroll = maxTerminalScroll();
                    terminalScroll = maxScroll - size_t(std::lround(double(position) / travel * maxScroll));
                    dirty = true;
                } else if (draggingExtraTerminalSelection) {
                    withExtraTerminalSession([&] { updateTerminalSelection(event.xmotion.x, event.xmotion.y); });
                } else if (draggingTerminalSelection) {
                    updateTerminalSelection(event.xmotion.x, event.xmotion.y);
                } else if (draggingSelection) {
                    placeCaret(event.xmotion.x, event.xmotion.y);
                    updateSelection();
                    dirty = true;
                } else if (draggingExtraTerminalSplitter) {
                    handlePointerMove(event.xmotion.x, event.xmotion.y);
                } else if (draggingExplorerSplitter) {
                    int pixels = std::clamp(event.xmotion.x, scaleUi(140), maxExplorerWidthPx());
                    explorerWidth = std::max(140, (pixels * 100 + uiZoomPercent / 2) / uiZoomPercent);
                    resizeTerminal();
                    dirty = true;
                } else if (draggingTerminalSplitter) {
                    int pixels = std::clamp(explorerContentBottom() - event.xmotion.y,
                                            scaleUi(80), maxTerminalHeightPx());
                    terminalHeight = std::max(80, (pixels * 100 + uiZoomPercent / 2) / uiZoomPercent);
                    resizeTerminal();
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
                        int count = menuOpen == 0 ? 6 : 10;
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
}

#endif
