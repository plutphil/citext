#include "editor.h"

#include <X11/cursorfont.h>
#include <algorithm>
#include <cstdio>
#include <sys/select.h>

using namespace std::chrono;

void Editor::updateWindowTitle() {
    if (display && window) XStoreName(display, window, title.c_str());
}

bool Editor::initializeNativeWindow() {
    display = XOpenDisplay(nullptr);
    if (!display) {
        std::fprintf(stderr, "Cannot open X display\n");
        return false;
    }
    XSetWindowAttributes wa{};
    wa.event_mask = ExposureMask | StructureNotifyMask | KeyPressMask | ButtonPressMask |
                    ButtonReleaseMask | PointerMotionMask | EnterWindowMask | LeaveWindowMask;
#if EDITOR_ENABLE_OPENGL
    if (!x11Only) {
        int attributes[] = {GLX_RGBA, GLX_DOUBLEBUFFER, GLX_RED_SIZE, 8, GLX_GREEN_SIZE, 8,
                            GLX_BLUE_SIZE, 8, None};
        visual = glXChooseVisual(display, DefaultScreen(display), attributes);
        if (!visual) {
            std::fprintf(stderr, "No GLX double-buffered visual available\n");
            return false;
        }
        colormap = XCreateColormap(display, RootWindow(display, visual->screen), visual->visual, AllocNone);
        wa.colormap = colormap;
        window = XCreateWindow(display, RootWindow(display, visual->screen), 80, 60, width, height, 0,
                               visual->depth, InputOutput, visual->visual, CWColormap | CWEventMask, &wa);
    } else
#endif
    {
        int screen = DefaultScreen(display);
        window = XCreateWindow(display, RootWindow(display, screen), 80, 60, width, height, 0,
                               CopyFromParent, InputOutput, CopyFromParent, CWEventMask, &wa);
    }
    if (!window) return false;

    arrowCursor = XCreateFontCursor(display, XC_left_ptr);
    textCursor = XCreateFontCursor(display, XC_xterm);
    handCursor = XCreateFontCursor(display, XC_hand2);
    resizeHorizontalCursor = XCreateFontCursor(display, XC_sb_h_double_arrow);
    resizeVerticalCursor = XCreateFontCursor(display, XC_sb_v_double_arrow);
    if (arrowCursor != None) XDefineCursor(display, window, arrowCursor);

    XStoreName(display, window, title.c_str());
    wmDelete = XInternAtom(display, "WM_DELETE_WINDOW", False);
    clipboardAtom = XInternAtom(display, "CLIPBOARD", False);
    utf8Atom = XInternAtom(display, "UTF8_STRING", False);
    targetsAtom = XInternAtom(display, "TARGETS", False);
    clipboardProperty = XInternAtom(display, "LAZY_GL_EDITOR_CLIPBOARD", False);
    XSetWMProtocols(display, window, &wmDelete, 1);
    XMapWindow(display, window);
    if (fullscreen) {
        Atom wmState = XInternAtom(display, "_NET_WM_STATE", False);
        Atom fullscreenState = XInternAtom(display, "_NET_WM_STATE_FULLSCREEN", False);
        XEvent request{};
        request.xclient.type = ClientMessage;
        request.xclient.window = window;
        request.xclient.message_type = wmState;
        request.xclient.format = 32;
        request.xclient.data.l[0] = 1;
        request.xclient.data.l[1] = long(fullscreenState);
        request.xclient.data.l[3] = 1;
        XSendEvent(display, RootWindow(display, DefaultScreen(display)), False,
                   SubstructureRedirectMask | SubstructureNotifyMask, &request);
        const int screenWidth = DisplayWidth(display, DefaultScreen(display));
        const int screenHeight = DisplayHeight(display, DefaultScreen(display));
        XMoveResizeWindow(display, window, 0, 0, unsigned(screenWidth), unsigned(screenHeight));
        XSync(display, False);
        auto configureDeadline = Clock::now() + milliseconds(1000);
        while ((width != screenWidth || height != screenHeight) && Clock::now() < configureDeadline) {
            XEvent event;
            while (XCheckTypedWindowEvent(display, window, ConfigureNotify, &event)) {
                width = std::max(1, event.xconfigure.width);
                height = std::max(1, event.xconfigure.height);
            }
            if (width == screenWidth && height == screenHeight) break;
            auto remaining = duration_cast<microseconds>(configureDeadline - Clock::now());
            timeval timeout{long(remaining.count() / 1000000), long(remaining.count() % 1000000)};
            fd_set input;
            FD_ZERO(&input);
            int xfd = ConnectionNumber(display);
            FD_SET(xfd, &input);
            if (select(xfd + 1, &input, nullptr, nullptr, &timeout) <= 0) break;
        }
    }
    XFlush(display);
    std::printf("X11 window shown: %.3f ms from process start; %s renderer not initialized yet\n",
                elapsed(start), x11Only ? "software" : "GL");
    return true;
}